#pragma once
// Turns a joint so that one of its axes points at something: a head that follows somebody with its eyes. What hangs on
// the joint turns with it.
#include "Engine/Animation/Skeleton.h"

namespace Engine
{

struct JointAim
{
	int Joint = -1;
	vec3 Axis{0, 0, 1}; // Of the joint: points at the target,
	vec3 Up{0, 1, 0};   // and this one upwards, as far as the other leaves it free to.
	vec3 Target{0.0f};  // These two in the model.
	vec3 Upwards{0, 1, 0};
	float Strength = 1; // 0: the joint stays as it is. 1: it points there.
};

// The rotation of something that is turned by `now`, when its `axis` points along `way` and its `up` is as near to
// `upwards` as it can be. All have the length 1. Where nothing says how it turns around `way`, because the two axes lie
// along the same line or it looks straight up, it takes the shortest way there.
quat TurnTowards(quat now, vec3 axis, vec3 up, vec3 way, vec3 upwards);

// The shortest way from one direction to another. Both have the length 1.
quat TurnBetween(vec3 from, vec3 to);

struct JointParent // What a joint hangs on, in the model.
{
	mat4 Place{1.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
};
JointParent ParentInModel(const Skeleton& skeleton, std::span<const Placement> pose, int joint);

// `pose`: each joint relative to its parent. A target right at the joint, or one that is no place, changes nothing.
void AimJoint(const Skeleton& skeleton, std::span<Placement> pose, const JointAim& aim);

} // namespace Engine
