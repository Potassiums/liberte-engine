#include "Engine/Physics/SolidTiles.h"

#include "Engine/Math/Outline.h"

#include <algorithm>
#include <array>

namespace Engine
{

// The other way around than PlaceInFrame of a tile: where in its cell a place of the frame is.
static vec2 PlaceInCell(const Tile& tile, vec2 at)
{
	at = {tile.IsFlippedX ? 1 - at.x : at.x, tile.IsFlippedY ? 1 - at.y : at.y};
	return tile.IsTurned ? vec2(1 - at.y, at.x) : at;
}

SolidTiles::SolidTiles(const SpriteSheet& sheet, uvec2 picture)
{
	for (const TileShape& shape : sheet.TileShapes)
		for (const int number : shape.Frames)
		{
			const std::optional<SpriteFrame> frame = sheet.FrameAt(number, picture);
			if (!frame)
				continue;
			std::vector<vec2>& points = m_Shapes[number];
			for (const vec2& point : shape.Points)
			{
				const vec2 at = glm::min(point / frame->Size, vec2(1));
				points.push_back({at.x, 1 - at.y});
			}
		}
}

void SolidTiles::PiecesOf(const TileChunk& chunk, std::vector<SolidPiece>& out) const
{
	constexpr int Size = TileChunk::Size;
	const vec2 first = vec2(ivec2(chunk.X, chunk.Y) * Size);
	std::array<bool, Size * Size> isWhole{};
	for (int i = 0; i < Size * Size; i++)
	{
		const int number = chunk.Tiles[static_cast<size_t>(i)];
		if (number == Tile::Nothing)
			continue;
		const Tile tile = Tile::Unpack(number);
		const auto shape = m_Shapes.find(tile.Frame);
		if (shape == m_Shapes.end())
		{
			isWhole[static_cast<size_t>(i)] = true;
			continue;
		}
		if (shape->second.empty())
			continue;
		SolidPiece piece{vec2(Size), vec2(0), {}};
		for (const vec2& point : shape->second)
		{
			const vec2 at = PlaceInCell(tile, point);
			piece.From = glm::min(piece.From, at);
			piece.To = glm::max(piece.To, at);
			piece.Points.push_back(at);
		}
		// Squeezed to nothing by a point outside of the frame.
		if (!CheckOutline(piece.Points))
			continue;
		if (TwiceTheArea(piece.Points) < 0)
			std::ranges::reverse(piece.Points);
		const vec2 cell = first + vec2(i % Size, i / Size);
		for (vec2& point : piece.Points)
			point += cell;
		piece.From += cell;
		piece.To += cell;
		out.push_back(std::move(piece));
	}
	// Rows first, so that a floor is one piece that has nothing to stumble over; then rows of the same length on top of
	// each other.
	const auto at = [&](int x, int y) -> bool& { return isWhole[static_cast<size_t>(y * Size + x)]; };
	for (int y = 0; y < Size; y++)
		for (int x = 0; x < Size; x++)
		{
			if (!at(x, y))
				continue;
			int endX = x;
			while (endX < Size && at(endX, y))
				endX++;
			const auto isSameRow = [&](int row)
			{
				if ((x > 0 && at(x - 1, row)) || (endX < Size && at(endX, row)))
					return false;
				for (int i = x; i < endX; i++)
					if (!at(i, row))
						return false;
				return true;
			};
			int endY = y + 1;
			while (endY < Size && isSameRow(endY))
				endY++;
			for (int row = y; row < endY; row++)
				for (int i = x; i < endX; i++)
					at(i, row) = false;
			out.push_back({first + vec2(x, y), first + vec2(endX, endY), {}});
			x = endX - 1;
		}
}

} // namespace Engine
