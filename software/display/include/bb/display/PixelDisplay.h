#pragma once
// The device level of a pixel display: puts layers together into one frame, and resizes that to the screen.
//
// The frame has any size you like, whatever the screen has:
//
//   PixelDisplay display(OpenScreen("framebuffer /dev/fb0"), {{400, 240}});
//   display.Layer(0).FillRect(...);   // draw on layers with everything in Image.h
//   display.Layer(1).DrawText(...);   // a higher layer covers the lower ones, except where it is clear
//   display.Show();
#include <map>
#include <memory>
#include <vector>

#include "bb/display/Image.h"
#include "bb/display/ScreenPort.h"

namespace bb::display {
	struct DisplayOptions {
		Size frame;                // of the layers, in frame pixels
		int turn = 0;              // how far the frame is turned clockwise on the screen: 0, 90, 180 or 270
		bool stretch = false;      // fill the screen as far as the shape allows, also when frame pixels then differ in size
		Color background = kBlack; // below the layers and around the frame
	};

	class PixelDisplay {
	  public:
		// Throws std::invalid_argument for options that make no sense.
		PixelDisplay(std::unique_ptr<ScreenPort> port, const DisplayOptions &options);

		Size GetSize() const { return options_.frame; }
		// A layer has the size of the frame. It is made, clear, when it is first used, and keeps what is drawn on it. Get it
		// again for every change: Show does nothing when no layer was asked for since the last time.
		Image &Layer(int level);

		// Brings the layers to the screen. Sends only the rows that have changed, so it costs little when nothing has.
		void Show();

	  private:
		void Compose();
		void Resize(int first, int rows);

		std::unique_ptr<ScreenPort> port_;
		DisplayOptions options_;
		std::map<int, Image> layers_;
		Image frame_;                // turned the way the screen is
		Image shown_;                // the frame on the screen
		Image picture_;              // of the size of the screen
		std::vector<int> column_of_; // for every screen column the frame column, or -1 outside the frame
		std::vector<int> row_of_;
		bool touched_ = true; // a layer may have changed
		bool all_ = true;     // the screen has to get every row
	};
} // namespace bb::display
