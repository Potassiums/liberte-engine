#include "Engine/Animation/LookAt.h"

#include <cmath>

namespace Engine
{

quat TurnBetween(vec3 from, vec3 to)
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

quat TurnTowards(quat now, vec3 axis, vec3 up, vec3 way, vec3 upwards)
{
	const vec3 side = glm::cross(up, axis), upright = upwards - way * glm::dot(upwards, way);
	if (glm::length(side) < 0.5f || glm::length(upright) < 1e-3f)
		return glm::normalize(TurnBetween(glm::normalize(now * axis), way) * now);
	const vec3 above = glm::normalize(upright);
	const mat3 own(side, up, axis), wanted(glm::cross(above, way), above, way);
	return glm::normalize(glm::quat_cast(wanted * glm::transpose(own)));
}

JointParent ParentInModel(const Skeleton& skeleton, std::span<const Placement> pose, int joint)
{
	std::vector<size_t> above;
	for (int at = skeleton.Joints[static_cast<size_t>(joint)].Parent; at >= 0;
		at = skeleton.Joints[above.back()].Parent)
		above.push_back(static_cast<size_t>(at));
	JointParent parent;
	for (size_t i = above.size(); i-- > 0;)
	{
		parent.Place = MultiplyPlaces(parent.Place, ToMatrix(pose[above[i]]));
		parent.Rotation = parent.Rotation * pose[above[i]].Rotation;
	}
	return parent;
}

void AimJoint(const Skeleton& skeleton, std::span<Placement> pose, const JointAim& aim)
{
	if (aim.Joint < 0 || aim.Strength <= 0)
		return;
	const JointParent parent = ParentInModel(skeleton, pose, aim.Joint);
	Placement& own = pose[static_cast<size_t>(aim.Joint)];
	const vec3 way = aim.Target - vec3(parent.Place * vec4(own.Position, 1));
	const float away = glm::length(way);
	if (!std::isfinite(away) || away < 1e-5f)
		return;
	const quat wanted = TurnTowards(parent.Rotation * own.Rotation, aim.Axis, aim.Up, way / away, aim.Upwards);
	own.Rotation = glm::normalize(MixRotations(own.Rotation, glm::inverse(parent.Rotation) * wanted, aim.Strength));
}

} // namespace Engine
