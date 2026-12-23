#include "Engine/Math/Math.h"

#include <cmath>

namespace Engine
{

mat4 PerspectiveReversed(float verticalFov, float aspect, float nearPlane)
{
	const float scale = 1.0f / std::tan(verticalFov * 0.5f);
	mat4 projection(0.0f);
	projection[0][0] = scale / aspect;
	projection[1][1] = scale;
	projection[2][3] = -1.0f;
	projection[3][2] = nearPlane;
	return projection;
}

quat FromEulerDegrees(vec3 degrees)
{
	const vec3 r = glm::radians(degrees);
	return glm::angleAxis(r.y, vec3(0, 1, 0)) * glm::angleAxis(r.x, vec3(1, 0, 0)) * glm::angleAxis(r.z, vec3(0, 0, 1));
}

vec3 ToEulerDegrees(quat rotation)
{
	// Read off the product of the three matrices. m[column][row].
	const mat3 m = glm::mat3_cast(glm::normalize(rotation));
	const float cosPitch = std::hypot(m[2][0], m[2][2]);
	const float pitch = std::atan2(-m[2][1], cosPitch);
	// Straight up or down, yaw and roll turn around the same axis.
	const bool isVertical = cosPitch < 1e-5f;
	const float yaw = isVertical ? std::atan2(-m[0][2], m[0][0]) : std::atan2(m[2][0], m[2][2]);
	const float roll = isVertical ? 0.0f : std::atan2(m[0][1], m[1][1]);
	return glm::degrees(vec3(pitch, yaw, roll));
}

quat LookRotation(vec3 direction)
{
	const vec3 ahead = glm::normalize(direction);
	const vec3 up = std::abs(ahead.y) > 0.9999f ? vec3(0, 0, ahead.y > 0 ? 1 : -1) : vec3(0, 1, 0);
	return glm::quatLookAtRH(ahead, up);
}

mat4 ToMatrix(const Placement& placement)
{
	mat4 matrix = glm::mat4_cast(placement.Rotation);
	for (int axis = 0; axis < 3; axis++)
		matrix[axis] *= placement.Scale[axis];
	matrix[3] = vec4(placement.Position, 1);
	return matrix;
}

static bool IsFlat(vec3 v)
{
	return glm::dot(v, v) < 1e-20f;
}

static vec3 Perpendicular(vec3 v)
{
	const vec3 perpendicular = std::abs(v.x) <= std::abs(v.y) ? vec3(0, v.z, -v.y) : vec3(-v.z, 0, v.x);
	return IsFlat(perpendicular) ? vec3(1, 0, 0) : perpendicular;
}

Placement FromMatrix(const mat4& matrix)
{
	const mat3 m(matrix);
	Placement placement;
	placement.Position = vec3(matrix[3]);
	placement.Scale = vec3(glm::length(m[0]), glm::length(m[1]), glm::length(m[2]));

	// Three axes at right angles that turn the right way. One that is scaled to 0 says nothing about its direction, so
	// any that fits the others does.
	const float mirror = glm::determinant(m) < 0 ? -1.0f : 1.0f;
	placement.Scale.x *= mirror;
	vec3 x = m[0] * mirror;
	vec3 y = m[1];
	if (IsFlat(x))
		x = glm::cross(y, m[2]);
	if (IsFlat(x))
		x = Perpendicular(IsFlat(y) ? m[2] : y);
	x = glm::normalize(x);
	y -= x * glm::dot(x, y);
	if (IsFlat(y))
		y = glm::cross(m[2], x);
	if (IsFlat(y))
		y = Perpendicular(x);
	y = glm::normalize(y);
	placement.Rotation = glm::normalize(glm::quat_cast(mat3(x, y, glm::cross(x, y))));
	return placement;
}

} // namespace Engine
