#pragma once
// What a sensor node can say about itself, for the command `sensors`. A sensor without this is judged by its views alone.
#include <string>

namespace bb {
	class SensorState {
	  public:
		virtual ~SensorState() = default;
		// Why it gives no views although nothing is wrong, or empty when it should give some.
		virtual std::string Unused() const { return {}; }
		// Why it does not work, or empty.
		virtual std::string Problem() const { return {}; }
	};
} // namespace bb
