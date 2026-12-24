#pragma once
// The components that make things solid and let them move. They are the same in space and in a flat game: whether a
// scene is flat is said once, by its PhysicsRules.
//
// While a game is played they are also how its code reaches a body. A changed Transform puts it elsewhere and a changed
// Velocity sends it off; after each step both say where it has come to and how fast it is.
#include "Engine/Core/Id.h"
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

#include <string>
#include <vector>

namespace Engine
{

enum class ColliderShape : uint8_t
{
	Box,
	Sphere,
	Capsule,
	Polygon,
	Tiles,
	Convex,
	Mesh,
};
void Describe(EnumBuilder<ColliderShape>& type);
inline bool IsOfMeshes(ColliderShape shape)
{
	return shape == ColliderShape::Convex || shape == ColliderShape::Mesh;
}

// Makes an entity solid. It belongs to the Body on it or, if there is none, to that of the nearest entity above it, so
// a body can be made up of several. Without any it is a part of the world that others bump into.
struct Collider
{
	ColliderShape Shape = ColliderShape::Box;
	vec3 Center{0.0f};
	vec3 Size{1.0f};
	float Radius = 0.5f;
	float Height = 2;
	std::vector<vec2> Points;
	AssetId Mesh;
	float Friction = 0.5f;
	float Bounce = 0;
	bool IsTrigger = false;
	bool IsOneWay = false;
	std::string Layer;

	bool operator==(const Collider&) const = default;
};
void Describe(StructBuilder<Collider>& type);

enum class BodyKind : uint8_t
{
	Dynamic,
	Kinematic,
	Static,
};
void Describe(EnumBuilder<BodyKind>& type);

struct BodyPush // Something that moves a body in the next step.
{
	vec3 Amount{0.0f};
	vec3 Point{0.0f}; // In the world. Only if it HasPoint; otherwise it pushes at the centre of its mass.
	bool HasPoint = false;
	bool IsForce = false; // Newtons for as long as the step takes, not a push that has its whole effect at once.
	bool Turns = false;   // Around an axis through its centre instead of along one.
};

struct Body
{
	BodyKind Kind = BodyKind::Dynamic;
	float Mass = 1;
	float GravityScale = 1;
	float Damping = 0.05f;
	float AngularDamping = 0.05f;
	bool CanTurn = true;
	bool IsFast = false;
	vec3 Velocity{0.0f};
	vec3 AngularVelocity{0.0f};

	// --- while a game is played; not saved ---
	std::vector<BodyPush> Pushes; // For the next step. It takes them away.
	bool IsAsleep = false;        // It has come to rest, and costs nothing until something touches it.

	// Changes its velocity at once, by impulse / Mass: a kick. In kg m/s.
	void Push(const vec3& impulse) { Pushes.push_back({.Amount = impulse}); }
	void PushAt(const vec3& impulse, const vec3& point)
	{
		Pushes.push_back({.Amount = impulse, .Point = point, .HasPoint = true});
	}
	// In newtons, for one step: an engine calls it in every step.
	void Force(const vec3& force) { Pushes.push_back({.Amount = force, .IsForce = true}); }
	void ForceAt(const vec3& force, const vec3& point)
	{
		Pushes.push_back({.Amount = force, .Point = point, .HasPoint = true, .IsForce = true});
	}
	// Around an axis: the length says how much, in kg m²/s.
	void Turn(const vec3& impulse) { Pushes.push_back({.Amount = impulse, .Turns = true}); }
};
void Describe(StructBuilder<Body>& type);

// A figure that somebody steers: it walks on what is not too steep, climbs steps, slides along walls, rides on what
// moves under it and never falls over. Its shape is that of the Collider beside it. It is no Body: who steers it sets
// its Velocity, and what it does with that is all in here.
struct Character
{
	vec3 Velocity{0.0f};
	float GravityScale = 1;
	float MaxSlope = 50;
	float StepHeight = 0.3f;
	float Mass = 70;
	float Strength = 100;

	// --- while a game is played; not saved ---
	bool FallsThrough = false; // Set by who steers it: lets go of what IsOneWay.
	bool IsOnGround = false;   // On something it can stand on.
	bool IsAtWall = false;     // Something stops it at a side.
	bool IsAtCeiling = false;  // Something above stops it.
	vec3 GroundNormal{0.0f};   // Of what is under it, even if that is too steep to stand on. 0: it is in the air.
	vec3 GroundVelocity{0.0f}; // What it stands on carries it along with this.
	EntityId Ground;           // What it stands on.
};
void Describe(StructBuilder<Character>& type);

enum class JointKind : uint8_t
{
	Fixed,
	Hinge,
	Slider,
	Ball,
	Distance,
};
void Describe(EnumBuilder<JointKind>& type);

enum class JointMotor : uint8_t
{
	Off,
	Speed,
	Target,
};
void Describe(EnumBuilder<JointMotor>& type);

// Holds the Body on it, or that of the nearest entity above it, to another one or to the world. How the two stand when
// the game begins is what its limits and its motor count from.
struct Joint
{
	JointKind Kind = JointKind::Hinge;
	EntityId Other;
	vec3 Position{0.0f};
	vec3 Axis{0.0f, 1.0f, 0.0f};
	vec3 OtherPosition{0.0f};
	bool HasLimits = false;
	float Least = 0;
	float Most = 0;
	float Frequency = 0;
	float Damping = 0.5f;
	JointMotor Motor = JointMotor::Off;
	float Speed = 0;
	float Target = 0;
	float Strength = 100;
	float BreakForce = 0;
	float BreakTorque = 0;
	bool Collides = false;

	// --- while a game is played; not saved ---
	bool IsBroken = false; // Set to true it lets go, and set back to false it holds again as the two stand then.
	float Travel = 0;      // How far it has turned or gone, in degrees or metres; of a Distance how long it is.
	float Force = 0;       // With how much it holds, in N and N m.
	float Torque = 0;
};
void Describe(StructBuilder<Joint>& type);
Result<void> CheckJoint(const Joint& joint);

// One in a scene is enough.
struct PhysicsRules
{
	vec3 Gravity{0.0f, -9.81f, 0.0f};
	bool IsFlat = false;
};
void Describe(StructBuilder<PhysicsRules>& type);

// Colliders name one, and what meets what follows from that. The project has the list.
struct CollisionLayer
{
	static constexpr size_t Most = 63;

	std::string Name;
	std::vector<std::string> Ignores;
};
void Describe(StructBuilder<CollisionLayer>& type);
Result<void> CheckLayers(const std::vector<CollisionLayer>& layers);

} // namespace Engine
