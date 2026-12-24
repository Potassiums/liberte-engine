#pragma once
// Boxes along the axes around things, and what a camera or a light can see of them.
#include "Engine/Math/Math.h"

#include <array>
#include <limits>

namespace Engine
{

struct Bounds
{
	vec3 Min{std::numeric_limits<float>::infinity()};
	vec3 Max{-std::numeric_limits<float>::infinity()};

	bool IsEmpty() const { return !(Min.x <= Max.x && Min.y <= Max.y && Min.z <= Max.z); }
	void Add(vec3 point)
	{
		Min = glm::min(Min, point);
		Max = glm::max(Max, point);
	}
	void Add(const Bounds& other)
	{
		Min = glm::min(Min, other.Min);
		Max = glm::max(Max, other.Max);
	}
	vec3 Center() const { return (Min + Max) * 0.5f; }
	vec3 HalfSize() const { return (Max - Min) * 0.5f; }
};

// The box around the turned box, so it may be larger than need be.
Bounds Transformed(const Bounds& bounds, const mat4& matrix);

// What lies inside of up to six planes, whose normals point inwards.
struct Frustum
{
	std::array<vec4, 6> Planes{};
	int Count = 0;

	void Add(vec4 plane);
	// False only if it is certain that nothing of the box is inside.
	bool Touches(const Bounds& bounds) const;
};
// Of a matrix that leads to clip space with depth from 0 to 1, either way around. A plane that lies infinitely far away
// is left out.
Frustum FrustumOf(const mat4& clipFromWorld);
// Only its first four planes, which do not depend on how far one sees.
Frustum SidesOf(const mat4& clipFromWorld);

} // namespace Engine
