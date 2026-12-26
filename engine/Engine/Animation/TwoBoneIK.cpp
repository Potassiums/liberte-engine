#include "Engine/Animation/TwoBoneIK.h"

#include "Engine/Animation/LookAt.h"

#include <algorithm>
#include <cmath>

namespace Engine
{

namespace
{

constexpr float s_NoLength = 1e-5f;
// Of the upper bone's length. What bends less than the first does not say where to, and more than the second it does.
// In between it counts by and by, so that a leg that is stretched out and bent again does not jump.
constexpr float s_NoBend = 0.01f, s_Bend = 0.05f;

bool IsPlace(vec3 at)
{
	return std::isfinite(at.x) && std::isfinite(at.y) && std::isfinite(at.z);
}

vec3 Across(vec3 vector, vec3 direction) // What of it is not along the direction.
{
	return vector - direction * glm::dot(vector, direction);
}

struct Limb // Before and after.
{
	vec3 Start{0.0f}, Middle{0.0f}, End{0.0f};
	quat TurnUpper{1.0f, 0.0f, 0.0f, 0.0f}, TurnLower{1.0f, 0.0f, 0.0f, 0.0f}; // What is done to the two bones.
};

// Turns along with the plane that the limb bends in, so that a knee cap still looks to where the knee bends.
quat TurnInPlane(vec3 from, vec3 normalBefore, vec3 to, vec3 normalAfter)
{
	const mat3 before(from, normalBefore, glm::cross(from, normalBefore)),
		after(to, normalAfter, glm::cross(to, normalAfter));
	return glm::normalize(glm::quat_cast(after * glm::transpose(before)));
}

void Bend(Limb& limb, const LimbReach& reach)
{
	const float upper = glm::distance(limb.Start, limb.Middle), lower = glm::distance(limb.Middle, limb.End);
	if (upper < s_NoLength || lower < s_NoLength)
		return;
	const vec3 toEnd = limb.End - limb.Start, upperBefore = (limb.Middle - limb.Start) / upper,
			   lowerBefore = (limb.End - limb.Middle) / lower;
	const float before = glm::length(toEnd);
	const vec3 wayBefore = before > s_NoLength ? toEnd / before : upperBefore;
	const vec3 toTarget = toEnd + (reach.Target - limb.End) * reach.PositionWeight;
	const float asked = glm::length(toTarget);
	const vec3 way = asked > s_NoLength ? toTarget / asked : wayBefore;
	const float length = std::clamp(asked, std::max(std::abs(upper - lower), s_NoLength), upper + lower);

	// Where the middle goes to, seen from the line from the start to the end: as far round towards the pole as the
	// weight says, from where it was.
	const vec3 bendBefore = Across(limb.Middle - limb.Start, wayBefore), toPole = reach.Pole - limb.Start,
			   poleAcross = Across(toPole, way);
	const float bentness = glm::smoothstep(s_NoBend, s_Bend, glm::length(bendBefore) / upper);
	const bool isBent = bentness > 0,
			   hasPole = IsPlace(reach.Pole) && glm::length(poleAcross) > 1e-3f * std::max(glm::length(toPole), upper);
	vec3 bend = isBent    ? glm::normalize(Across(TurnBetween(wayBefore, way) * bendBefore, way))
				: hasPole ? glm::normalize(poleAcross)
						  : glm::normalize(glm::cross(way, std::abs(way.y) < 0.7f ? vec3(0, 1, 0) : vec3(1, 0, 0)));
	if (isBent && hasPole)
	{
		const vec3 pole = glm::normalize(poleAcross);
		const float round = std::atan2(glm::dot(glm::cross(bend, pole), way), glm::dot(bend, pole));
		// One that was nearly straight has no side of its own to leave, so it is at the pole at once.
		bend = glm::normalize(glm::angleAxis(round * std::pow(reach.PositionWeight, bentness), way) * bend);
	}

	const float along = std::clamp(
		(upper * upper + length * length - lower * lower) / (2 * upper * length), -1.0f, 1.0f); // The law of cosines.
	const vec3 upperAfter = way * along + bend * std::sqrt(1 - along * along);
	const vec3 middle = limb.Start + upperAfter * upper, end = limb.Start + way * length,
			   lowerAfter = glm::normalize(end - middle);
	limb.TurnUpper = TurnBetween(upperBefore, upperAfter);
	limb.TurnLower = TurnBetween(lowerBefore, lowerAfter);
	if (isBent)
	{
		const vec3 normalBefore = glm::normalize(glm::cross(wayBefore, bendBefore)), normal = glm::cross(way, bend);
		limb.TurnUpper =
			MixRotations(limb.TurnUpper, TurnInPlane(upperBefore, normalBefore, upperAfter, normal), bentness);
		limb.TurnLower =
			MixRotations(limb.TurnLower, TurnInPlane(lowerBefore, normalBefore, lowerAfter, normal), bentness);
	}
	limb.Middle = middle;
	limb.End = end;
}

} // namespace

std::optional<std::array<int, 3>> LimbFrom(const Skeleton& skeleton, int start)
{
	const std::vector<SkeletonJoint>& joints = skeleton.Joints;
	std::vector<int> below(joints.size(), 0); // How many follow each other below each joint.
	for (size_t i = joints.size(); i-- > 0;)
		if (joints[i].Parent >= 0)
		{
			int& above = below[static_cast<size_t>(joints[i].Parent)];
			above = std::max(above, below[i] + 1);
		}
	std::array<int, 3> limb{start, -1, -1};
	for (size_t part = 1; part < limb.size(); part++)
	{
		int& next = limb[part];
		const auto isBetter = [&](size_t joint)
		{
			if (next < 0)
				return true;
			const auto best = static_cast<size_t>(next);
			return below[joint] != below[best]
					   ? below[joint] > below[best]
					   : glm::length(joints[joint].Rest.Position) > glm::length(joints[best].Rest.Position);
		};
		for (size_t i = 0; i < joints.size(); i++)
			if (limb[part - 1] >= 0 && joints[i].Parent == limb[part - 1] && isBetter(i))
				next = static_cast<int>(i);
	}
	return limb[2] < 0 ? std::nullopt : std::optional(limb);
}

void ReachWithLimb(const Skeleton& skeleton, std::span<Placement> pose, const LimbReach& reach)
{
	if (std::ranges::any_of(reach.Joints, [](int joint) { return joint < 0; }))
		return;
	const auto placeOf = [&](size_t part) -> Placement& { return pose[static_cast<size_t>(reach.Joints[part])]; };
	Placement &start = placeOf(0), &middle = placeOf(1), &end = placeOf(2);
	const JointParent parent = ParentInModel(skeleton, pose, reach.Joints[0]);
	const mat4 startPlace = MultiplyPlaces(parent.Place, ToMatrix(start)),
			   middlePlace = MultiplyPlaces(startPlace, ToMatrix(middle)),
			   endPlace = MultiplyPlaces(middlePlace, ToMatrix(end));
	const quat upperBefore = parent.Rotation * start.Rotation, lowerBefore = upperBefore * middle.Rotation;
	quat lower = lowerBefore;
	if (reach.PositionWeight > 0 && IsPlace(reach.Target))
	{
		Limb limb{.Start = vec3(startPlace[3]), .Middle = vec3(middlePlace[3]), .End = vec3(endPlace[3])};
		Bend(limb, reach);
		const quat upper = limb.TurnUpper * upperBefore;
		lower = limb.TurnLower * lowerBefore;
		start.Rotation = glm::normalize(glm::inverse(parent.Rotation) * upper);
		middle.Rotation = glm::normalize(glm::inverse(upper) * lower);
	}
	if (reach.RotationWeight > 0)
		end.Rotation = glm::normalize(
			MixRotations(end.Rotation, glm::normalize(glm::inverse(lower) * reach.Turn), reach.RotationWeight));
}

} // namespace Engine
