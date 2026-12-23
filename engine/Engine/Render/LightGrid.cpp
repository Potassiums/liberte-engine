#include "Engine/Render/LightGrid.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

namespace Engine
{

static constexpr float s_Nearest = 0.5f, s_Farthest = 200; // Where the first slice ends and the last begins, about.

LightGrid MakeLightGrid(
	std::span<const RenderLight> lights, const mat4& viewFromWorld, vec2 clipScale, bool isOrthographic)
{
	LightGrid grid;
	grid.SliceScale = static_cast<float>(LightGrid::Slices) / std::log2(s_Farthest / s_Nearest);
	grid.SliceOffset = -std::log2(s_Nearest) * grid.SliceScale;
	const auto begin = [&](uint32_t slice)
	{ return slice == 0 ? 0.0f : std::exp2((static_cast<float>(slice) - grid.SliceOffset) / grid.SliceScale); };
	const auto end = [&](uint32_t slice)
	{ return slice + 1 == LightGrid::Slices ? std::numeric_limits<float>::infinity() : begin(slice + 1); };

	// The cells each lamp reaches, by the box around its ball in every slice: never too few, sometimes some too many.
	struct Reach
	{
		uint32_t Cell, Lamp;
	};
	std::vector<Reach> reaches;
	for (uint32_t lamp = 0; lamp < lights.size(); lamp++)
	{
		const vec3 center = vec3(viewFromWorld * vec4(lights[lamp].Position, 1));
		const float radius = lights[lamp].Range, depth = -center.z;
		for (uint32_t slice = 0; slice < LightGrid::Slices; slice++)
		{
			const float from = std::max(begin(slice), depth - radius), to = std::min(end(slice), depth + radius);
			if (from > to)
				continue;
			const float off = std::max({from - depth, depth - to, 0.0f}); // Of the slice from the ball's middle.
			const float wide = std::sqrt(std::max(radius * radius - off * off, 0.0f));
			const auto cells = [&](float middle, float scale, uint32_t count,
								   bool isDown) -> std::pair<uint32_t, uint32_t>
			{
				float low = (middle - wide) * scale, high = (middle + wide) * scale;
				if (!isOrthographic)
				{
					if (from < 1e-3f)
						return {0, count};
					low /= low < 0 ? from : to;
					high /= high > 0 ? from : to;
				}
				if (isDown)
					std::tie(low, high) = std::pair(-high, -low);
				const auto place = [&](float clip) { return (clip * 0.5f + 0.5f) * static_cast<float>(count); };
				if (place(high) < 0 || place(low) >= static_cast<float>(count))
					return {0, 0};
				const float last = static_cast<float>(count - 1);
				return {static_cast<uint32_t>(std::clamp(place(low), 0.0f, last)),
					static_cast<uint32_t>(std::clamp(place(high), 0.0f, last)) + 1};
			};
			const auto [left, right] = cells(center.x, clipScale.x, LightGrid::Columns, false);
			const auto [top, bottom] = cells(center.y, clipScale.y, LightGrid::Rows, true);
			for (uint32_t row = top; row < bottom; row++)
				for (uint32_t column = left; column < right; column++)
					reaches.push_back({(slice * LightGrid::Rows + row) * LightGrid::Columns + column, lamp});
		}
	}

	grid.Cells.resize(size_t(LightGrid::Columns) * LightGrid::Rows * LightGrid::Slices);
	for (const Reach& reach : reaches)
		grid.Cells[reach.Cell].Count++;
	uint32_t first = 0;
	for (LightGrid::Cell& cell : grid.Cells)
	{
		cell.First = first;
		first += cell.Count;
		cell.Count = 0;
	}
	grid.Lamps.resize(reaches.size());
	for (const Reach& reach : reaches)
	{
		LightGrid::Cell& cell = grid.Cells[reach.Cell];
		grid.Lamps[cell.First + cell.Count++] = reach.Lamp;
	}
	return grid;
}

} // namespace Engine
