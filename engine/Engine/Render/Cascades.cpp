#include "Engine/Render/Cascades.h"

#include <algorithm>
#include <cmath>

namespace Engine
{

// Between equal steps and steps that grow by the same factor: how much of the latter.
static constexpr float s_Growing = 0.85f;

static mat4 LookAlong(vec3 from, vec3 direction, vec3 up)
{
	return glm::lookAtRH(from, from + direction, up);
}

std::array<ShadowMap, s_CascadeCount> FitCascades(
	const RenderCamera& camera, float aspect, vec3 direction, float distance, uint32_t mapSize)
{
	const vec3 up = std::abs(direction.y) > 0.99f ? vec3(1, 0, 0) : vec3(0, 1, 0);
	const mat4 turn = LookAlong(vec3(0), direction, up);
	const vec3 ahead = camera.Rotation * vec3(0, 0, -1);
	const bool isPerspective = camera.Lens.Kind == Projection::Perspective;
	const float nearest = std::max(camera.Lens.Near, 0.05f), farthest = std::max(distance, nearest * 2);
	const float height =
		isPerspective ? std::tan(glm::radians(camera.Lens.FieldOfView) * 0.5f) : camera.Lens.Height * 0.5f;
	const float corner = height * std::sqrt(1 + aspect * aspect); // From the middle of the picture to its corner.

	std::array<ShadowMap, s_CascadeCount> maps;
	float from = nearest;
	for (int i = 0; i < s_CascadeCount; i++)
	{
		const float part = static_cast<float>(i + 1) / s_CascadeCount;
		const float even = nearest + (farthest - nearest) * part;
		const float growing = nearest * std::pow(farthest / nearest, part);
		const float to = even + (growing - even) * s_Growing;

		// The ball through the corners at both ends, or around the far end if that is wider than the part is deep.
		float middle = (from + to) * 0.5f;
		float radius = 0;
		if (isPerspective)
		{
			middle = std::min((from + to) * 0.5f * (1 + corner * corner), to);
			radius = glm::length(vec2(to - middle, corner * to));
		}
		else
			radius = glm::length(vec2(to - middle, corner));
		radius = std::ceil(radius * 16) / 16; // Not another size for each rounding error.

		// The outermost texels are never asked for by what is inside: a blurred edge needs them.
		const float half = radius * static_cast<float>(mapSize) / static_cast<float>(mapSize - 20);
		const float texel = 2 * half / static_cast<float>(mapSize);
		vec3 center = vec3(turn * vec4(camera.Position + ahead * middle, 1));
		center.x = std::round(center.x / texel) * texel;
		center.y = std::round(center.y / texel) * texel;

		mat4 clip(1.0f);
		clip[0][0] = 1 / half;
		clip[1][1] = 1 / half;
		clip[2][2] = -1 / (2 * radius); // Along -Z, from 0 at the near side of the ball to 1 at the far one.
		clip[3] = vec4(-center.x / half, -center.y / half, (center.z + radius) / (2 * radius), 1);
		maps[static_cast<size_t>(i)] = {clip * turn, texel};
		from = to;
	}
	return maps;
}

static ShadowMap LampShadow(vec3 position, vec3 direction, vec3 up, float halfAngle, float range, uint32_t mapSize)
{
	const float nearest = std::min(0.05f, range * 0.1f), size = std::tan(halfAngle);
	mat4 clip(0.0f);
	clip[0][0] = 1 / size;
	clip[1][1] = 1 / size;
	clip[2][2] = -range / (range - nearest);
	clip[2][3] = -1;
	clip[3][2] = -nearest * range / (range - nearest);
	return {clip * LookAlong(position, direction, up), 2 * size / static_cast<float>(mapSize)};
}

ShadowMap SpotShadow(const RenderLight& light, uint32_t mapSize)
{
	const vec3 up = std::abs(light.Direction.y) > 0.99f ? vec3(1, 0, 0) : vec3(0, 1, 0);
	const float wider =
		std::atan(std::tan(light.OuterAngle) * static_cast<float>(mapSize) / static_cast<float>(mapSize - 20));
	return LampShadow(light.Position, light.Direction, up, wider, light.Range, mapSize);
}

ShadowMap PointShadow(const RenderLight& light, int side, uint32_t mapSize)
{
	vec3 direction(0);
	direction[side / 2] = side % 2 ? -1.0f : 1.0f;
	const vec3 up = side / 2 == 1 ? vec3(1, 0, 0) : vec3(0, 1, 0);
	const float wider = std::atan(static_cast<float>(mapSize) / static_cast<float>(mapSize - 20));
	return LampShadow(light.Position, direction, up, wider, light.Range, mapSize);
}

} // namespace Engine
