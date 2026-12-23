#pragma once
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>

namespace Faulty
{

// Whether the environment variable FAULTY_PLUGIN names this mistake.
inline bool IsChosen(std::string_view mistake)
{
	const char* chosen = std::getenv("FAULTY_PLUGIN");
	return chosen && mistake == chosen;
}

inline void ThrowIn(std::string_view place)
{
	if (IsChosen(place))
		throw std::runtime_error("thrown in " + std::string(place));
}

} // namespace Faulty
