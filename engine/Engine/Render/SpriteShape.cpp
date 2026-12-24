#include "Engine/Render/SpriteShape.h"

#include "Engine/Assets/Texture.h"

#include <algorithm>
#include <array>
#include <format>

namespace Engine
{

std::vector<FrameShape> ShapesOf(const Texture& texture)
{
	const SpriteSheet& sheet = texture.Settings.Sheet;
	const uvec2 picture = texture.Size();
	std::vector<FrameShape> shapes(static_cast<size_t>(sheet.CountFrames(picture)));
	for (size_t i = 0; i < shapes.size(); i++)
	{
		const std::optional<SpriteFrame> frame = sheet.FrameAt(static_cast<int>(i), picture);
		shapes[i].Pixels = frame ? frame->Size : vec2(0);
		if (frame)
			shapes[i] = {frame->Size / sheet.PixelsPerMetre, frame->Pivot, frame->Size};
	}
	return shapes;
}

Result<void> CheckFrame(std::span<const FrameShape> frames, int number, std::string_view texture)
{
	if (number < 0 || static_cast<size_t>(number) >= frames.size())
		return Error{std::format("the texture '{}' has no frame {}. By its Sheet it has {}, counted from 0", texture,
			number, frames.size())};
	if (frames[static_cast<size_t>(number)].Pixels.x <= 0)
		return Error{std::format("frame {} of the texture '{}' reaches out of the picture", number, texture)};
	return {};
}

FrameShape ShownShape(std::span<const FrameShape> frames, int number)
{
	const auto isShown = [&](int which)
	{
		return which >= 0 && which < static_cast<int>(frames.size()) && frames[static_cast<size_t>(which)].Pixels.x > 0;
	};
	return isShown(number) ? frames[static_cast<size_t>(number)] : isShown(0) ? frames[0] : FrameShape();
}

static float Slice(float at, float extent, float size, float first, float last)
{
	const float both = first + last, room = std::min(extent / std::max(both, 1e-3f), 1.0f);
	if (at < first * room)
		return at / room;
	if (at > extent - last * room)
		return size - (extent - at) / room;
	return first + (at - first * room) * (size - both) / std::max(extent - both * room, 1e-3f);
}

vec2 PlaceInFrame(const SpriteRenderer& sprite, const SpriteFrame& frame, float pixelsPerMetre, vec2 at)
{
	if (sprite.Fill == SpriteFill::Stretched)
		return at * frame.Size;
	const vec2 extent(sprite.Size.x > 0 ? sprite.Size.x * pixelsPerMetre : frame.Size.x,
		sprite.Size.y > 0 ? sprite.Size.y * pixelsPerMetre : frame.Size.y);
	if (sprite.Fill == SpriteFill::Tiled)
		return glm::mod(at * extent, frame.Size);
	return {Slice(at.x * extent.x, extent.x, frame.Size.x, frame.Border.x, frame.Border.z),
		Slice(at.y * extent.y, extent.y, frame.Size.y, frame.Border.y, frame.Border.w)};
}

vec2 PlaceInFrame(const Tile& tile, vec2 at)
{
	if (tile.IsTurned)
		at = vec2(at.y, 1 - at.x);
	return {tile.IsFlippedX ? 1 - at.x : at.x, tile.IsFlippedY ? 1 - at.y : at.y};
}

vec2 CellSizeOf(const TileMap& map, const FrameShape& frame)
{
	return vec2(map.CellSize.x > 0 ? map.CellSize.x : frame.Size.x, map.CellSize.y > 0 ? map.CellSize.y : frame.Size.y);
}

void SortKeys(std::vector<CoverKey>& keys, std::vector<CoverKey>& spare)
{
	if (std::ranges::is_sorted(keys)) // As it mostly is when nothing is sorted by its height.
		return;
	if (keys.size() < 512)
	{
		std::ranges::sort(keys);
		return;
	}
	// Byte by byte from the least important one, each time keeping the order there was. Most bytes are the same in all
	// keys, and the lowest four are in order already.
	CoverKey differs;
	for (const CoverKey& key : keys)
	{
		differs.First |= key.First ^ keys[0].First;
		differs.Second |= key.Second ^ keys[0].Second;
	}
	spare.resize(keys.size());
	const auto pass = [&](uint64_t CoverKey::* part, int shift)
	{
		if ((differs.*part >> shift & 0xff) == 0)
			return;
		std::array<uint32_t, 257> starts{};
		for (const CoverKey& key : keys)
			starts[(key.*part >> shift & 0xff) + 1]++;
		for (size_t i = 1; i < starts.size(); i++)
			starts[i] += starts[i - 1];
		for (const CoverKey& key : keys)
			spare[starts[key.*part >> shift & 0xff]++] = key;
		keys.swap(spare);
	};
	for (int shift = 32; shift < 64; shift += 8)
		pass(&CoverKey::Second, shift);
	for (int shift = 0; shift < 64; shift += 8)
		pass(&CoverKey::First, shift);
}

vec3 DepthAxis(vec3 forward, bool isFlatScene)
{
	return isFlatScene ? vec3(0, 0, forward.z > 0 ? 1 : -1) : forward;
}

} // namespace Engine
