#pragma once
// Bends a limb so that its end is at a place: a foot on a step, a hand on a railing. A limb is three joints, each the
// parent of the next, such as thigh, calf and foot. The bones between them keep their lengths.
#include "Engine/Animation/Skeleton.h"

#include <array>
#include <optional>

namespace Engine
{

struct LimbReach
{
	std::array<int, 3> Joints{-1, -1, -1}; // Where it begins, where it bends and where it ends.
	// All of these in the model.
	vec3 Target{0.0f}; // Of the end.
	quat Turn{1.0f, 0.0f, 0.0f, 0.0f};
	vec3 Pole{0.0f}; // Where the middle joint points.
	// 0: as it was. 1: the end is there, or as near as the limb is long. In between it is that far on the way.
	float PositionWeight = 1;
	float RotationWeight = 1; // The same for how the end is turned.
};

// The limb that begins at a joint. Where one has several children the way goes on with the one that has the most joints
// below it, one after the other, and among those with the farthest: a leg's twist joints are not its knee. None: there
// are no two joints one below the other.
std::optional<std::array<int, 3>> LimbFrom(const Skeleton& skeleton, int start);

// `pose`: each joint relative to its parent. A target or a pole that is no place counts for nothing.
void ReachWithLimb(const Skeleton& skeleton, std::span<Placement> pose, const LimbReach& reach);

} // namespace Engine
