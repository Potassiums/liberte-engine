#pragma once
// How large a collider is and where, once its entity's scale has done its part. What is made solid and what is drawn
// for the user are both made from this, so one bumps into what one sees.
#include "Engine/Physics/PhysicsComponents.h"

#include <vector>

namespace Engine
{

constexpr float s_SmallestSolid = 1e-3f; // Metres. Jolt cannot do much with less.
constexpr float s_Farthest = 1e6f;       // Metres. Nothing is as large or as far away, or that fast in one second.

// A game's code may calculate anything. What is no number, or a senseless one, must not get to Jolt: it would spread to
// all that it touches.
inline bool IsSound(const vec3& value)
{
	return glm::all(glm::lessThanEqual(glm::abs(value), vec3(s_Farthest)));
}

struct SolidShape
{
	ColliderShape Shape = ColliderShape::Box; // Not Tiles. A Capsule that is too short for one is a Sphere here.
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
	vec3 Half{0.0f};          // Of a Box; of a Polygon the box around it, and Z is how thick it is.
	float Radius = 0;         // Of a Sphere and a Capsule.
	float Straight = 0;       // Of a Capsule: from its middle up to where the round end begins.
	std::vector<vec2> Points; // Of a Polygon, from the Position.
};

// `place`: from the collider's entity to wherever the shape is wanted. In a flat scene everything lies in one plane,
// whatever its Z, and reaches as far out of it as it is wide. The message says what is wrong: "its Collider ...".
Result<SolidShape> Measure(const Collider& collider, const mat4& place, bool isFlat);

} // namespace Engine
