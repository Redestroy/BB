#pragma once
// What BB shows: the display mode with the face, and the command line mode. This decides what goes where, and draws it
// on a PixelDisplay. It knows neither the agent's socket nor the screen.
//
// Display mode, from top to bottom: the face, or a view in its place, such as the device tree, a picture or a page about the
// sensors; the subtitles, which are BB's text output; the line that is typed; the last typed command and what came of it.
// Views lie on each other: Esc leaves the last one, and End, `exit` or the command `emote` all of them.
#include <optional>
#include <string>
#include <vector>

#include "AwarenessPage.h"
#include "Face.h"
#include "Input.h"
#include "Mood.h"
#include "Settings.h"
#include "bb/Picture.h"
#include "bb/Protocol.h"
#include "bb/Status.h"
#include "bb/display/PixelDisplay.h"

namespace bb::display {
	class Ui {
	  public:
		struct Action {
			enum class Kind { NONE, RUN, CANCEL, QUIT } kind = Kind::NONE;
			std::string line; // to RUN
		};

		Ui(const Settings &settings, Face face) : settings_(settings), face_(std::move(face)), mood_(settings_) {}
		Ui(const Ui &) = delete;
		Ui &operator=(const Ui &) = delete;

		// A key, and what the program has to do about it.
		Action Press(const Key &key);
		void SetKeyboard(bool connected);

		void SetStatus(const Status &status, double now);
		void SetLost();
		// What comes of the command from the last RUN. For older ones, `last` is false.
		void Output(const std::string &line, bool last, double now);
		void Ended(const std::string &command, const Result &result, bool last);

		// Shows a picture from a camera until the view is left.
		void ShowPicture(const ShownPicture &picture, double now);

		// The command whose answer the page that is shown needs again and again, or nothing. And that answer.
		std::string Query(double now) const;
		void Answer(const std::string &query, const std::vector<std::string> &lines, const Result &result);

		// Draws only what is different from the last time, on the same display.
		void Draw(PixelDisplay &display, double now);

		bool CommandLine() const { return command_line_; }
		View ShownView(double now) const;

	  private:
		struct Line {
			std::string text;
			bool dim = false;
		};
		struct OpenView {
			View view;
			double from; // when it takes the place of the face
			std::optional<AwarenessPage> page;
		};
		void Open(OpenView view);
		Action Start(const std::string &line);
		void DrawLabel(Image &image, Point at, const std::string &text, const Font &font, Color color) const;
		void Print(const std::string &text);
		void DrawView(Image &image, const Rect &area, View view, double now);
		static Rect PictureArea(Size size); // of the face and the views
		std::vector<double> TextKey(double now) const;
		void DrawText(Image &image, double now);
		void DrawSubtitles(Image &image, const Rect &area, double now) const;
		void DrawCommandLine(Image &image, double now) const;
		std::vector<Line> TreeLines() const;
		std::vector<Line> TaskLines() const;

		Settings settings_;
		Face face_;
		Mood mood_;
		Status status_;
		bool connected_ = false;
		bool keyboard_ = false;
		bool command_line_ = false;

		std::vector<OpenView> views_; // over the face, the last one on top
		Image picture_;               // for View::PICTURE, in its size there
		std::string caption_;

		double message_since_ = 0;        // the agent's text
		std::vector<std::string> output_; // of the last typed command, shown before the agent's text
		std::string typed_;               // that command
		double output_since_ = 0;

		Input input_;
		std::string last_;                 // the last typed command with its result
		std::vector<std::string> printed_; // in command line mode
		int scrolled_ = 0;                 // lines back from the end

		// What was drawn last, to leave out what would look the same: drawing takes much of the Jetson's time.
		unsigned revision_ = 1; // goes up with everything that may change a text, except for time
		std::vector<double> text_drawn_;
		std::vector<const void *> face_drawn_;
	};
} // namespace bb::display
