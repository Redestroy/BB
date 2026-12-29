#pragma once
// The port level of a pixel display: the driver that brings a finished picture to one kind of screen, and nothing else.
//
// To support another screen, for example one on SPI, derive a class from ScreenPort. Its constructor sets the screen up,
// its destructor leaves it clean, and OpenScreen gets a name for it. Drawing, layers and resizing stay in PixelDisplay.
#include <memory>
#include <string>

#include "bb/display/Image.h"

namespace bb::display {
	class ScreenPort {
	  public:
		virtual ~ScreenPort() = default;

		// The size of the pictures for Write.
		virtual Size GetSize() const = 0;
		// Brings the rows from `first` on to the screen. The others have not changed since the last Write.
		virtual void Write(const Image &picture, int first, int rows) = 0;
		// False while the screen shows something else, such as another text console. The picture is then sent again later.
		virtual bool Ready() { return true; }
	};

	// Opens a screen by its name in display.conf:
	//   framebuffer PATH         what Linux shows on the monitor; PATH is /dev/fb0
	//   file PATH WIDTHxHEIGHT   a picture file (PPM), replaced with every change; for trying things without a screen
	// Throws std::runtime_error.
	std::unique_ptr<ScreenPort> OpenScreen(const std::string &name);
} // namespace bb::display
