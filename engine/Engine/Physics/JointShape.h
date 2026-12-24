#pragma once
// Whom a joint holds, where and within what: measured here for physics and for the lines that show it, so that they
// cannot differ.
#include "Engine/Physics/PhysicsComponents.h"
#include "Engine/World/World.h"

namespace Engine
{

struct JointEnds
{
	Entity Own = Entity::None;   // With the Body that the joint is on or below.
	Entity Other = Entity::None; // The same of the other side; of what has no Body, the one with the Collider.
	Entity Hook = Entity::None;  // The one that Joint.Other names: it or one below that Other.
	// Without an Other it is the world.
	bool operator==(const JointEnds&) const = default;
};
// The message says why it holds nothing, and what would be right.
Result<JointEnds> FindEnds(const World& world, Entity entity, const Joint& joint);

struct JointShape // In the world.
{
	// What it does in effect. In a flat scene a Ball with limits is a Hinge, and what has limits without any room
	// between them is Fixed.
	JointKind Kind = JointKind::Fixed;
	vec3 At{0.0f};
	vec3 OtherAt{0.0f};          // Of a Distance; of the others the same.
	vec3 Axis{0.0f, 1.0f, 0.0f}; // With a length of 1.
	// At a right angle to the Axis.
	vec3 Normal{1.0f, 0.0f, 0.0f};
	bool HasLimits = false;
	float Least = 0; // In radians or metres. Of a Distance also without limits.
	float Most = 0;
};
// `place`: of the joint's entity in the world. `hook`: of JointEnds::Hook, or none for the world.
// `length`: how far apart a Distance began, or below 0: as far as it is now.
Result<JointShape> MeasureJoint(
	const Joint& joint, const mat4& place, const mat4& hook, bool isFlat, float length = -1);

} // namespace Engine
