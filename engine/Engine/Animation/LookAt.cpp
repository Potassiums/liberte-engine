#include "Engine/Animation/LookAt.h"

#include <cmath>

namespace Engine
{

namespace
{

// The shortest way from one direction to another.
quat Between(vec3 from, vec3 to)
{
	const float along = glm::dot(from, to);
	if (along < -0.99999f) // Half a turn, around whatever lies across.
	{
		const vec3 other = std::abs(from.x) < 0.7f ? vec3(1, 0, 0) : vec3(0, 1, 0);
		const vec3 around = glm::normalize(glm::cross(from, other));
		return quat(0, around.x, around.y, around.z);
	}
	const vec3 across = glm::cross(from, to);
	return glm::normalize(quat(1 + along, across.x, across.y, across.z));
}

} // namespace

quat TurnTowards(quat now, vec3 axis, vec3 up, vec3 way, vec3 upwards)
{
	const vec3 side = glm::cross(up, axis), upright = upwards - way * glm::dot(upwards, way);
	if (glm::length(side) < 0.5f || glm::length(upright) < 1e-3f)
		return glm::normalize(Between(glm::normalize(now * axis), way) * now);
	const vec3 above = glm::normalize(upright);
	const mat3 own(side, up, axis), wanted(glm::cross(above, way), above, way);
	return glm::normalize(glm::quat_cast(wanted * glm::transpose(own)));
}

void AimJoint(const Skeleton& skeleton, std::span<Placement> pose, const JointAim& aim)
{
	if (aim.Joint < 0 || aim.Strength <= 0)
		return;
	const auto joint = static_cast<size_t>(aim.Joint);
	std::vector<size_t> above;
	for (int at = skeleton.Joints[joint].Parent; at >= 0; at = skeleton.Joints[above.back()].Parent)
		above.push_back(static_cast<size_t>(at));
	mat4 place(1.0f);
	quat turned(1, 0, 0, 0);
	for (size_t i = above.size(); i-- > 0;)
	{
		place = MultiplyPlaces(place, ToMatrix(pose[above[i]]));
		turned = turned * pose[above[i]].Rotation;
	}
	Placement& own = pose[joint];
	const vec3 way = aim.Target - vec3(place * vec4(own.Position, 1));
	const float away = glm::length(way);
	if (!std::isfinite(away) || away < 1e-5f)
		return;
	const quat wanted = TurnTowards(turned * own.Rotation, aim.Axis, aim.Up, way / away, aim.Upwards);
	own.Rotation = glm::normalize(MixRotations(own.Rotation, glm::inverse(turned) * wanted, aim.Strength));
}

} // namespace Engine
