#pragma once
// A letter as pixels: how much of each lies inside of its outline.
#include "Engine/Interface/Font.h"

#include <cstdint>
#include <span>
#include <vector>

namespace Engine
{

struct GlyphPicture
{
	ivec2 Corner{0};             // Its upper left one, in pixels from where the letter begins on its line.
	uvec2 Size{0};               // 0, 0: there is nothing to see, as with a space.
	std::vector<uint8_t> Pixels; // Row by row from the top. 255: all of it is inside.
};

// `size`: of the letters, in pixels. `shift`: how far to the right of a whole pixel it begins. `outline`: so many
// pixels around it belong to it too.
GlyphPicture DrawGlyph(std::span<const GlyphCurve> curves, float size, vec2 shift = vec2(0), float outline = 0);

} // namespace Engine
