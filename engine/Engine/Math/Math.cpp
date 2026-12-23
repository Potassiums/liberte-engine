#include "Engine/Math/Math.h"

#include <algorithm>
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

vec3 ToEulerDegrees(quat rotation, vec3 near)
{
	// In double precision: close to straight up or down the last digits decide.
	const glm::dmat3 m = glm::mat3_cast(glm::normalize(glm::dquat(rotation)));
	const double cosPitch = std::hypot(m[2][0], m[2][2]);
	glm::dvec3 angles(glm::degrees(std::atan2(-m[2][1], cosPitch)), 0, 0);
	if (cosPitch > 1e-6)
	{
		angles.y = glm::degrees(std::atan2(m[2][0], m[2][2]));
		angles.z = glm::degrees(std::atan2(m[0][1], m[1][1]));
	}
	else // Yaw and roll turn around the same axis: roll stays, yaw does all of it.
	{
		angles.z = near.z;
		angles.y = glm::degrees(std::atan2(-m[0][2], m[0][0])) + (angles.x > 0 ? angles.z : -angles.z);
	}
	const auto bringNear = [&](glm::dvec3 a)
	{
		for (int i = 0; i < 3; i++)
			a[i] += 360 * std::round((static_cast<double>(near[i]) - a[i]) / 360);
		return a;
	};
	const glm::dvec3 to(near), first = bringNear(angles);
	const glm::dvec3 second = bringNear({180 - angles.x, angles.y + 180, angles.z + 180});
	return vec3(glm::distance(second, to) < glm::distance(first, to) - 1e-3 ? second : first);
}

quat MixRotations(quat from, quat to, float share)
{
	float cosine = glm::dot(from, to);
	if (cosine < 0)
	{
		to = -to;
		cosine = -cosine;
	}
	// Up to 16 degrees apart a straight line is as good (less than 0.01 degrees off), and much faster.
	if (cosine > 0.99f)
		return glm::normalize(from * (1 - share) + to * share);
	const float angle = std::acos(std::min(cosine, 1.0f));
	return glm::normalize((from * std::sin((1 - share) * angle) + to * std::sin(share * angle)) / std::sin(angle));
}

quat LookRotation(vec3 direction)
{
	const vec3 ahead = glm::normalize(direction);
	const vec3 up = std::abs(ahead.y) > 0.9999f ? vec3(0, 0, ahead.y > 0 ? 1 : -1) : vec3(0, 1, 0);
	return glm::quatLookAtRH(ahead, up);
}

mat4 ToMatrix(const Placement& placement)
{
	// Written out because it is needed for every joint of every character, and three times as fast like this.
	const quat& q = placement.Rotation;
	const vec3 &scale = placement.Scale, &position = placement.Position;
	const float x2 = q.x + q.x, y2 = q.y + q.y, z2 = q.z + q.z;
	const float xx = q.x * x2, yy = q.y * y2, zz = q.z * z2, xy = q.x * y2, xz = q.x * z2, yz = q.y * z2;
	const float wx = q.w * x2, wy = q.w * y2, wz = q.w * z2;
	return mat4((1 - yy - zz) * scale.x, (xy + wz) * scale.x, (xz - wy) * scale.x, 0, //
		(xy - wz) * scale.y, (1 - xx - zz) * scale.y, (yz + wx) * scale.y, 0,         //
		(xz + wy) * scale.z, (yz - wx) * scale.z, (1 - xx - yy) * scale.z, 0,         //
		position.x, position.y, position.z, 1);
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
