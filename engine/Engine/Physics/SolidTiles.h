#pragma once
// What of a map of tiles is solid. As few pieces as possible: whole cells beside each other become one rectangle.
#include "Engine/Assets/SpriteSheet.h"
#include "Engine/Render/SpriteComponents.h"

#include <unordered_map>
#include <vector>

namespace Engine
{

struct SolidPiece // In cells, from the map's entity.
{
	vec2 From{0.0f};
	vec2 To{0.0f};
	std::vector<vec2> Points; // Of what is no rectangle, counter-clockwise. From and To are the box around it.
};

class SolidTiles
{
public:
	SolidTiles() = default; // Every tile is solid all over.
	SolidTiles(const SpriteSheet& sheet, uvec2 picture);

	// Added to `out`.
	void PiecesOf(const TileChunk& chunk, std::vector<SolidPiece>& out) const;

private:
	// By the frame: in a cell, from 0, 0 at its lower left corner to 1, 1. Empty: nothing.
	std::unordered_map<int, std::vector<vec2>> m_Shapes;
};

} // namespace Engine
