#pragma once
// Where the shadow maps look from.
#include "Engine/Render/RenderScene.h"

#include <array>

namespace Engine
{

struct ShadowMap
{
	mat4 ClipFromWorld{1.0f}; // Depth from 0 at the light to 1.
	float TexelSize = 0;      // In the world; of a perspective one, a metre away from the light.
};

inline constexpr int s_CascadeCount = 4;

// A sun's shadows are drawn into several maps, each for a farther and larger part of what the camera sees. Each is
// fitted around the ball that holds its part, whose size does not change when the camera turns, and moves by whole
// texels only: so the edges of shadows stay still while the camera moves. What stands between the sun and a map's box
// has to be drawn into it as well, pressed flat onto its near side.
std::array<ShadowMap, s_CascadeCount> FitCascades(
	const RenderCamera& camera, float aspect, vec3 direction, float distance, uint32_t mapSize);

ShadowMap SpotShadow(const RenderLight& light, uint32_t mapSize);
// The side of a cube: +X, -X, +Y, -Y, +Z, -Z. A little wider than that, so that a blurred edge finds what it needs.
ShadowMap PointShadow(const RenderLight& light, int side, uint32_t mapSize);

} // namespace Engine
