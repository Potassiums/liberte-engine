#pragma once
// The components that are flat pictures: single ones and maps of tiles. They lie in the entity's plane of X and Y and
// are seen from both sides, so in a flat game the camera looks along -Z at them, as it does without being turned.
//
// What covers what is said by the Layer first; within one, what is nearer covers what is farther away, as with all that
// can be seen through; and of things that are equally far, the later one in the outliner covers the earlier one.
#include "Engine/Core/Id.h"
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

#include <vector>

namespace Engine
{

enum class SpriteFill : uint8_t
{
	Stretched,
	Sliced,
	Tiled,
};
void Describe(EnumBuilder<SpriteFill>& type);

struct SpriteRenderer
{
	AssetId Texture;
	int Frame = 0;
	vec4 Color{1.0f};
	bool IsFlippedX = false;
	bool IsFlippedY = false;
	vec2 Size{0.0f};
	SpriteFill Fill = SpriteFill::Stretched;
	int Layer = 0;
	bool SortsByHeight = false;
	bool IsLit = false;
	bool AddsLight = false;
};
void Describe(StructBuilder<SpriteRenderer>& type);

struct TileChunk // A square of cells, of which there are only those with something in them.
{
	static constexpr int Size = 16; // Cells to each side.
	static constexpr int Farthest = 100000;

	int X = 0; // Its first cell is at X * Size.
	int Y = 0;
	std::vector<int> Tiles; // Row by row from the lowest.
};
void Describe(StructBuilder<TileChunk>& type);

// What lies in one cell of a map, and how it is written there: as one number.
struct Tile
{
	static constexpr int Nothing = -1;
	static constexpr int MostFrames = 1 << 24;
	static constexpr int FarthestCell = TileChunk::Farthest * TileChunk::Size; // To each side of the entity.

	int Frame = 0;
	bool IsFlippedX = false;
	bool IsFlippedY = false;
	bool IsTurned = false; // By a quarter, counter-clockwise. The flips come before that.

	int Pack() const
	{
		return Frame + (IsFlippedX ? MostFrames : 0) + (IsFlippedY ? MostFrames * 2 : 0) +
			   (IsTurned ? MostFrames * 4 : 0);
	}
	static Tile Unpack(int number) // Not of Nothing.
	{
		const int flags = number / MostFrames;
		return {number % MostFrames, (flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0};
	}
};

// The cell x, y reaches from x to x + 1 cells to the right of the entity, and from y to y + 1 above it. A map has no
// edges: cells may be put anywhere.
struct TileMap
{
	AssetId Texture;
	vec2 CellSize{0.0f};
	vec4 Color{1.0f};
	int Layer = 0;
	bool IsLit = false;
	std::vector<TileChunk> Chunks; // In the order of their Y and then their X.

	float Seconds = 0; // How long its moving tiles have moved, while a game is played. Not saved.

	int At(ivec2 cell) const; // A tile's number, or Tile::Nothing.
	void Put(ivec2 cell, int tile);
	void DropEmpty(); // To be called after some were taken away: chunks without tiles.
	bool IsEmpty() const;
	// The first and the last cell of the smallest rectangle around all tiles. Only if it is not empty.
	std::pair<ivec2, ivec2> Extent() const;

private:
	size_t FirstNotBefore(int x, int y) const; // Of the chunks.
};
void Describe(StructBuilder<TileMap>& type);

} // namespace Engine
