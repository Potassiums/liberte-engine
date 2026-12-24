#pragma once
// How a picture is cut into frames, for sprites and tiles, and which of them make up a movement. Each picture has one,
// as part of its import settings. Without any setting the whole picture is the only frame.
//
// Everything in it is counted in the picture's pixels, to the right and down from its upper left corner.
#include "Engine/Reflect/Type.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

struct Image;

struct SpriteFrame
{
	std::string Name;
	vec2 At{0.0f};
	vec2 Size{0.0f};
	vec2 Pivot{0.5f};
	vec4 Border{0.0f};
};
void Describe(StructBuilder<SpriteFrame>& type);

struct SpriteClip
{
	std::string Name;
	std::vector<int> Frames;
	float Rate = 10;
	bool Loops = true;
	std::string Next;
	bool MovesTiles = false;

	float Seconds() const { return static_cast<float>(Frames.size()) / Rate; }
	// What it shows after so many seconds. It has to have frames.
	int FrameAt(float seconds) const;
};
void Describe(StructBuilder<SpriteClip>& type);

// What of some frames is solid when they are tiles, for a Collider with the Shape Tiles. Of all others it is the whole
// cell.
struct TileShape
{
	std::vector<int> Frames;
	std::vector<vec2> Points;
};
void Describe(StructBuilder<TileShape>& type);

struct SpriteSheet
{
	float PixelsPerMetre = 100;
	vec2 CellSize{0.0f};
	vec2 Margin{0.0f};
	vec2 Spacing{0.0f};
	vec2 Pivot{0.5f};
	vec4 Border{0.0f};
	std::vector<SpriteFrame> Frames;
	std::vector<SpriteClip> Clips;
	std::vector<TileShape> TileShapes;

	const SpriteClip* Find(std::string_view clip) const; // Null: there is none.
	// How many cells fit beside and below each other. The whole picture is one.
	uvec2 Cells(uvec2 picture) const;
	int CountFrames(uvec2 picture) const;
	// Without a name if it is a cell. None: there is no frame with this number.
	std::optional<SpriteFrame> FrameAt(int number, uvec2 picture) const;
};
void Describe(StructBuilder<SpriteSheet>& type);

// The parts of a picture that are surrounded by nothing, from the top row to the lowest and from left to right. What
// lies no more than `distance` pixels apart counts as one, and what is smaller than `smallest` both ways is left out.
// The message of an error goes on after the picture's name.
Result<std::vector<SpriteFrame>> FindFrames(const Image& picture, int distance, int smallest);

} // namespace Engine
