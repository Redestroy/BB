#include "Certificates.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cctype>
#include <fstream>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sstream>
#include <stdexcept>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

#include <mbedtls/ecp.h>
#include <mbedtls/error.h>
#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>

#include "Keys.h"

namespace bb {
	namespace {
		// The Jetson has no clock battery, so its time can be wrong when this runs. The dates are fixed instead.
		constexpr const char *kFrom = "20200101000000", *kTo = "20491231235959";

		void Check(int code, const char *what) {
			if (code >= 0)
				return;
			char text[128];
			mbedtls_strerror(code, text, sizeof text);
			throw std::runtime_error(std::string("certificate: ") + what + ": " + text);
		}

		int Random(void *, unsigned char *out, std::size_t size) {
			while (size > 0) {
				const ssize_t n = getrandom(out, std::min<std::size_t>(size, 256), 0);
				if (n <= 0)
					return MBEDTLS_ERR_ECP_RANDOM_FAILED;
				out += n;
				size -= static_cast<std::size_t>(n);
			}
			return 0;
		}

		struct PrivateKey {
			mbedtls_pk_context pk;
			PrivateKey() { mbedtls_pk_init(&pk); }
			~PrivateKey() { mbedtls_pk_free(&pk); }
			PrivateKey(const PrivateKey &) = delete;
			PrivateKey &operator=(const PrivateKey &) = delete;

			void Generate() {
				Check(mbedtls_pk_setup(&pk, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)), "key");
				Check(mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(pk), Random, nullptr), "key");
			}
			void Read(const std::string &pem) {
				Check(mbedtls_pk_parse_key(&pk, reinterpret_cast<const unsigned char *>(pem.c_str()), pem.size() + 1, nullptr, 0,
				                           Random, nullptr),
				      "ca.key");
			}
			std::string Pem() {
				unsigned char text[2048];
				Check(mbedtls_pk_write_key_pem(&pk, text, sizeof text), "key");
				return reinterpret_cast<const char *>(text);
			}
		};

		struct Certificate {
			mbedtls_x509write_cert crt;
			Certificate() { mbedtls_x509write_crt_init(&crt); }
			~Certificate() { mbedtls_x509write_crt_free(&crt); }
			Certificate(const Certificate &) = delete;
			Certificate &operator=(const Certificate &) = delete;

			void Fill(PrivateKey &subject_key, PrivateKey &issuer_key, const std::string &subject, const std::string &issuer) {
				mbedtls_x509write_crt_set_version(&crt, MBEDTLS_X509_CRT_VERSION_3);
				mbedtls_x509write_crt_set_md_alg(&crt, MBEDTLS_MD_SHA256);
				mbedtls_x509write_crt_set_subject_key(&crt, &subject_key.pk);
				mbedtls_x509write_crt_set_issuer_key(&crt, &issuer_key.pk);
				Check(mbedtls_x509write_crt_set_subject_name(&crt, subject.c_str()), "name");
				Check(mbedtls_x509write_crt_set_issuer_name(&crt, issuer.c_str()), "name");
				Check(mbedtls_x509write_crt_set_validity(&crt, kFrom, kTo), "dates");
				unsigned char serial[16];
				Check(Random(nullptr, serial, sizeof serial), "random numbers");
				serial[0] = (serial[0] & 0x7f) | 0x40; // positive, and not shorter
				Check(mbedtls_x509write_crt_set_serial_raw(&crt, serial, sizeof serial), "number");
			}
			std::string Pem() {
				Check(mbedtls_x509write_crt_set_subject_key_identifier(&crt), "key identifier");
				Check(mbedtls_x509write_crt_set_authority_key_identifier(&crt), "key identifier");
				unsigned char text[8192];
				Check(mbedtls_x509write_crt_pem(&crt, text, sizeof text, Random, nullptr), "signature");
				return reinterpret_cast<const char *>(text);
			}
		};

		// The computer's name, if it can stand in a certificate.
		std::string HostName() {
			char name[256] = "";
			gethostname(name, sizeof name - 1);
			std::string host = name;
			host = host.substr(0, host.find('.'));
			const auto plain = [](unsigned char c) { return std::isalnum(c) || c == '-'; };
			if (host.empty() || host.size() > 40 || !std::all_of(host.begin(), host.end(), plain))
				return "bb";
			return host;
		}

		// The CA's name, as it is in bb.crt: the computer may have got another name since.
		std::string SubjectOf(const std::string &pem) {
			mbedtls_x509_crt crt;
			mbedtls_x509_crt_init(&crt);
			char name[512] = "";
			int code = mbedtls_x509_crt_parse(&crt, reinterpret_cast<const unsigned char *>(pem.c_str()), pem.size() + 1);
			if (code == 0)
				code = mbedtls_x509_dn_gets(name, sizeof name, &crt.subject);
			mbedtls_x509_crt_free(&crt);
			Check(code, "bb.crt");
			return name;
		}

		std::string ReadIfThere(const std::string &path) {
			std::ifstream in(path, std::ios::binary);
			std::ostringstream text;
			text << in.rdbuf();
			return in ? text.str() : std::string();
		}
	} // namespace

	std::vector<std::string> LocalAddresses() {
		std::vector<std::string> found;
		ifaddrs *all = nullptr;
		if (getifaddrs(&all) != 0)
			return found;
		for (const ifaddrs *a = all; a; a = a->ifa_next) {
			if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || !(a->ifa_flags & IFF_UP))
				continue;
			char text[INET_ADDRSTRLEN];
			if (inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in *>(a->ifa_addr)->sin_addr, text, sizeof text))
				found.emplace_back(text);
		}
		freeifaddrs(all);
		std::sort(found.begin(), found.end());
		found.erase(std::unique(found.begin(), found.end()), found.end());
		return found;
	}

	CertificateAuthority::CertificateAuthority(const std::string &folder) {
		PrepareNetworkFolder(folder);
		const std::string certificate_path = folder + "/bb.crt", key_path = folder + "/ca.key";
		certificate_ = ReadIfThere(certificate_path);
		key_ = ReadIfThere(key_path);
		if (certificate_.empty() != key_.empty())
			throw std::runtime_error("only one of bb.crt and ca.key is in " + folder +
			                         "; delete it to make a new pair, and copy the new bb.crt to every device");
		if (!key_.empty()) {
			struct stat info;
			if (stat(key_path.c_str(), &info) != 0 || (info.st_mode & 077))
				throw std::runtime_error("other users can read " + key_path + "; use chmod 600");
			SubjectOf(certificate_);
			return;
		}
		PrivateKey key;
		key.Generate();
		Certificate made;
		const std::string name = "CN=BB certificates of " + HostName();
		made.Fill(key, key, name, name);
		Check(mbedtls_x509write_crt_set_basic_constraints(&made.crt, 1, 0), "constraints");
		Check(mbedtls_x509write_crt_set_key_usage(&made.crt, MBEDTLS_X509_KU_KEY_CERT_SIGN | MBEDTLS_X509_KU_CRL_SIGN), "usage");
		certificate_ = made.Pem();
		key_ = key.Pem();
		WritePrivateFile(key_path, key_);
		WritePrivateFile(certificate_path, certificate_);
	}

	ServerCertificate CertificateAuthority::Issue(const std::vector<std::string> &addresses) const {
		PrivateKey issuer_key, key;
		issuer_key.Read(key_);
		key.Generate();
		Certificate made;
		made.Fill(key, issuer_key, "CN=BB", SubjectOf(certificate_));
		Check(mbedtls_x509write_crt_set_basic_constraints(&made.crt, 0, 0), "constraints");
		Check(mbedtls_x509write_crt_set_key_usage(&made.crt, MBEDTLS_X509_KU_DIGITAL_SIGNATURE), "usage");

		std::vector<std::string> names = {HostName(), HostName() + ".local", "localhost"};
		std::vector<in_addr> numbers;
		for (const std::string &address : addresses) {
			in_addr number{};
			if (inet_pton(AF_INET, address.c_str(), &number) == 1)
				numbers.push_back(number);
		}
		std::vector<mbedtls_x509_san_list> list(names.size() + numbers.size());
		for (std::size_t i = 0; i < list.size(); ++i) {
			auto &node = list[i].node;
			const bool is_name = i < names.size();
			node.type = is_name ? MBEDTLS_X509_SAN_DNS_NAME : MBEDTLS_X509_SAN_IP_ADDRESS;
			if (is_name) {
				node.san.unstructured_name.p = reinterpret_cast<unsigned char *>(names[i].data());
				node.san.unstructured_name.len = names[i].size();
			} else {
				node.san.unstructured_name.p = reinterpret_cast<unsigned char *>(&numbers[i - names.size()]);
				node.san.unstructured_name.len = sizeof(in_addr);
			}
			list[i].next = i + 1 < list.size() ? &list[i + 1] : nullptr;
		}
		Check(mbedtls_x509write_crt_set_subject_alternative_name(&made.crt, list.data()), "addresses");
		return {made.Pem(), key.Pem()};
	}
} // namespace bb
