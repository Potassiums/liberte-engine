#pragma once
// Where sprites and tiles lie in the world, and what covers what. The renderer draws by it and the editor finds by it
// what is under the pointer, so that the two never disagree.
#include "Engine/Assets/SpriteSheet.h"
#include "Engine/Render/SpriteComponents.h"

#include <algorithm>
#include <compare>
#include <cstdint>
#include <span>
#include <vector>

namespace Engine
{

struct Texture;

struct FrameShape
{
	vec2 Size{1.0f}; // Metres.
	vec2 Pivot{0.5f};
	vec2 Pixels{1.0f}; // 0, 0: it reaches out of the picture, so it cannot be shown.
};
// By the numbers of the frames.
std::vector<FrameShape> ShapesOf(const Texture& texture);
// Whether there is a frame with this number that can be shown; the message says what is wrong otherwise.
Result<void> CheckFrame(std::span<const FrameShape> frames, int number, std::string_view texture);
// The same frame, or what is shown as a checkered square in its place.
FrameShape ShownShape(std::span<const FrameShape> frames, int number);

struct FlatQuad
{
	vec3 Corner{0.0f}; // Where the picture's lower left corner is: of a flipped sprite that lies elsewhere.
	vec3 Right{0.0f};  // The whole way along the picture's lower side.
	vec3 Up{0.0f};
};
inline FlatQuad QuadOf(const SpriteRenderer& sprite, const FrameShape& frame, const mat4& place)
{
	vec2 size(sprite.Size.x > 0 ? sprite.Size.x : frame.Size.x, sprite.Size.y > 0 ? sprite.Size.y : frame.Size.y);
	if (sprite.IsFlippedX)
		size.x = -size.x;
	if (sprite.IsFlippedY)
		size.y = -size.y;
	FlatQuad quad;
	quad.Right = vec3(place[0]) * size.x;
	quad.Up = vec3(place[1]) * size.y;
	quad.Corner = vec3(place[3]) - quad.Right * frame.Pivot.x - quad.Up * frame.Pivot.y;
	return quad;
}
// Which part of its frame is seen at a place of a sprite: in pixels from the frame's upper left corner, as `at` is from
// 0 to 1 of the sprite. The same as in Sprite.hlsl.
vec2 PlaceInFrame(const SpriteRenderer& sprite, const SpriteFrame& frame, float pixelsPerMetre, vec2 at);
// The same of a tile, both from 0 to 1 and from the lower left corner.
vec2 PlaceInFrame(const Tile& tile, vec2 at);

// The size of a cell in metres. `frame` is the first one of the map's texture; without a texture it is a metre.
vec2 CellSizeOf(const TileMap& map, const FrameShape& frame);

// What has the greater key covers the other. First counts the layer, then what is nearer, then what is sorted by its
// height, then the order of the outliner.
struct CoverKey
{
	uint64_t First = 0;
	uint64_t Second = 0;
	uint32_t Rank() const { return static_cast<uint32_t>(Second); }
	auto operator<=>(const CoverKey&) const = default;
};
struct CoverPlace
{
	int Layer = 0;
	float Depth = 0;  // How far away.
	float Height = 0; // How high in the picture. Only of what is sorted by it.
	bool SortsByHeight = false;
	uint32_t Rank = 0; // In the outliner.
};
inline CoverKey KeyOf(const CoverPlace& place)
{
	// In millimetres, rounded: what should be equally far away differs by a little when places are multiplied.
	constexpr double Most = double(1ull << 45), Middle = double(1ull << 46);
	const auto nearness = static_cast<uint64_t>(Middle - std::clamp(double(place.Depth) * 1000, -Most, Most) + 0.5);
	const auto layer = static_cast<uint64_t>(std::clamp(place.Layer, -32768, 32767) + 32768);
	CoverKey key{layer << 48 | nearness << 1, place.Rank};
	if (place.SortsByHeight)
	{
		const double height = std::clamp(double(place.Height) * 1000, -2e9, 2e9);
		key.First |= 1;
		key.Second |= static_cast<uint64_t>(2147483648.0 - height + 0.5) << 32;
	}
	return key;
}
// They have to be in the order of their ranks. `spare` is only there for its memory.
void SortKeys(std::vector<CoverKey>& keys, std::vector<CoverKey>& spare);

// Along which distances are measured. A flat scene, in which everything lies parallel to X and Y, may be looked at from
// the side as well: what lies in one plane must not change its order then.
vec3 DepthAxis(vec3 forward, bool isFlatScene);
inline bool IsFlat(const FlatQuad& quad)
{
	return quad.Right.z == 0 && quad.Up.z == 0;
}

} // namespace Engine
