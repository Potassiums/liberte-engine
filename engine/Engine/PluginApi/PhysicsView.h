#pragma once
// What can be asked about the bodies of a game that runs: what a ray or a shape would hit, what is somewhere, what
// touches what and which joints broke. The answers are as of the end of the last step.
//
// What moves them is in their components: Engine/Physics/PhysicsComponents.h.
#include "Engine/Physics/PhysicsComponents.h"
#include "Engine/World/Entity.h"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Engine
{

struct PhysicsFilter
{
	std::vector<std::string> Layers; // Only colliders in one of these. Empty: all.
	bool SeesTriggers = false;
	Entity Except = Entity::None; // Whoever asks is mostly not looking for itself. With all that belongs to its body.
};

struct PhysicsHit
{
	Entity Thing = Entity::None; // With the Body or the Character; of what has neither, the one with the Collider.
	Entity Part = Entity::None;  // With the Collider.
	vec3 Position{0.0f};
	vec3 Normal{0.0f}; // Of the surface, towards who asks.
	float Distance = 0;
};

enum class TouchPhase : uint8_t
{
	Begins,
	Stays,
	Ends,
};

// Two colliders that touch, seen from one of them; there is another Touch for the other one.
struct Touch
{
	Entity Thing = Entity::None; // As in PhysicsHit.
	Entity Part = Entity::None;
	Entity Other = Entity::None; // When it Ends, it may not exist any more.
	Entity OtherPart = Entity::None;
	TouchPhase Phase = TouchPhase::Begins;
	bool IsTrigger = false; // One of the two is a trigger, so nothing is stopped.
	vec3 Position{0.0f};    // Where, or where it last was. In a TileMap that tells which tile it is.
	vec3 Normal{0.0f};      // Of the other's surface, towards this one.
	float Speed = 0;        // How fast they came together, when it Begins: for sounds and damage. In m/s.
};

// A joint that had to hold more than it can.
struct JointBreak
{
	Entity Joint = Entity::None; // With the Joint, which IsBroken from now on.
	vec3 Position{0.0f};         // Where it held.
	float Force = 0;             // What it had to hold, in N and N m.
	float Torque = 0;
};

class PhysicsView
{
public:
	virtual ~PhysicsView() = default;

	// The first thing that lies along the way. What it starts in is not hit. Nothing is found farther away than 100 km.
	virtual std::optional<PhysicsHit> CastRay(
		const vec3& from, const vec3& direction, float length, const PhysicsFilter& filter = {}) const = 0;
	// The same for a shape that is moved along: a Box, Sphere, Capsule or Polygon with its Center, or a Convex that
	// names its Mesh. What it lies in at the start is hit at a Distance of 0. The other fields of the collider do not
	// count.
	virtual std::optional<PhysicsHit> CastShape(const Collider& shape, const vec3& from, const quat& rotation,
		const vec3& direction, float length, const PhysicsFilter& filter = {}) const = 0;
	// Everything that a shape would touch there, each thing once.
	virtual std::vector<Entity> Overlap(
		const Collider& shape, const vec3& at, const quat& rotation, const PhysicsFilter& filter = {}) const = 0;

	// All that began, stayed or ended in the last step, in an order that is the same in every run.
	virtual std::span<const Touch> Touches() const = 0;
	// All that broke in the last step, in the order of the scene.
	virtual std::span<const JointBreak> Breaks() const = 0;
	// Calls run(touch) for those of one thing.
	template <class Run>
	void EachTouch(Entity thing, Run&& run) const
	{
		for (const Touch& touch : Touches())
			if (touch.Thing == thing || touch.Part == thing)
				run(touch);
	}
};

} // namespace Engine
