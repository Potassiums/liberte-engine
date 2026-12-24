#pragma once
// Flat outlines: corners around a piece of the plane of X and Y, one after the other, whichever way round.
#include "Engine/Core/Result.h"
#include "Engine/Math/Math.h"

#include <span>
#include <vector>

namespace Engine
{

inline constexpr size_t s_MostOutlinePoints = 32;

// What collides has to have an outline without dents. The message goes on after the outline's name.
Result<void> CheckOutline(std::span<const vec2> points);
// Twice the area: more than 0 if they go around counter-clockwise.
float TwiceTheArea(std::span<const vec2> points);

// The outline around all of them, counter-clockwise. With more than `most` corners it gives up those that matter least,
// so that a little may stick out. Fewer than 3: they lie on one line.
std::vector<vec2> OutlineAround(std::vector<vec2> points, size_t most = s_MostOutlinePoints);

} // namespace Engine
