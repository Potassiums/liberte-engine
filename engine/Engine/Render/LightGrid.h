#pragma once
// Which lamps reach which part of the picture, so that no pixel has to ask all of them. The view is cut into columns,
// rows and slices of depth, and each of these cells lists its lamps.
#include "Engine/Render/RenderScene.h"

#include <span>

namespace Engine
{

struct LightGrid
{
	static constexpr uint32_t Columns = 16, Rows = 9, Slices = 24;

	struct Cell
	{
		uint32_t First = 0;
		uint32_t Count = 0;
	};
	std::vector<Cell> Cells; // Slice by slice from the nearest, row by row from the top.
	std::vector<uint32_t> Lamps;
	// slice = log2(depth) * SliceScale + SliceOffset; what is nearer or farther than all belongs to the first or last.
	float SliceScale = 0;
	float SliceOffset = 0;
};

// `lights` are only the lamps; their places in it are what the cells list. `clipScale` is the diagonal of the
// projection matrix.
LightGrid MakeLightGrid(
	std::span<const RenderLight> lights, const mat4& viewFromWorld, vec2 clipScale, bool isOrthographic);

} // namespace Engine
