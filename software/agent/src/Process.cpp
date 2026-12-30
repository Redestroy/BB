#include "bb/Process.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#include "bb/Protocol.h"

namespace bb {
	namespace {
		using Clock = std::chrono::steady_clock;

		struct Stopped {
			pid_t pid;
			Clock::time_point kill_at;
			bool killed = false;
		};
		std::vector<Stopped> &StoppedList() {
			static std::vector<Stopped> list;
			return list;
		}

		// Each program leads its own process group, so its children stop with it.
		void Stop(pid_t pid) {
			kill(-pid, SIGTERM);
			StoppedList().push_back({pid, Clock::now() + std::chrono::seconds(2)});
		}

		// The text as a file in memory, so that no program has to be waited for while it reads. -1 with errno on failure.
		int InputFile(const std::string &text) {
			const int file = memfd_create("bb-input", MFD_CLOEXEC);
			for (std::size_t done = 0; file >= 0 && done < text.size();) {
				const ssize_t n = write(file, text.data() + done, text.size() - done);
				if (n < 0 && errno == EINTR)
					continue;
				if (n <= 0) {
					const int error = errno;
					close(file);
					errno = error;
					return -1;
				}
				done += static_cast<std::size_t>(n);
			}
			if (file >= 0)
				lseek(file, 0, SEEK_SET);
			return file;
		}

		class ProcessJob : public Job {
		  public:
			ProcessJob(pid_t pid, int output, std::string name, double timeout)
			    : pid_(pid), output_(output), name_(std::move(name)), timeout_(timeout), start_(Clock::now()) {}

			~ProcessJob() override {
				if (pid_ > 0)
					Stop(pid_);
				if (output_ >= 0)
					close(output_);
			}

			std::optional<Result> Poll(const Print &print) override {
				int status = 0;
				// Asked before reading, so that everything the program wrote before it ended is read.
				const pid_t ended = waitpid(pid_, &status, WNOHANG);
				// A program that never stops writing must not hold up the agent. After the end, take all that is left;
				// a child that lives on can keep the pipe open, so even that has a limit.
				for (int reads = ended ? 256 : 16; reads > 0 && ReadSome(print); --reads) {
				}
				if (ended == 0) {
					if (timeout_ <= 0 || std::chrono::duration<double>(Clock::now() - start_).count() < timeout_)
						return std::nullopt;
					Stop(pid_);
					pid_ = 0;
					return Result::Error(name_ + " took too long and was stopped");
				}
				pid_ = 0;
				if (!line_.empty())
					print(line_);
				if (ended < 0)
					return Result::Error(name_ + ": lost track of the program");
				if (WIFSIGNALED(status))
					return Result::Error(name_ + " was ended by signal " + std::to_string(WTERMSIG(status)));
				if (WEXITSTATUS(status) != 0)
					return Result::Error(name_ + " failed with exit status " + std::to_string(WEXITSTATUS(status)));
				return Result::Ok();
			}

		  private:
			bool ReadSome(const Print &print) {
				if (output_ < 0)
					return false;
				char data[4096];
				const ssize_t n = read(output_, data, sizeof data);
				if (n < 0)
					return errno == EINTR;
				if (n == 0) {
					close(output_);
					output_ = -1;
					return false;
				}
				line_.append(data, static_cast<std::size_t>(n));
				std::size_t start = 0, end;
				while ((end = line_.find('\n', start)) != std::string::npos) {
					print(line_.substr(start, end - start));
					start = end + 1;
				}
				line_.erase(0, start);
				if (line_.size() > kMaxLine) {
					print(line_);
					line_.clear();
				}
				return true;
			}

			pid_t pid_;
			int output_;
			std::string name_;
			double timeout_;
			Clock::time_point start_;
			std::string line_;
		};
	} // namespace

	namespace {
		struct Launched {
			pid_t pid;
			int output; // its output, and also its errors when no file for those is given; does not block
		};

		Launched Launch(const ProcessSpec &spec, int errors = -1) {
			if (spec.args.empty() || spec.args[0].empty())
				throw std::runtime_error("no program given");
			std::vector<char *> argv;
			for (const std::string &arg : spec.args)
				argv.push_back(const_cast<char *>(arg.c_str()));
			argv.push_back(nullptr);

			const int given = spec.input.empty() ? -1 : InputFile(spec.input);
			if (given < 0 && !spec.input.empty())
				throw std::runtime_error(std::string("cannot pass on the input: ") + std::strerror(errno));
			struct Closer {
				int file;
				~Closer() {
					if (file >= 0)
						close(file);
				}
			} const closer{given};
			int output[2], failure[2]; // `failure` closes on exec, or carries errno when the start fails
			if (pipe2(output, O_CLOEXEC) != 0)
				throw std::runtime_error(std::string("cannot make a pipe: ") + std::strerror(errno));
			if (pipe2(failure, O_CLOEXEC) != 0) {
				const int error = errno;
				close(output[0]), close(output[1]);
				throw std::runtime_error(std::string("cannot make a pipe: ") + std::strerror(error));
			}
			const pid_t agent = getpid();
			const pid_t pid = fork();
			if (pid == 0) {
				// Only async-signal-safe calls from here.
				setpgid(0, 0);
				prctl(PR_SET_PDEATHSIG, SIGTERM); // end with the agent, even if it crashes
				if (getppid() != agent)
					_exit(127);
				for (const int s : {SIGPIPE, SIGINT, SIGTERM, SIGHUP})
					signal(s, SIG_DFL);
				sigset_t none;
				sigemptyset(&none);
				sigprocmask(SIG_SETMASK, &none, nullptr);
				const int input = given >= 0 ? given : open("/dev/null", O_RDONLY);
				if (input >= 0 && dup2(input, 0) == 0 && dup2(output[1], 1) == 1 &&
				    dup2(errors >= 0 ? errors : output[1], 2) == 2 &&
				    (spec.directory.empty() || chdir(spec.directory.c_str()) == 0))
					execvp(argv[0], argv.data());
				const int error = errno;
				[[maybe_unused]] const ssize_t n = write(failure[1], &error, sizeof error);
				_exit(127);
			}
			const int fork_error = errno;
			close(output[1]), close(failure[1]);
			int error = 0;
			if (pid < 0) {
				error = fork_error;
			} else {
				setpgid(pid, pid); // also here, so that the group exists before a cancel
				ssize_t n;
				while ((n = read(failure[0], &error, sizeof error)) < 0 && errno == EINTR) {
				}
				if (n != static_cast<ssize_t>(sizeof error))
					error = 0;
				if (error)
					waitpid(pid, nullptr, 0);
			}
			close(failure[0]);
			if (error) {
				close(output[0]);
				throw std::runtime_error("cannot start " + spec.args[0] + ": " + std::strerror(error));
			}
			fcntl(output[0], F_SETFL, O_NONBLOCK);
			return {pid, output[0]};
		}
	} // namespace

	std::unique_ptr<Job> StartProcess(const ProcessSpec &spec) {
		const Launched program = Launch(spec);
		return std::make_unique<ProcessJob>(program.pid, program.output, spec.args[0], spec.timeout);
	}

	ProcessStream::ProcessStream(const ProcessSpec &spec) {
		errors_ = memfd_create("bb-errors", MFD_CLOEXEC);
		try {
			const Launched program = Launch(spec, errors_);
			pid_ = program.pid;
			output_ = program.output;
		} catch (...) {
			if (errors_ >= 0)
				close(errors_);
			throw;
		}
	}

	ProcessStream::~ProcessStream() {
		if (pid_ > 0)
			Stop(pid_);
		if (output_ >= 0)
			close(output_);
		if (errors_ >= 0)
			close(errors_);
	}

	bool ProcessStream::Read(std::string &data) {
		if (pid_ <= 0)
			return false;
		int status = 0;
		// Asked before reading, so that everything the program wrote before it ended is read.
		const bool ended = waitpid(pid_, &status, WNOHANG) != 0;
		char part[16384];
		// Not without end, if the program writes faster than this reads.
		for (int reads = 0; reads < 64; ++reads) {
			const ssize_t n = read(output_, part, sizeof part);
			if (n < 0 && errno == EINTR)
				continue;
			if (n <= 0)
				break;
			data.append(part, static_cast<std::size_t>(n));
		}
		if (ended)
			pid_ = 0;
		return !ended;
	}

	std::string ProcessStream::Errors() const {
		char text[4096];
		const off_t size = lseek(errors_, 0, SEEK_END), at = std::max<off_t>(0, size - static_cast<off_t>(sizeof text));
		const ssize_t n = size > 0 ? pread(errors_, text, sizeof text, at) : 0;
		std::string end(text, n > 0 ? static_cast<std::size_t>(n) : 0);
		end.erase(end.find_last_not_of("\r\n") + 1);
		return end;
	}

	std::string ProcessStream::Error() const {
		const std::string end = Errors();
		return end.substr(end.rfind('\n') + 1);
	}

	void ReapProcesses(bool wait) {
		auto &list = StoppedList();
		do {
			for (auto it = list.begin(); it != list.end();) {
				if (!it->killed && Clock::now() >= it->kill_at) {
					kill(-it->pid, SIGKILL);
					it->killed = true;
				}
				if (waitpid(it->pid, nullptr, WNOHANG) != 0)
					it = list.erase(it);
				else
					++it;
			}
			if (wait && !list.empty())
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
		} while (wait && !list.empty());
	}
} // namespace bb
