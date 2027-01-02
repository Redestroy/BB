#pragma once
// A page about what BB is aware of or can use: a list of its sensors, view processors, world fields, actuators, storage or
// communication devices, or one of them in detail. It asks the agent again and again while it is open, and knows nothing about
// the other views.
#include <string>
#include <vector>

#include "Settings.h"
#include "bb/Awareness.h"
#include "bb/Protocol.h"

namespace bb::display {
	class AwarenessPage {
	  public:
		// Whether a view is one of these pages.
		static bool Has(View view);

		// `words` is what follows the command, such as the name of a sensor.
		AwarenessPage(View view, std::string words) : view_(view), words_(std::move(words)) {}

		View Kind() const { return view_; }
		const std::string &Words() const { return words_; }
		// The command that gives its content.
		std::string Query() const;
		// Takes the content. Returns whether it is different from before.
		bool Answer(const std::vector<std::string> &lines, const Result &result);

		// Chooses a line further down, or up when negative. On a page without a choice, goes to another part of it.
		void Move(int step);
		// The words of the page for the chosen line, or nothing when there is none to open.
		std::string Chosen() const;

		void Draw(Image &image, const Rect &area, const Settings &settings);

	  private:
		struct Row;
		struct Table;
		std::vector<std::string> Names() const;
		std::size_t ChosenIndex() const;
		Table List(const Settings &settings) const;
		void DrawList(Image &image, const Rect &area, const Settings &settings);
		void DrawDetails(Image &image, const Rect &area, const Settings &settings);
		void DrawPicture(Image &image, const Rect &area, const Settings &settings);
		void DrawGraph(Image &image, const Rect &area, const Settings &settings) const;
		void DrawWave(Image &image, const Rect &area, const Settings &settings) const;
		void DrawTitle(Image &image, const Rect &area, const Settings &settings, int part, int parts) const;

		View view_;
		std::string words_;
		std::vector<std::string> lines_; // as they came
		Result result_;
		bool answered_ = false;
		Awareness content_;
		// The name on the chosen line, because the lines may move, and where it was, in case it goes.
		std::string chosen_;
		std::size_t chosen_at_ = 0;
		int part_ = 0; // of the details, when they do not fit
		int parts_ = 1;
		Image picture_; // unpacked in the size that it has on the page
		Size picture_room_;
	};
} // namespace bb::display
