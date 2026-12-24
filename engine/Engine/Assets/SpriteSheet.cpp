#include "Engine/Assets/SpriteSheet.h"

#include "Engine/Core/Image.h"
#include "Engine/Math/Outline.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine
{

namespace
{

constexpr std::string_view s_PivotNote =
	"The place of a frame that lies where the entity is, and what it is turned around: 0, 0 is its lower left corner, "
	"1, 1 its upper right one";
constexpr std::string_view s_BorderNote =
	"How much at the left, top, right and bottom keeps its size when a sprite with the Fill Sliced gets larger";

bool IsWhole(const vec2& pixels)
{
	return glm::floor(pixels) == pixels;
}

bool IsWhole(const vec4& pixels)
{
	return glm::floor(pixels) == pixels;
}

Result<void> CheckFrame(const std::string& name, vec2 size, const vec4& border)
{
	if (border.x + border.z > size.x || border.y + border.w > size.y)
		return Error{std::format("the Border of {} is larger than it: {} x {} pixels", name, size.x, size.y)};
	return {};
}

} // namespace

void Describe(StructBuilder<SpriteFrame>& type)
{
	type.Name("SpriteFrame");
	type.Field("Name", &SpriteFrame::Name, {.Note = "For people. Sprites name a frame by its number, from 0"});
	type.Field("At", &SpriteFrame::At,
		{.Note = "Its upper left corner, to the right and down from that of the picture", .Unit = "pixels", .Min = 0});
	type.Field("Size", &SpriteFrame::Size, {.Unit = "pixels", .Min = 1, .Max = 65535, .IsRequired = true});
	type.Field("Pivot", &SpriteFrame::Pivot, {.Note = s_PivotNote});
	type.Field("Border", &SpriteFrame::Border, {.Note = s_BorderNote, .Unit = "pixels", .Min = 0});
	type.Check(
		[](const SpriteFrame& frame) -> Result<void>
		{
			if (!IsWhole(frame.At) || !IsWhole(frame.Size) || !IsWhole(frame.Border))
				return Error{"At, Size and Border have to be whole pixels"};
			return CheckFrame("a frame", frame.Size, frame.Border);
		});
}

void Describe(StructBuilder<SpriteClip>& type)
{
	type.Name("SpriteClip");
	type.Field("Name", &SpriteClip::Name, {.Note = "What SpriteAnimator.Playing calls it", .IsRequired = true});
	type.Field("Frames", &SpriteClip::Frames,
		{.Note = "Their numbers, one after the other. The same one may come again", .Min = 0, .IsRequired = true});
	type.Field("Rate", &SpriteClip::Rate, {.Unit = "frames per second", .Min = 0.001, .Max = 1000});
	type.Field("Loops", &SpriteClip::Loops);
	type.Field("Next", &SpriteClip::Next,
		{.Note = "The clip that follows when one that doesn't loop has ended. Empty: its last frame stays"});
	type.Field("MovesTiles", &SpriteClip::MovesTiles,
		{.Note = "True: wherever its first frame lies in a TileMap, the clip is played there. For water and torches"});
	type.Check(
		[](const SpriteClip& clip) -> Result<void>
		{
			if (clip.Frames.empty())
				return Error{std::format("the clip \"{}\" has no Frames", clip.Name)};
			return {};
		});
}

void Describe(StructBuilder<TileShape>& type)
{
	type.Name("TileShape");
	type.Field("Frames", &TileShape::Frames, {.Note = "Their numbers", .Min = 0, .IsRequired = true});
	type.Field("Points", &TileShape::Points,
		{.Note = "The corners of what is solid, one after the other, 3 to 32, without a dent: to the right and down "
				 "from "
				 "the frame's upper left corner. Empty: nothing of it is solid",
			.Unit = "pixels",
			.Min = 0});
	type.Check(
		[](const TileShape& shape) -> Result<void>
		{
			if (shape.Points.empty())
				return {};
			if (const Result<void> good = CheckOutline(shape.Points); !good)
				return Error{std::format("what is solid {}", good.GetError().Message)};
			return {};
		});
}

void Describe(StructBuilder<SpriteSheet>& type)
{
	type.Name("SpriteSheet");
	type.Field("PixelsPerMetre", &SpriteSheet::PixelsPerMetre,
		{.Note = "How large its frames are in a scene", .Min = 0.001, .Max = 100000});
	type.Field("CellSize", &SpriteSheet::CellSize,
		{.Note = "Cuts the picture into cells of this size, numbered from 0, row by row from the upper left one. "
				 "0, 0: the whole picture is the only frame",
			.Unit = "pixels",
			.Min = 0,
			.Max = 65535});
	type.Field("Margin", &SpriteSheet::Margin,
		{.Note = "What is left and above of the first cell", .Unit = "pixels", .Min = 0, .Max = 65535});
	type.Field("Spacing", &SpriteSheet::Spacing,
		{.Note = "What is between two cells", .Unit = "pixels", .Min = 0, .Max = 65535});
	type.Field("Pivot", &SpriteSheet::Pivot, {.Note = s_PivotNote});
	type.Field("Border", &SpriteSheet::Border, {.Note = s_BorderNote, .Unit = "pixels", .Min = 0});
	type.Field("Frames", &SpriteSheet::Frames,
		{.Note = "In place of cells, for pictures of different sizes in one. Sheet.Cut finds them"});
	type.Field("Clips", &SpriteSheet::Clips, {.Note = "Movements, made up of frames"});
	type.Field("TileShapes", &SpriteSheet::TileShapes,
		{.Note = "What of a tile is solid where that is not the whole cell, for slopes, half blocks and grass. It "
				 "counts for a TileMap with a Collider of the Shape Tiles"});
	type.Check(
		[](const SpriteSheet& sheet) -> Result<void>
		{
			if (!IsWhole(sheet.CellSize) || !IsWhole(sheet.Margin) || !IsWhole(sheet.Spacing) || !IsWhole(sheet.Border))
				return Error{"CellSize, Margin, Spacing and Border have to be whole pixels"};
			if ((sheet.CellSize.x == 0) != (sheet.CellSize.y == 0))
				return Error{"a CellSize needs a width and a height. 0, 0: the whole picture is one frame"};
			for (size_t i = 0; i < sheet.Clips.size(); i++)
				for (size_t j = 0; j < i; j++)
					if (sheet.Clips[i].Name == sheet.Clips[j].Name)
						return Error{std::format("two clips are named \"{}\"", sheet.Clips[i].Name)};
			std::vector<int> shaped;
			for (const TileShape& shape : sheet.TileShapes)
				shaped.insert(shaped.end(), shape.Frames.begin(), shape.Frames.end());
			std::ranges::sort(shaped);
			if (const auto twice = std::ranges::adjacent_find(shaped); twice != shaped.end())
				return Error{std::format("TileShapes gives the frame {} two shapes", *twice)};
			return sheet.CellSize.x > 0 ? CheckFrame("a cell", sheet.CellSize, sheet.Border) : Result<void>();
		});
}

int SpriteClip::FrameAt(float seconds) const
{
	const auto count = static_cast<float>(Frames.size());
	// A little later, so that a step which should end exactly on the next frame does so.
	float at = std::floor(std::max(seconds, 0.0f) * Rate + 1e-3f);
	at = Loops ? std::fmod(at, count) : std::min(at, count - 1);
	return Frames[static_cast<size_t>(at)];
}

const SpriteClip* SpriteSheet::Find(std::string_view clip) const
{
	const auto found = std::ranges::find(Clips, clip, &SpriteClip::Name);
	return found == Clips.end() || clip.empty() ? nullptr : &*found;
}

uvec2 SpriteSheet::Cells(uvec2 picture) const
{
	if (CellSize.x <= 0 || CellSize.y <= 0)
		return uvec2(1);
	return uvec2(glm::max(glm::floor((vec2(picture) - Margin + Spacing) / (CellSize + Spacing)), vec2(0)));
}

int SpriteSheet::CountFrames(uvec2 picture) const
{
	if (!Frames.empty())
		return static_cast<int>(Frames.size());
	const uvec2 cells = Cells(picture);
	return static_cast<int>(cells.x * cells.y);
}

std::optional<SpriteFrame> SpriteSheet::FrameAt(int number, uvec2 picture) const
{
	if (number < 0 || number >= CountFrames(picture))
		return {};
	if (!Frames.empty())
	{
		const SpriteFrame& frame = Frames[static_cast<size_t>(number)];
		const vec2 end = frame.At + frame.Size;
		return end.x <= static_cast<float>(picture.x) && end.y <= static_cast<float>(picture.y) ? std::optional(frame)
																								: std::nullopt;
	}
	SpriteFrame frame{.Pivot = Pivot, .Border = Border};
	frame.Size = CellSize.x > 0 ? CellSize : vec2(picture);
	const uint32_t columns = Cells(picture).x, at = static_cast<uint32_t>(number);
	if (CellSize.x > 0)
		frame.At = Margin + vec2(at % columns, at / columns) * (CellSize + Spacing);
	return frame;
}

Result<std::vector<SpriteFrame>> FindFrames(const Image& picture, int distance, int smallest)
{
	struct Box
	{
		int Left, Top, Right, Bottom; // The last two are inside as well.
	};
	const int width = static_cast<int>(picture.Width), height = static_cast<int>(picture.Height);
	std::vector<uint8_t> isFree(static_cast<size_t>(width) * static_cast<size_t>(height));
	const auto freeAt = [&](int x, int y) -> uint8_t&
	{ return isFree[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]; };
	for (int y = 0; y < height; y++)
		for (int x = 0; x < width; x++)
			freeAt(x, y) = picture.At(static_cast<uint32_t>(x), static_cast<uint32_t>(y))[3] > 0 ? 1 : 0;

	if (std::ranges::count(isFree, uint8_t(0)) == 0)
		return Error{
			"has no transparent pixels, so nothing in it tells where a frame ends. Sheet.CellSize cuts it into "
			"cells of one size"};

	constexpr size_t MostParts = 10000; // Each is compared with each. More are noise, not pictures.
	std::vector<Box> boxes;
	std::vector<std::pair<int, int>> open;
	for (int startY = 0; startY < height; startY++)
		for (int startX = 0; startX < width; startX++)
		{
			if (!freeAt(startX, startY))
				continue;
			Box box{startX, startY, startX, startY};
			freeAt(startX, startY) = 0;
			open.assign(1, {startX, startY});
			while (!open.empty())
			{
				const auto [x, y] = open.back();
				open.pop_back();
				box = {std::min(box.Left, x), std::min(box.Top, y), std::max(box.Right, x), std::max(box.Bottom, y)};
				for (int nextY = std::max(y - 1, 0); nextY <= std::min(y + 1, height - 1); nextY++)
					for (int nextX = std::max(x - 1, 0); nextX <= std::min(x + 1, width - 1); nextX++)
						if (uint8_t& next = freeAt(nextX, nextY))
						{
							next = 0;
							open.push_back({nextX, nextY});
						}
			}
			boxes.push_back(box);
			if (boxes.size() > MostParts)
				return Error{
					std::format("falls into more than {} separate parts, so its frames cannot be told apart by "
								"what is empty between them",
						MostParts)};
		}

	// A hand that hangs beside its body belongs to it, and so does whatever lies within the box of another.
	const auto isNear = [&](const Box& a, const Box& b)
	{
		return a.Left - b.Right <= distance + 1 && b.Left - a.Right <= distance + 1 &&
			   a.Top - b.Bottom <= distance + 1 && b.Top - a.Bottom <= distance + 1;
	};
	for (size_t i = 0; i < boxes.size(); i++)
		for (size_t j = i + 1; j < boxes.size();)
		{
			if (!isNear(boxes[i], boxes[j]))
			{
				j++;
				continue;
			}
			boxes[i] = {std::min(boxes[i].Left, boxes[j].Left), std::min(boxes[i].Top, boxes[j].Top),
				std::max(boxes[i].Right, boxes[j].Right), std::max(boxes[i].Bottom, boxes[j].Bottom)};
			boxes.erase(boxes.begin() + static_cast<std::ptrdiff_t>(j));
			j = i + 1; // It has grown, so others may be near to it now.
		}
	std::erase_if(boxes,
		[&](const Box& box) { return box.Right - box.Left + 1 < smallest && box.Bottom - box.Top + 1 < smallest; });

	// By rows, as they are read. What overlaps the first of a row by half its height or more stands in that row.
	std::ranges::stable_sort(boxes, {}, &Box::Top);
	for (size_t first = 0; first < boxes.size();)
	{
		const Box row = boxes[first];
		const auto begin = boxes.begin() + static_cast<std::ptrdiff_t>(first);
		const auto end = std::stable_partition(begin, boxes.end(),
			[&](const Box& box) { return 2 * (row.Bottom - box.Top + 1) >= row.Bottom - row.Top + 1; });
		std::stable_sort(begin, end, [](const Box& a, const Box& b) { return a.Left < b.Left; });
		first = static_cast<size_t>(end - boxes.begin());
	}
	if (boxes.empty())
		return Error{std::format("has nothing in it that is {} pixels large", smallest)};
	std::vector<SpriteFrame> frames;
	for (const Box& box : boxes)
		frames.push_back(
			{.At = vec2(box.Left, box.Top), .Size = vec2(box.Right - box.Left + 1, box.Bottom - box.Top + 1)});
	return frames;
}

} // namespace Engine
