#include "Engine/Render/SpriteComponents.h"

#include <algorithm>
#include <format>

namespace Engine
{

namespace
{

constexpr std::string_view s_LayerNote = "Higher ones cover lower ones, whatever is nearer. Meshes are in layer 0";
constexpr std::string_view s_LitNote = "Whether lights shine on it. If not, it shows its colours as they are";
constexpr FieldOptions s_Tint = {
	.Note = "Linear, with the opacity last. Multiplied with the picture. Above 1 it glows, with PostEffects.Bloom",
	.Min = 0,
	.IsColor = true};

// Rounds down also below zero, where a division does not.
int ChunkOf(int cell)
{
	return cell >= 0 ? cell / TileChunk::Size : (cell + 1) / TileChunk::Size - 1;
}

size_t PlaceIn(const TileChunk& chunk, ivec2 cell)
{
	return static_cast<size_t>(
		(cell.y - chunk.Y * TileChunk::Size) * TileChunk::Size + cell.x - chunk.X * TileChunk::Size);
}

} // namespace

void Describe(EnumBuilder<SpriteFill>& type)
{
	type.Name("SpriteFill");
	type.Value("Stretched", SpriteFill::Stretched, "The frame is stretched to the Size");
	type.Value("Sliced", SpriteFill::Sliced,
		"The Border of the frame keeps its size and only what is between is stretched: for windows and buttons");
	type.Value("Tiled", SpriteFill::Tiled, "The frame is repeated, from the upper left corner");
}

void Describe(StructBuilder<SpriteRenderer>& type)
{
	type.Name("SpriteRenderer")
		.Note("Draws a picture, or a frame of it, flat in the entity's plane of X and Y. How large it is and how it is "
			  "cut is in the texture's Sheet");
	type.Field("Texture", &SpriteRenderer::Texture, {.AssetKind = "Texture"});
	type.Field("Frame", &SpriteRenderer::Frame, {.Note = "Its number in the texture's Sheet", .Min = 0});
	type.Field("Color", &SpriteRenderer::Color, s_Tint);
	type.Field("IsFlippedX", &SpriteRenderer::IsFlippedX, {.Note = "Looks the other way, mirrored at its pivot"});
	type.Field("IsFlippedY", &SpriteRenderer::IsFlippedY, {.Note = "Upside down, mirrored at its pivot"});
	type.Field("Size", &SpriteRenderer::Size,
		{.Note = "Width and height. Where one is 0: as large as the frame's pixels make it", .Unit = "m", .Min = 0});
	type.Field("Fill", &SpriteRenderer::Fill, {.Note = "What happens when Size is not that of the frame"});
	type.Field("Layer", &SpriteRenderer::Layer, {.Note = s_LayerNote});
	type.Field("SortsByHeight", &SpriteRenderer::SortsByHeight,
		{.Note = "For games seen from above: what stands lower in the picture covers what stands higher. In its layer "
				 "it covers all that does not sort by height"});
	type.Field("IsLit", &SpriteRenderer::IsLit, {.Note = s_LitNote});
	type.Field("AddsLight", &SpriteRenderer::AddsLight,
		{.Note = "Makes what is behind it brighter instead of covering it: for fire, beams and sparks"});
}

void Describe(StructBuilder<TileChunk>& type)
{
	type.Name("TileChunk");
	type.Field("X", &TileChunk::X, {.Min = -TileChunk::Farthest, .Max = TileChunk::Farthest});
	type.Field("Y", &TileChunk::Y, {.Min = -TileChunk::Farthest, .Max = TileChunk::Farthest});
	type.Field("Tiles", &TileChunk::Tiles,
		{.Note = "16 rows of 16, from the lowest. -1: nothing; else the frame's number, plus 16777216 if it is "
				 "flipped to the side, 33554432 upside down and 67108864 if turned by a quarter",
			.Min = Tile::Nothing,
			.Max = Tile::MostFrames * 8.0 - 1});
	type.Check(
		[](const TileChunk& chunk) -> Result<void>
		{
			constexpr size_t Count = TileChunk::Size * TileChunk::Size;
			if (chunk.Tiles.size() != Count)
				return Error{std::format("a chunk needs {} tiles and has {}", Count, chunk.Tiles.size())};
			return {};
		});
}

void Describe(StructBuilder<TileMap>& type)
{
	type.Name("TileMap").Note(
		"Draws frames of a texture in cells beside each other: the ground and the walls of a level. "
		"TileMap.Write, Paint, Fill and Flood put them there, TileMap.Read tells what is there");
	type.Field("Texture", &TileMap::Texture,
		{.Note = "Its Sheet says what the frames are. Null: every tile is a plain square", .AssetKind = "Texture"});
	type.Field("CellSize", &TileMap::CellSize,
		{.Note = "Where one is 0: as large as the pixels of the texture's first frame make it. Others are stretched",
			.Unit = "m",
			.Min = 0});
	type.Field("Color", &TileMap::Color, s_Tint);
	type.Field("Layer", &TileMap::Layer, {.Note = s_LayerNote});
	type.Field("IsLit", &TileMap::IsLit, {.Note = s_LitNote});
	type.Field("Chunks", &TileMap::Chunks,
		{.Note = "Squares of cells, only those with something in them, in the order of their Y and then X",
			.IsWhole = true});
	type.Check(
		[](const TileMap& map) -> Result<void>
		{
			for (size_t i = 1; i < map.Chunks.size(); i++)
			{
				const TileChunk &before = map.Chunks[i - 1], &chunk = map.Chunks[i];
				if (std::pair(before.Y, before.X) == std::pair(chunk.Y, chunk.X))
					return Error{std::format("there are two Chunks at {}, {}", chunk.X, chunk.Y)};
				if (std::pair(before.Y, before.X) > std::pair(chunk.Y, chunk.X))
					return Error{std::format("the chunk at {}, {} has to come before that at {}, {}: they are in the "
											 "order of their Y and then their X",
						chunk.X, chunk.Y, before.X, before.Y)};
			}
			return {};
		});
}

size_t TileMap::FirstNotBefore(int x, int y) const
{
	const auto found = std::ranges::lower_bound(
		Chunks, std::pair(y, x), {}, [](const TileChunk& chunk) { return std::pair(chunk.Y, chunk.X); });
	return static_cast<size_t>(found - Chunks.begin());
}

int TileMap::At(ivec2 cell) const
{
	const int x = ChunkOf(cell.x), y = ChunkOf(cell.y);
	const size_t at = FirstNotBefore(x, y);
	return at < Chunks.size() && Chunks[at].X == x && Chunks[at].Y == y ? Chunks[at].Tiles[PlaceIn(Chunks[at], cell)]
																		: Tile::Nothing;
}

void TileMap::Put(ivec2 cell, int tile)
{
	const int x = ChunkOf(cell.x), y = ChunkOf(cell.y);
	const size_t at = FirstNotBefore(x, y);
	if (at == Chunks.size() || Chunks[at].X != x || Chunks[at].Y != y)
	{
		if (tile == Tile::Nothing)
			return;
		Chunks.insert(Chunks.begin() + static_cast<std::ptrdiff_t>(at),
			{x, y, std::vector<int>(TileChunk::Size * TileChunk::Size, Tile::Nothing)});
	}
	Chunks[at].Tiles[PlaceIn(Chunks[at], cell)] = tile;
}

void TileMap::DropEmpty()
{
	std::erase_if(Chunks, [](const TileChunk& chunk)
		{ return std::ranges::all_of(chunk.Tiles, [](int tile) { return tile == Tile::Nothing; }); });
}

bool TileMap::IsEmpty() const
{
	return std::ranges::all_of(Chunks, [](const TileChunk& chunk)
		{ return std::ranges::all_of(chunk.Tiles, [](int tile) { return tile == Tile::Nothing; }); });
}

std::pair<ivec2, ivec2> TileMap::Extent() const
{
	ivec2 first(std::numeric_limits<int>::max()), last(std::numeric_limits<int>::min());
	for (const TileChunk& chunk : Chunks)
		for (int i = 0; i < static_cast<int>(chunk.Tiles.size()); i++)
			if (chunk.Tiles[static_cast<size_t>(i)] != Tile::Nothing)
			{
				const ivec2 cell =
					ivec2(chunk.X, chunk.Y) * TileChunk::Size + ivec2(i % TileChunk::Size, i / TileChunk::Size);
				first = glm::min(first, cell);
				last = glm::max(last, cell);
			}
	return {first, last};
}

} // namespace Engine
