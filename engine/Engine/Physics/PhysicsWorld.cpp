#include "Engine/Physics/PhysicsWorld.h"

#include "Engine/Assets/Texture.h"
#include "Engine/Core/Log.h"
#include "Engine/Physics/CollisionLayers.h"
#include "Engine/Physics/PhysicsJoints.h"
#include "Engine/Physics/PhysicsShapes.h"
#include "Engine/Render/SpriteShape.h"
#include "Engine/World/Transform.h"

#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace Engine
{

namespace
{

// Of one game, all taken from the start: Jolt cannot make room for more later.
constexpr JPH::uint s_MostBodies = 65536;
constexpr JPH::uint s_MostPairs = 65536;
constexpr JPH::uint s_MostContacts = 20480;
constexpr JPH::uint s_StepMemory = 32 * 1024 * 1024; // What a step needs beyond that is asked from the system.

// No ray and no shape is sent farther than this. Beyond it the places where they hit would be too coarse. In m.
constexpr float s_FarthestLook = 1e5f;
// What is carried faster than this was not carried but put elsewhere, and does not sweep away what is in between. m/s.
constexpr float s_FastestCarried = 100;
// How far something may have sunk into what IsOneWay and still be carried by it.
constexpr float s_SunkInWhenComing = 0.03f;
constexpr float s_SunkInWhenThere = 0.1f;
// How far below its feet a figure looks for a lift that it stood on.
constexpr float s_LiftGap = 0.1f;
// How steep the side of something that IsOneWay may be, to still be its upper one: the cosine of the angle.
constexpr float s_StillUp = 0.7f;
// Nobody stands on what is steeper than this: the cosine of 80 degrees.
constexpr float s_StillSide = 0.17f;

struct Pose // Of an entity in the world.
{
	mat4 Matrix{1.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
	vec3 Mirror{1.0f}; // -1 for each axis along which it is mirrored, before it is turned.

	vec3 Position() const { return vec3(Matrix[3]); }
	bool operator==(const Pose&) const = default;
};
vec3 MirrorOf(const vec3& scale)
{
	return {scale.x < 0 ? -1 : 1, scale.y < 0 ? -1 : 1, scale.z < 0 ? -1 : 1};
}
// How something turns in a mirror. Seen in the same one again it is as it was.
quat Mirrored(const quat& rotation, const vec3& mirror)
{
	const vec3 axis = mirror * (mirror.x * mirror.y * mirror.z);
	return {rotation.w, rotation.x * axis.x, rotation.y * axis.y, rotation.z * axis.z};
}
using Engine::IsSound;
bool IsSound(const mat4& place)
{
	return IsSound(vec3(place[0])) && IsSound(vec3(place[1])) && IsSound(vec3(place[2])) && IsSound(vec3(place[3]));
}
bool IsSound(const Pose& pose)
{
	return IsSound(pose.Matrix) && std::abs(glm::dot(pose.Rotation, pose.Rotation) - 1) < 0.01f;
}
bool IsWithin(float value, float least, float most) // Not if it is no number.
{
	return value >= least && value <= most;
}

enum class Motion : uint8_t
{
	Still,
	Carried,   // It has no Body, or a static one, and something has moved it nevertheless.
	Kinematic, // By its Velocity or by whoever moves it.
	Dynamic,
	Figure,
};

struct Thing;

struct Part // A collider.
{
	uint32_t Number = 0; // Of all that there ever were.
	Entity At = Entity::None;
	Thing* Whole = nullptr;
	Collider Settings; // As its shape was made.
	mat4 Place{1.0f};  // From its entity to the thing, which has no scale.
	uint64_t Members = 1;
	uint64_t Meets = ~0ull;
	std::unique_ptr<TilesShape> Tiles;
	std::vector<MeshSource> Meshes; // Of a Convex and a Mesh.
};

struct Thing // What moves as one.
{
	Entity At = Entity::None;
	Motion How = Motion::Still;
	bool IsFigure = false;
	bool HasBody = false;
	Entity Bearer = Entity::None; // The figure above it. It is carried after that has walked, and they do not collide.
	bool MustMake = true;
	bool IsMixed = false; // Jolt has to ask about each contact, because its parts differ in what they let through.
	bool HasMoved = false;
	bool WasCarried = false; // In the last step, so Jolt's body has a speed that it has to lose.
	uint32_t Depth = 0;      // Entities above it.
	std::vector<std::unique_ptr<Part>> Parts;

	JPH::Body* Solid = nullptr; // Of a figure the body inside of it, by which others notice it.
	JPH::Ref<JPH::CharacterVirtual> Figure;
	Body Settings; // As they were taken in or written last.
	Pose Place;    // The same.
	Transform Written;
	float Height = 0; // Its Z, which does not count in a flat scene.
	vec3 WalkVelocity{0.0f};
	bool FallsThrough = false;
	bool Stands = false; // Of this step, before the ground has moved.
};

struct Contact // Of two parts, the one with the lower number first.
{
	uint64_t Key = 0;
	const Part* Parts[2] = {}; // Not to be looked into without knowing that they are still there.
	Entity At[2] = {};
	Entity PartAt[2] = {};
	vec3 Position{0.0f};
	vec3 Normal{0.0f}; // Towards the first one.
	float Depth = 0;
	float Speed = 0;
	bool IsTrigger = false;
	TouchPhase Phase = TouchPhase::Begins;
};

bool IsSimilar(const mat4& a, const mat4& b)
{
	for (int column = 0; column < 4; column++)
	{
		const vec4 difference = glm::abs(a[column] - b[column]);
		const vec4 allowed = 1e-4f + glm::abs(a[column]) * 1e-4f;
		if (!glm::all(glm::lessThanEqual(difference, allowed))) // What is no number is not similar to anything.
			return false;
	}
	return true;
}

JPH::RMat44 CenterOfMassPlace(const JPH::Shape& shape, const vec3& at, const quat& rotation)
{
	return JPH::RMat44::sRotationTranslation(ToJolt(rotation), ToJolt(at)).PreTranslated(shape.GetCenterOfMass());
}

} // namespace

class PhysicsWorld::Bodies final : public JPH::ContactListener,
								   public JPH::CharacterContactListener,
								   private PhysicsJoints::Host
{
public:
	Bodies(World& world, AssetView& assets, const std::vector<CollisionLayer>& layers)
		: m_World(world),
		  m_Assets(assets),
		  m_Layers(layers),
		  m_Joints(world, *this)
	{
		PrepareJolt();
		Refresh(0);
		if (!m_System)
			return;
		m_Joints.Update(*m_System, m_Rules.IsFlat, 0);
		m_System->OptimizeBroadPhase();
	}
	~Bodies() override
	{
		for (const std::unique_ptr<Thing>& thing : m_Things)
			Unmake(*thing);
	}
	Bodies(const Bodies&) = delete;
	Bodies& operator=(const Bodies&) = delete;

	void Step(float seconds);
	PhysicsCounts Counts() const;
	std::optional<PhysicsHit> CastRay(
		const vec3& from, const vec3& direction, float length, const PhysicsFilter& filter) const;
	std::optional<PhysicsHit> CastShape(const Collider& shape, const vec3& from, const quat& rotation,
		const vec3& direction, float length, const PhysicsFilter& filter) const;
	std::vector<Entity> Overlap(
		const Collider& shape, const vec3& at, const quat& rotation, const PhysicsFilter& filter) const;
	std::span<const Touch> Touches() const { return m_Touches; }
	std::span<const JointBreak> Breaks() const { return m_Joints.Breaks(); }

private:
	class Filter;

	// --- what the world says ---
	void Refresh(float seconds);
	void ReadRules();
	void MakeAllAnew();
	// Which entities have to be looked at to find out what belongs together now.
	struct Scope
	{
		bool IsAll = false;
		std::vector<Entity> Entities; // Some more than once, and some that are not there any more.
		std::unordered_set<const Thing*> Old;
	};
	Scope WhatChanged();
	Entity OwnerOf(Entity collider) const; // The one with the Body.
	void Regroup();
	void Update(Thing& thing, float seconds);
	bool TakeInParts(Thing& thing, const Pose& pose); // Whether any is another than before.
	void MoveDynamic(Thing& thing, Body& body, const Pose& pose);
	void MoveKinematic(Thing& thing, const Body& body, const Pose& pose, float seconds);
	void Carry(Thing& thing, const Pose& pose, float seconds);

	// --- what Jolt has of it ---
	void MakeSystem();
	void Make(Thing& thing, const Pose& pose);
	void MakeFigure(Thing& thing, const Pose& pose, JPH::BodyCreationSettings inside);
	void Unmake(Thing& thing);
	std::vector<PlacedShape> ShapesOf(Thing& thing);
	Result<PlacedShape> ShapeOf(Part& part, float shrink);
	Result<PlacedShape> ShapeToLookWith(const Collider& shape, const quat& rotation) const;
	void WakeAround(const JPH::Body& solid);

	// A figure walks before everything else moves. What it stands on then goes the same way, and only after that it is
	// known whether it still stands there.
	struct Surroundings;
	void Walk(Thing& thing, float seconds);
	void Settle(Thing& thing);
	void PutFigure(Thing& thing);
	vec3 UpOf(const Character& character) const; // 0: nothing pulls it down.
	const Thing* GroundOf(const Thing& figure) const;
	vec3 CarriedWith(const Thing& figure) const;
	void WriteBack(Thing& thing);
	bool Put(const Thing& thing, const vec3& position, const quat& rotation); // False: nothing can be below its parent.
	void GatherTouches();

	// --- what Jolt asks and tells during a step ---
	JPH::ValidateResult OnContactValidate(const JPH::Body& first, const JPH::Body& second, JPH::RVec3Arg base,
		const JPH::CollideShapeResult& hit) override;
	void OnContactAdded(const JPH::Body& first, const JPH::Body& second, const JPH::ContactManifold& manifold,
		JPH::ContactSettings& settings) override
	{
		Note(first, second, manifold, settings);
	}
	void OnContactPersisted(const JPH::Body& first, const JPH::Body& second, const JPH::ContactManifold& manifold,
		JPH::ContactSettings& settings) override
	{
		Note(first, second, manifold, settings);
	}
	bool OnContactValidate(const JPH::CharacterVirtual* figure, const JPH::CharacterContact& contact) override;
	void OnContactAdded(const JPH::CharacterVirtual* figure, const JPH::CharacterContact& contact,
		JPH::CharacterContactSettings& settings) override
	{
		Note(*figure, contact, settings);
	}
	void OnContactPersisted(const JPH::CharacterVirtual* figure, const JPH::CharacterContact& contact,
		JPH::CharacterContactSettings& settings) override
	{
		Note(*figure, contact, settings);
	}
	void Note(const JPH::Body& first, const JPH::Body& second, const JPH::ContactManifold& manifold,
		JPH::ContactSettings& settings);
	void Note(const JPH::CharacterVirtual& figure, const JPH::CharacterContact& contact,
		JPH::CharacterContactSettings& settings);
	void Note(const Part& first, const Part& second, Contact contact); // The normal is towards the first.
	// Whether something that IsOneWay stops the other. `push`: the way it would push it.
	bool Carries(const JPH::Body& platform, const Part& part, const Part& other, const vec3& push, float depth,
		const vec3& velocity) const;
	bool WereTouching(const Part& first, const Part& second) const;
	static bool BelongTogether(const Thing& a, const Thing& b) // A figure and what it carries.
	{
		return a.Bearer == b.At || b.Bearer == a.At || (a.Bearer != Entity::None && a.Bearer == b.Bearer);
	}

	// --- helpers ---
	Pose PoseOf(Entity entity) const;
	Pose SoundPoseOf(const Thing& thing); // Its last one, if what is there now is none.
	// Says so and takes the other value if this one is none that it can have.
	template <class T>
	void Mend(Entity at, const char* name, T& value, const T& good, bool isSound)
	{
		if (isSound)
			return;
		Say(at, std::format("its {} was set to something that it cannot be, and has been put back", name));
		value = good;
	}
	void Mend(Entity at, Body& body, const Body& good);
	void Mend(Entity at, Character& character);
	// Many have the same parent, so the last one is remembered, until any Transform may have changed.
	mutable Entity m_LastParent = Entity::None;
	mutable Pose m_LastPose;
	template <class T>
	T* TryGet(const std::optional<World::Lookup<T>>& all, Entity entity) const
	{
		// The world is ours to change. A Lookup only gives out what is not to be changed.
		return const_cast<T*>(all->TryGet(entity));
	}
	void LookUp()
	{
		m_Transforms.emplace(m_World);
		m_Colliders.emplace(m_World);
		m_BodyOf.emplace(m_World);
		m_Characters.emplace(m_World);
		m_TileMaps.emplace(m_World);
		m_Meshes.emplace(m_World);
	}
	vec3 InPlane(vec3 vector) const
	{
		if (m_Rules.IsFlat)
			vector.z = 0;
		return vector;
	}
	JPH::Vec3 Turning(const Body& body) const
	{
		const vec3 turning = glm::radians(body.AngularVelocity);
		return m_Rules.IsFlat ? JPH::Vec3(0, 0, turning.z) : ToJolt(turning);
	}
	JPH::BodyInterface& Interface() const { return m_System->GetBodyInterfaceNoLock(); }
	static Thing& ThingOf(const JPH::Body& body) { return *reinterpret_cast<Thing*>(body.GetUserData()); }
	static const Part& PartOf(const JPH::Body& body, const JPH::SubShapeID& at)
	{
		return *reinterpret_cast<const Part*>(UserDataAt(*body.GetShape(), at));
	}
	const JPH::Body* TryGetSolid(const JPH::BodyID& id) const
	{
		return m_System->GetBodyLockInterfaceNoLock().TryGetBody(id);
	}
	struct Sheet
	{
		FrameShape First;
		SolidTiles Solids;
	};
	const Sheet& SheetOf(AssetId texture);
	void Say(Entity entity, std::string_view what) override; // Once.

	// --- what joints ask ---
	Side SideOf(Entity thing) override
	{
		const auto found = m_ByEntity.find(thing);
		if (found == m_ByEntity.end())
			return {};
		const Pose pose = PoseOf(thing);
		return {found->second->Solid, pose.Position(), pose.Rotation};
	}
	mat4 PlaceOf(Entity entity) override { return PoseOf(entity).Matrix; }

	World& m_World;
	AssetView& m_Assets;
	CollisionLayers m_Layers;
	std::unique_ptr<JPH::TempAllocator> m_Memory;
	std::unique_ptr<JPH::JobSystem> m_Jobs;
	std::unique_ptr<JPH::PhysicsSystem> m_System; // Null until there is something in it.

	PhysicsRules m_Rules;
	uint64_t m_WorldRevision = ~0ull;
	uint64_t m_AssetRevision = ~0ull;
	std::vector<std::unique_ptr<Thing>> m_Things;  // Those above others first.
	std::unordered_map<Entity, Thing*> m_ByEntity; // By the entity of the thing and of each part.
	uint32_t m_PartCount = 0;
	std::unordered_map<AssetId, Sheet> m_Sheets;
	std::unordered_set<std::string> m_Said;
	std::optional<World::Lookup<Transform>> m_Transforms;
	std::optional<World::Lookup<Collider>> m_Colliders;
	std::optional<World::Lookup<Body>> m_BodyOf;
	std::optional<World::Lookup<Character>> m_Characters;
	std::optional<World::Lookup<TileMap>> m_TileMaps;
	std::optional<MeshFinder> m_Meshes;
	std::vector<MeshSource> m_FoundMeshes;
	PhysicsJoints m_Joints;

	float m_Seconds = 0;
	std::vector<Contact> m_Noted;        // In this step, as they came.
	std::vector<Contact> m_Contacts;     // Of the last step, in the order of their keys.
	std::unordered_set<uint32_t> m_Gone; // The numbers of parts that are not there any more.
	std::vector<Touch> m_Touches;
};

// --- what the world says ---

Pose PhysicsWorld::Bodies::PoseOf(Entity entity) const
{
	const Transform* transform = m_Transforms->TryGet(entity);
	const Entity parent = m_World.ParentOf(entity);
	if (parent == Entity::None)
		return transform
				   ? Pose{LocalMatrix(*transform), glm::normalize(transform->Rotation), MirrorOf(transform->Scale)}
				   : Pose();
	if (parent != m_LastParent)
	{
		const Pose above = PoseOf(parent);
		m_LastParent = parent;
		m_LastPose = above;
	}
	if (!transform)
		return m_LastPose;
	return {m_LastPose.Matrix * LocalMatrix(*transform),
		glm::normalize(m_LastPose.Rotation * Mirrored(transform->Rotation, m_LastPose.Mirror)),
		m_LastPose.Mirror * MirrorOf(transform->Scale)};
}

Pose PhysicsWorld::Bodies::SoundPoseOf(const Thing& thing)
{
	const Pose pose = PoseOf(thing.At);
	if (pose == thing.Place || IsSound(pose)) // Mostly it is the one of before, which is.
		return pose;
	Say(thing.At, "its Transform, or one above it, says no place where anything can be, so it stays where it was");
	if (thing.How == Motion::Dynamic || thing.How == Motion::Kinematic || thing.How == Motion::Figure)
		Put(thing, thing.Place.Position(), thing.Place.Rotation);
	return thing.Place;
}

void PhysicsWorld::Bodies::Mend(Entity at, Body& body, const Body& good)
{
	Mend(at, "Mass", body.Mass, good.Mass, IsWithin(body.Mass, 1e-3f, s_Farthest));
	Mend(
		at, "GravityScale", body.GravityScale, good.GravityScale, IsWithin(body.GravityScale, -s_Farthest, s_Farthest));
	Mend(at, "Damping", body.Damping, good.Damping, IsWithin(body.Damping, 0, s_Farthest));
	Mend(at, "AngularDamping", body.AngularDamping, good.AngularDamping, IsWithin(body.AngularDamping, 0, s_Farthest));
	Mend(at, "Velocity", body.Velocity, good.Velocity, IsSound(body.Velocity));
	Mend(at, "AngularVelocity", body.AngularVelocity, good.AngularVelocity, IsSound(body.AngularVelocity));
}

void PhysicsWorld::Bodies::Mend(Entity at, Character& character)
{
	const Character usual;
	Mend(at, "Velocity", character.Velocity, usual.Velocity, IsSound(character.Velocity));
	Mend(at, "GravityScale", character.GravityScale, usual.GravityScale,
		IsWithin(character.GravityScale, -s_Farthest, s_Farthest));
	Mend(at, "MaxSlope", character.MaxSlope, usual.MaxSlope, IsWithin(character.MaxSlope, 0, 89));
	Mend(at, "StepHeight", character.StepHeight, usual.StepHeight, IsWithin(character.StepHeight, 0, s_Farthest));
	Mend(at, "Mass", character.Mass, usual.Mass, IsWithin(character.Mass, 0, s_Farthest));
	Mend(at, "Strength", character.Strength, usual.Strength, IsWithin(character.Strength, 0, 1e12f));
}

void PhysicsWorld::Bodies::Say(Entity entity, std::string_view what)
{
	std::string text = entity == Entity::None ? std::string(what) : std::format("{}: {}", m_World.NameOf(entity), what);
	if (m_Said.insert(text).second)
		Log::Warning("Physics", "{}", text);
}

const PhysicsWorld::Bodies::Sheet& PhysicsWorld::Bodies::SheetOf(AssetId texture)
{
	const auto [found, isNew] = m_Sheets.try_emplace(texture);
	if (isNew && texture)
		if (const Result<std::shared_ptr<const Texture>> loaded = m_Assets.Load<Texture>(texture))
		{
			found->second.First = ShownShape(Engine::ShapesOf(**loaded), 0);
			found->second.Solids =
				SolidTiles((*loaded)->Settings.Sheet, {(*loaded)->Picture.Width, (*loaded)->Picture.Height});
		}
	return found->second;
}

void PhysicsWorld::Bodies::ReadRules()
{
	const FoundRules found = FindRules(m_World);
	if (found.AreSeveral)
		Say(found.At, "there are several PhysicsRules in the scene, and only these count");
	PhysicsRules now = found.Rules;
	Mend(found.At, "Gravity", now.Gravity, m_Rules.Gravity, IsSound(now.Gravity));
	if (now.IsFlat != m_Rules.IsFlat)
		MakeAllAnew();
	const bool falls = now.Gravity != m_Rules.Gravity || now.IsFlat != m_Rules.IsFlat;
	m_Rules = now;
	if (falls && m_System)
	{
		m_System->SetGravity(ToJolt(InPlane(now.Gravity)));
		for (const std::unique_ptr<Thing>& thing : m_Things)
			if (thing->Solid && thing->How == Motion::Dynamic)
				Interface().ActivateBody(thing->Solid->GetID());
	}
}

void PhysicsWorld::Bodies::MakeAllAnew()
{
	for (const std::unique_ptr<Thing>& thing : m_Things)
	{
		thing->MustMake = true;
		for (const std::unique_ptr<Part>& part : thing->Parts)
			part->Tiles.reset();
	}
}

PhysicsWorld::Bodies::Scope PhysicsWorld::Bodies::WhatChanged()
{
	Scope scope;
	const std::optional<std::span<const Entity>> changed = m_World.ChangedSince(m_WorldRevision);
	if (!changed || changed->size() > m_Things.size() / 4 + 16)
	{
		scope.IsAll = true;
		// A world goes through its components from the newest to the oldest.
		const auto add = [&]<class T>(const T*)
		{
			const size_t first = scope.Entities.size();
			std::as_const(m_World).Each<T>([&](Entity entity, const T&) { scope.Entities.push_back(entity); });
			std::reverse(scope.Entities.begin() + static_cast<std::ptrdiff_t>(first), scope.Entities.end());
		};
		add(static_cast<const Body*>(nullptr));
		add(static_cast<const Collider*>(nullptr));
		add(static_cast<const Character*>(nullptr));
		return scope;
	}
	// A thing is made up again as a whole. So it is with those that something was or is now a part of, and with all
	// below an entity that changed, because they may belong to it now or did so.
	const auto addThingOf = [&](Entity entity)
	{
		const auto thing = m_ByEntity.find(entity);
		if (thing == m_ByEntity.end() || !scope.Old.insert(thing->second).second)
			return;
		scope.Entities.push_back(thing->second->At);
		for (const std::unique_ptr<Part>& part : thing->second->Parts)
			scope.Entities.push_back(part->At);
	};
	for (const Entity entity : *changed)
	{
		addThingOf(entity);
		if (!m_World.IsAlive(entity))
			continue;
		for (const Entity below : m_World.InOrder(entity))
		{
			addThingOf(below);
			scope.Entities.push_back(below);
		}
	}
	for (size_t i = 0; i < scope.Entities.size(); i++)
		if (const Entity entity = scope.Entities[i]; m_World.IsAlive(entity) && m_Colliders->TryGet(entity))
			addThingOf(OwnerOf(entity));
	return scope;
}

Entity PhysicsWorld::Bodies::OwnerOf(Entity collider) const
{
	for (Entity at = collider; at != Entity::None && !m_Characters->TryGet(at); at = m_World.ParentOf(at))
		if (m_BodyOf->TryGet(at))
			return at;
	return collider;
}

void PhysicsWorld::Bodies::Regroup()
{
	const Scope scope = WhatChanged();
	struct Want
	{
		Entity At = Entity::None;
		bool HasBody = false;
		std::vector<Entity> Parts;
	};
	std::vector<Want> wants;
	std::unordered_map<Entity, size_t> places;
	const auto want = [&](Entity entity) -> Want&
	{
		const auto [found, isNew] = places.try_emplace(entity, wants.size());
		if (isNew)
			wants.push_back({.At = entity});
		return wants[found->second];
	};
	std::unordered_set<Entity> seen;
	for (const Entity entity : scope.Entities)
	{
		if (!m_World.IsAlive(entity) || !seen.insert(entity).second)
			continue;
		const bool isFigure = m_Characters->TryGet(entity) != nullptr;
		if (m_BodyOf->TryGet(entity))
		{
			if (isFigure)
				Say(entity, "it is a Character, so its Body does nothing");
			else
				want(entity).HasBody = true;
		}
		if (m_Colliders->TryGet(entity))
			want(OwnerOf(entity)).Parts.push_back(entity);
		else if (isFigure)
			Say(entity, "a Character needs a Collider beside it, which is its shape. Without one it does not move");
	}

	// Things and parts that there were stay the same ones, so that touches go on and bodies keep how they move.
	std::vector<std::unique_ptr<Thing>> before;
	std::unordered_map<Entity, size_t> placesBefore;
	std::erase_if(m_Things,
		[&](std::unique_ptr<Thing>& thing)
		{
			if (!scope.IsAll && !scope.Old.contains(thing.get()))
				return false;
			placesBefore.emplace(thing->At, before.size());
			before.push_back(std::move(thing));
			return true;
		});
	for (const std::unique_ptr<Thing>& thing : before)
	{
		m_ByEntity.erase(thing->At);
		for (const std::unique_ptr<Part>& part : thing->Parts)
			m_ByEntity.erase(part->At);
	}
	std::unordered_map<Entity, std::unique_ptr<Part>> spare;
	const auto takeApart = [&](Thing& thing)
	{
		Unmake(thing); // Jolt's body points to the parts.
		for (std::unique_ptr<Part>& part : thing.Parts)
			spare.emplace(part->At, std::move(part));
		thing.Parts.clear();
	};
	std::vector<std::unique_ptr<Thing>> things;
	for (const Want& wanted : wants)
	{
		std::unique_ptr<Thing> thing;
		if (const auto old = placesBefore.find(wanted.At); old != placesBefore.end())
			thing = std::move(before[old->second]);
		else
		{
			thing = std::make_unique<Thing>();
			thing->At = wanted.At;
		}
		const bool isFigure = m_Characters->TryGet(wanted.At) != nullptr;
		Entity bearer = Entity::None;
		thing->Depth = 0;
		for (Entity at = m_World.ParentOf(wanted.At); at != Entity::None; at = m_World.ParentOf(at))
		{
			thing->Depth++;
			if (bearer == Entity::None && m_Characters->TryGet(at))
				bearer = at;
		}
		if (thing->IsFigure != isFigure || thing->HasBody != wanted.HasBody || thing->Bearer != bearer)
		{
			Unmake(*thing); // At once: what follows a figure is made anew only after all figures have walked.
			thing->MustMake = true;
		}
		thing->IsFigure = isFigure;
		thing->HasBody = wanted.HasBody;
		thing->Bearer = bearer;
		if (!std::ranges::equal(thing->Parts, wanted.Parts, {}, [](const auto& part) { return part->At; }))
		{
			thing->MustMake = true;
			takeApart(*thing);
			thing->Parts.resize(wanted.Parts.size());
		}
		things.push_back(std::move(thing));
	}
	for (const std::unique_ptr<Thing>& thing : before)
		if (thing)
			takeApart(*thing);
	for (size_t i = 0; i < wants.size(); i++)
	{
		Thing& thing = *things[i];
		m_ByEntity[thing.At] = &thing;
		for (size_t j = 0; j < thing.Parts.size(); j++)
		{
			std::unique_ptr<Part>& part = thing.Parts[j];
			if (!part)
			{
				if (const auto old = spare.find(wants[i].Parts[j]); old != spare.end())
				{
					part = std::move(old->second);
					spare.erase(old);
				}
				else
				{
					part = std::make_unique<Part>();
					part->Number = ++m_PartCount;
					part->At = wants[i].Parts[j];
				}
				part->Whole = &thing;
			}
			m_ByEntity[part->At] = &thing;
		}
	}
	for (const auto& [entity, part] : spare)
		m_Gone.insert(part->Number);

	std::ranges::stable_sort(things, {}, &Thing::Depth);
	if (scope.IsAll)
		m_Things = std::move(things);
	else
		for (std::unique_ptr<Thing>& thing : things)
			m_Things.insert(std::ranges::upper_bound(m_Things, thing->Depth, {}, &Thing::Depth), std::move(thing));
}

void PhysicsWorld::Bodies::Refresh(float seconds)
{
	LookUp();
	m_LastParent = Entity::None;
	ReadRules();
	if (m_AssetRevision != m_Assets.Revision())
	{
		m_AssetRevision = m_Assets.Revision();
		m_Sheets.clear();
		MakeAllAnew();
	}
	if (m_WorldRevision != m_World.Revision())
	{
		Regroup();
		m_Joints.Gather();
		m_WorldRevision = m_World.Revision();
	}
	for (const std::unique_ptr<Thing>& thing : m_Things)
		if (thing->Bearer == Entity::None || seconds == 0)
			Update(*thing, seconds);
}

bool PhysicsWorld::Bodies::TakeInParts(Thing& thing, const Pose& pose)
{
	bool hasChanged = false;
	std::optional<mat4> toThing;
	for (const std::unique_ptr<Part>& part : thing.Parts)
	{
		const Collider& now = *m_Colliders->TryGet(part->At);
		const bool isNew = thing.MustMake || !(part->Settings == now);
		if (isNew)
		{
			if (!(part->Settings == now))
				part->Tiles.reset();
			part->Settings = now;
			const std::optional<uint64_t> layer = m_Layers.Find(now.Layer);
			if (!layer)
				Say(part->At,
					std::format("the project has no CollisionLayer named \"{}\", so it meets everything", now.Layer));
			part->Members = layer.value_or(1);
			part->Meets = m_Layers.MetBy(part->Members);
			hasChanged = true;
		}
		const TileMap* map = now.Shape == ColliderShape::Tiles ? m_TileMaps->TryGet(part->At) : nullptr;
		if (map && part->Tiles && part->Tiles->IsOld(*map, CellSizeOf(*map, SheetOf(map->Texture).First)))
			hasChanged = true;
		if (IsOfMeshes(now.Shape))
		{
			m_Meshes->Find(part->At, now, m_FoundMeshes);
			if (m_FoundMeshes != part->Meshes)
			{
				part->Meshes = m_FoundMeshes;
				hasChanged = true;
			}
		}
		// Where a part is on its thing can only change if one of them has moved in the world or below the other.
		if (!isNew && part->At == thing.At && pose == thing.Place)
			continue;
		if (!toThing)
			toThing = glm::inverse(glm::translate(mat4(1), pose.Position()) * glm::mat4_cast(pose.Rotation));
		const mat4 place = *toThing * (part->At == thing.At ? pose : PoseOf(part->At)).Matrix;
		if (isNew || !IsSimilar(place, part->Place))
		{
			part->Place = place;
			hasChanged = true;
		}
	}
	return hasChanged;
}

void PhysicsWorld::Bodies::Update(Thing& thing, float seconds)
{
	Body* body = thing.HasBody ? TryGet(m_BodyOf, thing.At) : nullptr;
	if (body)
	{
		const Body& used = thing.Settings;
		Mend(thing.At, *body, used);
		if (body->Kind != used.Kind || body->Mass != used.Mass || body->CanTurn != used.CanTurn ||
			body->IsFast != used.IsFast)
			thing.MustMake = true;
	}
	const Pose pose = SoundPoseOf(thing);
	if (TakeInParts(thing, pose) || thing.MustMake)
	{
		Make(thing, pose);
		if (body)
			body->Pushes.clear();
		return;
	}
	switch (thing.How)
	{
	case Motion::Dynamic:
		MoveDynamic(thing, *body, pose);
		break;
	case Motion::Kinematic:
		MoveKinematic(thing, *body, pose, seconds);
		break;
	case Motion::Still:
	case Motion::Carried:
		if (pose != thing.Place)
		{
			if (thing.How == Motion::Still)
			{
				thing.HasMoved = true;
				Make(thing, thing.Place);
			}
			Carry(thing, pose, seconds);
		}
		else if (thing.WasCarried)
		{
			Interface().SetLinearAndAngularVelocity(thing.Solid->GetID(), JPH::Vec3::sZero(), JPH::Vec3::sZero());
			thing.WasCarried = false;
		}
		break;
	case Motion::Figure:
		break; // Walks later.
	}
	if (body && thing.How != Motion::Dynamic)
		body->Pushes.clear();
}

void PhysicsWorld::Bodies::MoveDynamic(Thing& thing, Body& body, const Pose& pose)
{
	JPH::BodyInterface& bodies = Interface();
	const JPH::BodyID id = thing.Solid->GetID();
	const Transform& transform = *m_Transforms->TryGet(thing.At);
	if (transform.Position != thing.Written.Position || transform.Rotation != thing.Written.Rotation)
	{
		thing.Height = pose.Position().z;
		bodies.SetPositionAndRotation(
			id, ToJolt(InPlane(pose.Position())), ToJolt(pose.Rotation), JPH::EActivation::Activate);
	}
	JPH::MotionProperties& motion = *thing.Solid->GetMotionProperties();
	if (body.GravityScale != thing.Settings.GravityScale)
	{
		motion.SetGravityFactor(body.GravityScale);
		bodies.ActivateBody(id);
	}
	motion.SetLinearDamping(body.Damping);
	motion.SetAngularDamping(body.AngularDamping);
	if (body.Velocity != thing.Settings.Velocity)
		bodies.SetLinearVelocity(id, ToJolt(InPlane(body.Velocity)));
	if (body.AngularVelocity != thing.Settings.AngularVelocity)
		bodies.SetAngularVelocity(id, Turning(body));
	for (const BodyPush& push : body.Pushes)
	{
		if (!IsSound(push.Amount / body.Mass) || !IsSound(push.Point))
		{
			Say(thing.At, "a push on it was none that anything can give, so it had no effect");
			continue;
		}
		const JPH::Vec3 amount = ToJolt(push.Turns ? push.Amount : InPlane(push.Amount));
		const JPH::Vec3 point = ToJolt(InPlane(push.Point));
		if (push.Turns)
			bodies.AddAngularImpulse(id, amount);
		else if (push.IsForce && push.HasPoint)
			bodies.AddForce(id, amount, point);
		else if (push.IsForce)
			bodies.AddForce(id, amount);
		else if (push.HasPoint)
			bodies.AddImpulse(id, amount, point);
		else
			bodies.AddImpulse(id, amount);
	}
	body.Pushes.clear();
	thing.Settings = body;
}

void PhysicsWorld::Bodies::MoveKinematic(Thing& thing, const Body& body, const Pose& pose, float seconds)
{
	thing.Settings = body;
	if (pose != thing.Place)
	{
		Carry(thing, pose, seconds);
		return;
	}
	const JPH::Vec3 velocity = ToJolt(InPlane(body.Velocity)), turning = Turning(body);
	if (thing.Solid->GetLinearVelocity() != velocity || thing.Solid->GetAngularVelocity() != turning)
		Interface().SetLinearAndAngularVelocity(thing.Solid->GetID(), velocity, turning);
	thing.WasCarried = false;
}

void PhysicsWorld::Bodies::Carry(Thing& thing, const Pose& pose, float seconds)
{
	const vec3 to = InPlane(pose.Position());
	thing.Place = pose;
	thing.Height = pose.Position().z;
	if (!thing.Solid)
		return;
	const JPH::BodyID id = thing.Solid->GetID();
	if (glm::distance(FromJolt(thing.Solid->GetPosition()), to) > s_FastestCarried * seconds)
	{
		WakeAround(*thing.Solid);
		Interface().SetPositionAndRotation(id, ToJolt(to), ToJolt(pose.Rotation), JPH::EActivation::Activate);
		Interface().SetLinearAndAngularVelocity(id, JPH::Vec3::sZero(), JPH::Vec3::sZero());
		WakeAround(*thing.Solid);
	}
	else
		Interface().MoveKinematic(id, ToJolt(to), ToJolt(pose.Rotation), seconds);
	thing.WasCarried = true;
}

// --- what Jolt has of it ---

void PhysicsWorld::Bodies::MakeSystem()
{
	m_Memory = std::make_unique<JPH::TempAllocatorImplWithMallocFallback>(s_StepMemory);
	m_Jobs = std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs);
	m_System = std::make_unique<JPH::PhysicsSystem>();
	m_System->Init(s_MostBodies, 1, s_MostPairs, s_MostContacts, m_Layers, m_Layers, m_Layers);
	m_System->SetContactListener(this);
	m_System->SetGravity(ToJolt(InPlane(m_Rules.Gravity)));
}

Result<PlacedShape> PhysicsWorld::Bodies::ShapeOf(Part& part, float shrink)
{
	if (!IsSound(part.Place))
		return Error{"its Collider is nowhere where anything can be"};
	if (!IsWithin(part.Settings.Friction, 0, s_Farthest) || !IsWithin(part.Settings.Bounce, 0, s_Farthest))
		return Error{"its Collider has a Friction or a Bounce that nothing can have"};
	ShapeOrder order{part.Place, m_Rules.IsFlat, reinterpret_cast<uint64_t>(&part), shrink};
	if (part.Settings.Shape != ColliderShape::Tiles)
	{
		part.Tiles.reset();
		if (!IsOfMeshes(part.Settings.Shape))
			return MakeShape(part.Settings, order);
		const ShownMeshes meshes{
			m_Assets.Kept<SolidMeshes>(), part.Meshes, part.Settings.IsTrigger, part.Whole->Place.Rotation};
		std::string remark;
		order.Meshes = &meshes;
		order.Remark = &remark;
		Result<PlacedShape> shape = MakeShape(part.Settings, order);
		if (!remark.empty())
			Say(Entity::None, remark);
		return shape;
	}
	const TileMap* map = m_TileMaps->TryGet(part.At);
	if (!map)
		return Error{"its Collider is made of Tiles, but it has no TileMap"};
	if (!part.Tiles)
		part.Tiles = std::make_unique<TilesShape>();
	const Sheet& sheet = SheetOf(map->Texture);
	return part.Tiles->Make(*map, CellSizeOf(*map, sheet.First), sheet.Solids, part.Settings, order);
}

std::vector<PlacedShape> PhysicsWorld::Bodies::ShapesOf(Thing& thing)
{
	std::vector<PlacedShape> shapes;
	for (const std::unique_ptr<Part>& part : thing.Parts)
	{
		if (thing.How == Motion::Dynamic && part->Settings.Shape == ColliderShape::Mesh)
		{
			Say(part->At,
				"its Collider is a Mesh, whose triangles cannot fall. Take a Convex or several simple colliders for a "
				"Dynamic Body, or make the Body Kinematic or Static");
			continue;
		}
		Result<PlacedShape> shape = ShapeOf(*part, 0);
		if (!shape)
			Say(part->At, shape.GetError().Message);
		else if (shape->Shape)
			shapes.push_back(shape.Take());
	}
	return shapes;
}

void PhysicsWorld::Bodies::Make(Thing& thing, const Pose& pose)
{
	Unmake(thing);
	thing.MustMake = false;
	thing.Place = pose;
	thing.Height = pose.Position().z;
	const Body* body = thing.HasBody ? m_BodyOf->TryGet(thing.At) : nullptr;
	thing.Settings = body ? *body : Body();
	if (thing.IsFigure)
		thing.How = Motion::Figure;
	else if (body && body->Kind == BodyKind::Dynamic)
		thing.How = Motion::Dynamic;
	else if (body && body->Kind == BodyKind::Kinematic)
		thing.How = Motion::Kinematic;
	else
		thing.How = thing.HasMoved ? Motion::Carried : Motion::Still;
	const bool isDynamic = thing.How == Motion::Dynamic;
	if (thing.How == Motion::Dynamic || thing.How == Motion::Kinematic || thing.IsFigure)
	{
		if (!m_Transforms->TryGet(thing.At))
		{
			m_World.Add<Transform>(thing.At);
			LookUp();
		}
		thing.Written = *m_Transforms->TryGet(thing.At);
	}

	JPH::RefConst<JPH::Shape> shape = Join(ShapesOf(thing));
	if (!shape)
	{
		if (!isDynamic && thing.How != Motion::Kinematic)
			return;
		shape = new JPH::EmptyShape(); // It moves and meets nothing.
	}
	// Only triangles can be too many, and to ask takes long where a map has thousands of parts.
	const bool hasMeshes =
		std::ranges::any_of(thing.Parts, [](const auto& part) { return IsOfMeshes(part->Settings.Shape); });
	if (hasMeshes && shape->GetSubShapeIDBitsRecursive() > JPH::SubShapeID::MaxBits)
	{
		Say(thing.At,
			"what is solid of it has more parts and triangles than one body can have. Take several, or simpler meshes");
		return;
	}
	if (!m_System)
		MakeSystem();

	uint64_t members = 0;
	bool isTrigger = !thing.Parts.empty();
	thing.IsMixed = thing.Bearer != Entity::None;
	for (const std::unique_ptr<Part>& part : thing.Parts)
	{
		members |= part->Members;
		isTrigger &= part->Settings.IsTrigger;
		thing.IsMixed |= part->Settings.IsOneWay || part->Members != thing.Parts[0]->Members;
	}
	JPH::BodyCreationSettings settings(shape, ToJolt(InPlane(pose.Position())), ToJolt(pose.Rotation),
		isDynamic                    ? JPH::EMotionType::Dynamic
		: thing.How == Motion::Still ? JPH::EMotionType::Static
									 : JPH::EMotionType::Kinematic,
		m_Layers.SetOf(members, thing.How != Motion::Still));
	settings.mUserData = reinterpret_cast<uint64_t>(&thing);
	settings.mIsSensor = isTrigger;
	// What of a trigger moves by itself has to notice walls as well.
	settings.mCollideKinematicVsNonDynamic = isTrigger && thing.How != Motion::Still;
	// Contacts of several parts must not become one.
	settings.mUseManifoldReduction = thing.Parts.size() == 1;
	if (thing.IsFigure)
	{
		MakeFigure(thing, pose, settings);
		return;
	}
	if (isDynamic)
	{
		settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
		settings.mMassPropertiesOverride.mMass = body->Mass;
		if (shape->GetSubType() == JPH::EShapeSubType::Empty)
		{
			settings.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
			settings.mMassPropertiesOverride.mInertia = JPH::Mat44::sScale(body->Mass);
			settings.mMassPropertiesOverride.mInertia(3, 3) = 1;
		}
		settings.mEnhancedInternalEdgeRemoval = true;
		settings.mMotionQuality =
			body->IsFast && !isTrigger ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
		settings.mGravityFactor = body->GravityScale;
		settings.mLinearDamping = body->Damping;
		settings.mAngularDamping = body->AngularDamping;
		using JPH::EAllowedDOFs;
		if (m_Rules.IsFlat)
			settings.mAllowedDOFs =
				body->CanTurn ? EAllowedDOFs::Plane2D : EAllowedDOFs::TranslationX | EAllowedDOFs::TranslationY;
		else if (!body->CanTurn)
			settings.mAllowedDOFs =
				EAllowedDOFs::TranslationX | EAllowedDOFs::TranslationY | EAllowedDOFs::TranslationZ;
	}
	else if (shape->MustBeStatic())
	{
		// Triangles have no weight, and what is moved needs one, although it does not count.
		settings.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
		settings.mMassPropertiesOverride.mMass = 1;
		settings.mMassPropertiesOverride.mInertia = JPH::Mat44::sIdentity();
	}
	if (isDynamic || thing.How == Motion::Kinematic)
	{
		settings.mLinearVelocity = ToJolt(InPlane(body->Velocity));
		settings.mAngularVelocity = Turning(*body);
	}
	thing.Solid = Interface().CreateBody(settings);
	if (!thing.Solid)
	{
		Say(Entity::None, std::format("there are more than {} bodies. The others do nothing", s_MostBodies));
		thing.How = Motion::Still;
		return;
	}
	Interface().AddBody(
		thing.Solid->GetID(), thing.How == Motion::Still ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
	if (m_Seconds > 0)
		WakeAround(*thing.Solid);
}

void PhysicsWorld::Bodies::MakeFigure(Thing& thing, const Pose& pose, JPH::BodyCreationSettings inside)
{
	Part& part = *thing.Parts[0];
	const Character& character = *m_Characters->TryGet(thing.At);
	if (part.Settings.Shape != ColliderShape::Box && part.Settings.Shape != ColliderShape::Sphere &&
		part.Settings.Shape != ColliderShape::Capsule)
	{
		Say(thing.At, "a Character has to have the shape of a Box, a Sphere or a Capsule");
		return;
	}
	const Result<SolidShape> solid = Measure(part.Settings, part.Place, m_Rules.IsFlat);
	if (!solid)
	{
		Say(thing.At, solid.GetError().Message);
		return;
	}
	const float room = RoomAround(*solid);
	Result<PlacedShape> shape = ShapeOf(part, room);
	if (!shape)
	{
		Say(thing.At, shape.GetError().Message);
		return;
	}
	const PlacedShape placed = shape.Take();
	JPH::CharacterVirtualSettings settings;
	settings.mShape = Join(std::span(&placed, 1));
	settings.mCharacterPadding = room;
	settings.mID = JPH::CharacterID(part.Number);
	settings.mMass = character.Mass;
	settings.mMaxStrength = character.Strength;
	settings.mEnhancedInternalEdgeRemoval = true;
	settings.mInnerBodyShape = inside.GetShape();
	settings.mInnerBodyLayer = inside.mObjectLayer;
	thing.Figure =
		new JPH::CharacterVirtual(&settings, inside.mPosition, inside.mRotation, inside.mUserData, m_System.get());
	thing.Figure->SetListener(this);
	thing.Solid = m_System->GetBodyLockInterfaceNoLock().TryGetBody(thing.Figure->GetInnerBodyID());
	thing.Place = pose;
}

void PhysicsWorld::Bodies::Unmake(Thing& thing)
{
	if (thing.Solid)
		m_Joints.LetGo(*thing.Solid);
	if (thing.Figure)
	{
		if (thing.Solid)
			WakeAround(*thing.Solid);
		thing.Figure = nullptr; // Takes the body inside of it with it.
	}
	else if (thing.Solid)
	{
		WakeAround(*thing.Solid); // What stood on it falls.
		Interface().RemoveBody(thing.Solid->GetID());
		Interface().DestroyBody(thing.Solid->GetID());
	}
	thing.Solid = nullptr;
	thing.WasCarried = false;
}

void PhysicsWorld::Bodies::WakeAround(const JPH::Body& solid)
{
	JPH::AABox box = solid.GetWorldSpaceBounds();
	box.ExpandBy(JPH::Vec3::sReplicate(0.1f));
	Interface().ActivateBodiesInAABox(box, {}, {});
}

// --- a step ---

void PhysicsWorld::Bodies::Step(float seconds)
{
	m_Seconds = seconds;
	m_Noted.clear();
	Refresh(seconds);
	if (!m_System)
		return;
	for (const std::unique_ptr<Thing>& thing : m_Things)
		if (thing->Figure)
			Walk(*thing, seconds);
	for (const std::unique_ptr<Thing>& thing : m_Things)
		if (thing->Bearer != Entity::None)
			Update(*thing, seconds);
	m_Joints.Update(*m_System, m_Rules.IsFlat, seconds);
	// Longer steps than these make stacks shake.
	const int parts = std::max(static_cast<int>(std::ceil(seconds * 60 - 0.01f)), 1);
	if (m_System->Update(seconds, parts, m_Memory.get(), m_Jobs.get()) != JPH::EPhysicsUpdateError::None)
		Say(Entity::None, "too many things touch each other at once, so some go through others");
	m_Joints.Tell(seconds / static_cast<float>(parts));
	for (const std::unique_ptr<Thing>& thing : m_Things)
		if (thing->Figure)
			Settle(*thing);
		else
			WriteBack(*thing);
	m_WorldRevision = m_World.Revision();
	GatherTouches();
}

bool PhysicsWorld::Bodies::Put(const Thing& thing, const vec3& position, const quat& rotation)
{
	Transform& transform = *TryGet(m_Transforms, thing.At);
	const Entity parent = m_World.ParentOf(thing.At);
	const Pose above = parent == Entity::None ? Pose() : PoseOf(parent);
	m_LastParent = Entity::None;
	if (parent == Entity::None)
	{
		transform.Position = position;
		transform.Rotation = rotation;
		return true;
	}
	const vec3 local(glm::inverse(above.Matrix) * vec4(position, 1));
	if (!IsSound(above) || !IsSound(local)) // Something above it is scaled to nothing.
		return false;
	transform.Position = local;
	transform.Rotation = Mirrored(glm::normalize(glm::inverse(above.Rotation) * rotation), above.Mirror);
	return true;
}

void PhysicsWorld::Bodies::WriteBack(Thing& thing)
{
	if (!thing.Solid || (thing.How != Motion::Dynamic && thing.How != Motion::Kinematic))
		return;
	const bool isAwake = thing.Solid->IsActive();
	if (thing.How == Motion::Kinematic && (thing.WasCarried || !isAwake))
		return;
	Body& body = *TryGet(m_BodyOf, thing.At);
	const bool sleepsOn = !isAwake && body.IsAsleep && thing.Depth == 0;
	body.IsAsleep = !isAwake;
	if (sleepsOn)
		return;
	vec3 position = FromJolt(thing.Solid->GetPosition());
	if (m_Rules.IsFlat)
		position.z = thing.Height;
	if (!Put(thing, position, FromJolt(thing.Solid->GetRotation())))
		return;
	thing.Written = *m_Transforms->TryGet(thing.At);
	thing.Place = PoseOf(thing.At);
	if (thing.How == Motion::Dynamic)
	{
		body.Velocity = FromJolt(thing.Solid->GetLinearVelocity());
		body.AngularVelocity = glm::degrees(FromJolt(thing.Solid->GetAngularVelocity()));
	}
	thing.Settings = body;
}

vec3 PhysicsWorld::Bodies::UpOf(const Character& character) const
{
	const vec3 gravity = InPlane(m_Rules.Gravity) * character.GravityScale;
	const float pull = glm::length(gravity);
	return pull > 1e-6f ? -gravity / pull : vec3(0);
}

const Thing* PhysicsWorld::Bodies::GroundOf(const Thing& figure) const
{
	const JPH::Body* ground = TryGetSolid(figure.Figure->GetGroundBodyID());
	return ground ? &ThingOf(*ground) : nullptr;
}

vec3 PhysicsWorld::Bodies::CarriedWith(const Thing& figure) const
{
	const Thing* ground = GroundOf(figure);
	if (figure.Figure->GetGroundState() != JPH::CharacterBase::EGroundState::OnGround || !ground)
		return vec3(0);
	// What is above it in the tree takes it along already.
	return m_World.IsInside(figure.At, ground->At) ? vec3(0) : InPlane(FromJolt(figure.Figure->GetGroundVelocity()));
}

// What figures meet and ask for on their way.
struct PhysicsWorld::Bodies::Surroundings
{
	Surroundings(const Bodies& bodies, const Thing& figure)
		: Broad(bodies.m_Layers, figure.Solid->GetObjectLayer()),
		  Layer(bodies.m_Layers, figure.Solid->GetObjectLayer())
	{
	}
	JPH::DefaultBroadPhaseLayerFilter Broad;
	JPH::DefaultObjectLayerFilter Layer;
	JPH::BodyFilter Solid;
	JPH::ShapeFilter Shape;
};

void PhysicsWorld::Bodies::Walk(Thing& thing, float seconds)
{
	Character& character = *TryGet(m_Characters, thing.At);
	Mend(thing.At, character);
	JPH::CharacterVirtual& figure = *thing.Figure;
	const Surroundings around(*this, thing);

	vec3 up = UpOf(character);
	const bool falls = up != vec3(0); // Otherwise it flies or is seen from above, and nothing is a floor.
	if (!falls)
		up = vec3(0, 1, 0);
	figure.SetUp(ToJolt(up));
	figure.SetMaxSlopeAngle(falls ? glm::radians(std::max(character.MaxSlope, 0.1f)) : 0);
	figure.SetMass(falls ? character.Mass : 0);
	figure.SetMaxStrength(character.Strength);
	thing.FallsThrough = character.FallsThrough;

	const Pose pose = SoundPoseOf(thing);
	thing.Height = pose.Position().z;
	if (pose != thing.Place)
	{
		figure.SetPosition(ToJolt(InPlane(pose.Position())));
		figure.SetRotation(ToJolt(pose.Rotation));
		figure.RefreshContacts(around.Broad, around.Layer, around.Solid, around.Shape, *m_Memory);
	}

	// Its own velocity is seen from what it stands on.
	figure.UpdateGroundVelocity();
	vec3 velocity = InPlane(character.Velocity);
	const float rising = glm::dot(velocity, up);
	const bool stood = falls && figure.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround && rising <= 0;
	if (stood)
		velocity -= up * rising;
	else
		velocity += InPlane(m_Rules.Gravity) * character.GravityScale * seconds;
	if (falls)
		velocity += CarriedWith(thing);
	thing.WalkVelocity = velocity;
	figure.SetLinearVelocity(ToJolt(velocity));

	const JPH::Vec3 weight = ToJolt(-up * glm::length(InPlane(m_Rules.Gravity)));
	if (falls)
	{
		const vec3 along = velocity - up * glm::dot(velocity, up);
		JPH::CharacterVirtual::ExtendedUpdateSettings steps;
		// As far down as the steepest slope can take it in one step, or a step of stairs.
		const float down = std::max(
			character.StepHeight, glm::length(along) * seconds * std::tan(glm::radians(character.MaxSlope)) + 0.02f);
		steps.mStickToFloorStepDown = ToJolt(-up * down);
		steps.mWalkStairsStepUp = ToJolt(up * character.StepHeight);
		figure.ExtendedUpdate(
			seconds, weight, steps, around.Broad, around.Layer, around.Solid, around.Shape, *m_Memory);
	}
	else
		figure.Update(seconds, weight, around.Broad, around.Layer, around.Solid, around.Shape, *m_Memory);
	thing.Stands = stood || (falls && figure.IsSupported());

	// What it hit takes away what goes against it.
	character.IsAtWall = character.IsAtCeiling = false;
	const float walkable = falls ? std::cos(glm::radians(character.MaxSlope)) : 2.0f;
	for (const JPH::CharacterContact& contact : figure.GetActiveContacts())
	{
		if (!contact.mHadCollision || contact.mWasDiscarded || contact.mIsSensorB)
			continue;
		const vec3 normal = InPlane(FromJolt(contact.mSurfaceNormal));
		const float upwards = glm::dot(normal, up);
		if (upwards >= walkable)
			continue;
		const float against = glm::dot(velocity - InPlane(FromJolt(contact.mLinearVelocity)), normal);
		if (against < 0)
			velocity -= normal * against;
		character.IsAtCeiling |= falls && upwards < -0.7f;
		character.IsAtWall |= !falls || std::abs(upwards) <= 0.7f;
	}
	character.Velocity = velocity;
	PutFigure(thing);
}

void PhysicsWorld::Bodies::PutFigure(Thing& thing)
{
	vec3 position = FromJolt(thing.Figure->GetPosition());
	if (m_Rules.IsFlat)
	{
		if (position.z != 0)
			thing.Figure->SetPosition(ToJolt(InPlane(position)));
		position.z = thing.Height;
	}
	if (Put(thing, position, FromJolt(thing.Figure->GetRotation())))
		thing.Place = PoseOf(thing.At);
}

void PhysicsWorld::Bodies::Settle(Thing& thing)
{
	Character& character = *TryGet(m_Characters, thing.At);
	JPH::CharacterVirtual& figure = *thing.Figure;
	const Surroundings around(*this, thing);
	figure.RefreshContacts(around.Broad, around.Layer, around.Solid, around.Shape, *m_Memory);
	const vec3 up = UpOf(character);
	const bool falls = up != vec3(0);
	// On its way down a lift is still in the way of a figure that goes down with it, so that comes after it now. So it
	// is with a lift that slows down on its way up.
	const float down = std::max(character.StepHeight, s_LiftGap) + figure.GetCharacterPadding();
	if (thing.Stands && !figure.IsSupported() &&
		figure.StickToFloor(ToJolt(-up * down), around.Broad, around.Layer, around.Solid, around.Shape, *m_Memory))
		PutFigure(thing);

	character.IsOnGround = falls && figure.GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
	character.GroundVelocity = character.IsOnGround ? CarriedWith(thing) : vec3(0);
	if (character.IsOnGround)
	{
		character.Velocity -= character.GroundVelocity;
		character.Velocity -= up * glm::dot(character.Velocity, up);
	}
	const Thing* ground = falls && figure.IsSupported() ? GroundOf(thing) : nullptr;
	character.GroundNormal = ground ? InPlane(FromJolt(figure.GetGroundNormal())) : vec3(0);
	character.Ground = ground ? m_World.IdOf(ground->At) : EntityId();
}

// --- contacts ---

bool PhysicsWorld::Bodies::WereTouching(const Part& first, const Part& second) const
{
	const uint64_t key = uint64_t(std::min(first.Number, second.Number)) << 32 | std::max(first.Number, second.Number);
	const auto found = std::ranges::lower_bound(m_Contacts, key, {}, &Contact::Key);
	return found != m_Contacts.end() && found->Key == key;
}

bool PhysicsWorld::Bodies::Carries(const JPH::Body& platform, const Part& part, const Part& other, const vec3& push,
	float depth, const vec3& velocity) const
{
	const vec3 up = glm::normalize(FromJolt(platform.GetRotation()) * vec3(part.Place[1]));
	if (glm::dot(push, up) < s_StillUp)
		return false;
	if (WereTouching(part, other))
		return depth <= s_SunkInWhenThere;
	const float rising = glm::dot(velocity, up);
	return rising < 0.1f && depth <= s_SunkInWhenComing - rising * m_Seconds * 1.5f;
}

JPH::ValidateResult PhysicsWorld::Bodies::OnContactValidate(
	const JPH::Body& first, const JPH::Body& second, JPH::RVec3Arg, const JPH::CollideShapeResult& hit)
{
	if (!ThingOf(first).IsMixed && !ThingOf(second).IsMixed)
		return JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
	const Part& a = PartOf(first, hit.mSubShapeID1);
	const Part& b = PartOf(second, hit.mSubShapeID2);
	if ((a.Meets & b.Members) == 0 || BelongTogether(*a.Whole, *b.Whole))
		return JPH::ValidateResult::RejectContact;
	if (a.Settings.IsTrigger || b.Settings.IsTrigger)
		return JPH::ValidateResult::AcceptContact;
	const vec3 push = FromJolt(hit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero())); // Of the second.
	const vec3 velocity = FromJolt(second.GetLinearVelocity() - first.GetLinearVelocity());
	if ((a.Settings.IsOneWay && !Carries(first, a, b, push, hit.mPenetrationDepth, velocity)) ||
		(b.Settings.IsOneWay && !Carries(second, b, a, -push, hit.mPenetrationDepth, -velocity)))
		return JPH::ValidateResult::RejectContact;
	return JPH::ValidateResult::AcceptContact;
}

bool PhysicsWorld::Bodies::OnContactValidate(const JPH::CharacterVirtual* figure, const JPH::CharacterContact& contact)
{
	const JPH::Body* solid = TryGetSolid(contact.mBodyB);
	if (!solid)
		return false;
	const Thing& thing = *reinterpret_cast<const Thing*>(figure->GetUserData());
	const Part& own = *thing.Parts[0];
	const Part& part = PartOf(*solid, contact.mSubShapeIDB);
	// Triggers notice the body inside of it.
	if (part.Settings.IsTrigger || own.Settings.IsTrigger || (own.Meets & part.Members) == 0 ||
		BelongTogether(thing, *part.Whole))
		return false;
	// Where a side and the upper face meet, Jolt may take the upper one for what is touched, and the figure would stand
	// on the side of a ledge. The contact is Jolt's own and only looks constant from here.
	const JPH::Vec3 up = figure->GetUp();
	if (contact.mContactNormal.Dot(up) < s_StillSide && contact.mSurfaceNormal.Dot(up) > s_StillSide)
		const_cast<JPH::CharacterContact&>(contact).mSurfaceNormal = contact.mContactNormal;
	return !part.Settings.IsOneWay ||
		   (!thing.FallsThrough && Carries(*solid, part, own, FromJolt(contact.mContactNormal), -contact.mDistance,
									   thing.WalkVelocity - FromJolt(contact.mLinearVelocity)));
}

void PhysicsWorld::Bodies::Note(const Part& first, const Part& second, Contact contact)
{
	const bool isInOrder = first.Number < second.Number;
	const Part* parts[2] = {isInOrder ? &first : &second, isInOrder ? &second : &first};
	contact.Key = uint64_t(parts[0]->Number) << 32 | parts[1]->Number;
	for (int i = 0; i < 2; i++)
	{
		contact.Parts[i] = parts[i];
		contact.At[i] = parts[i]->Whole->At;
		contact.PartAt[i] = parts[i]->At;
	}
	if (!isInOrder)
		contact.Normal = -contact.Normal;
	m_Noted.push_back(contact);
}

void PhysicsWorld::Bodies::Note(const JPH::Body& first, const JPH::Body& second, const JPH::ContactManifold& manifold,
	JPH::ContactSettings& settings)
{
	const Part& a = PartOf(first, manifold.mSubShapeID1);
	const Part& b = PartOf(second, manifold.mSubShapeID2);
	settings.mCombinedFriction = std::sqrt(a.Settings.Friction * b.Settings.Friction);
	settings.mCombinedRestitution = std::max(a.Settings.Bounce, b.Settings.Bounce);
	Contact contact;
	contact.IsTrigger = a.Settings.IsTrigger || b.Settings.IsTrigger;
	settings.mIsSensor |= contact.IsTrigger;
	contact.Normal = -FromJolt(manifold.mWorldSpaceNormal);
	contact.Depth = manifold.mPenetrationDepth;
	contact.Speed =
		std::max(glm::dot(FromJolt(second.GetLinearVelocity() - first.GetLinearVelocity()), contact.Normal), 0.0f);
	// Jolt tells of what will touch soon as well.
	if (contact.Depth < -0.005f && contact.Speed * m_Seconds < -contact.Depth)
		return;
	for (const JPH::Vec3& point : manifold.mRelativeContactPointsOn1)
		contact.Position += FromJolt(manifold.mBaseOffset + point);
	contact.Position /= static_cast<float>(manifold.mRelativeContactPointsOn1.size());
	Note(a, b, contact);
}

void PhysicsWorld::Bodies::Note(
	const JPH::CharacterVirtual& figure, const JPH::CharacterContact& contact, JPH::CharacterContactSettings& settings)
{
	const Thing& thing = *reinterpret_cast<const Thing*>(figure.GetUserData());
	settings.mCanReceiveImpulses = figure.GetMaxStrength() > 0;
	const vec3 velocity = thing.WalkVelocity - FromJolt(contact.mLinearVelocity);
	const vec3 normal = FromJolt(contact.mContactNormal);
	Note(*thing.Parts[0], PartOf(*TryGetSolid(contact.mBodyB), contact.mSubShapeIDB),
		{.Position = FromJolt(contact.mPosition),
			.Normal = normal,
			.Depth = -contact.mDistance,
			.Speed = std::max(-glm::dot(velocity, normal), 0.0f)});
}

void PhysicsWorld::Bodies::GatherTouches()
{
	// Of each pair the deepest place counts. A stable order for equal ones keeps it the same in every run.
	std::ranges::stable_sort(
		m_Noted, [](const Contact& a, const Contact& b) { return a.Key != b.Key ? a.Key < b.Key : a.Depth > b.Depth; });
	m_Noted.erase(
		std::unique(m_Noted.begin(), m_Noted.end(), [](const Contact& a, const Contact& b) { return a.Key == b.Key; }),
		m_Noted.end());

	const auto isAwake = [](const Thing& thing) { return thing.Figure || (thing.Solid && thing.Solid->IsActive()); };
	std::vector<Contact> now, all;
	auto before = m_Contacts.begin();
	const auto finish = [&](const Contact& old)
	{
		Contact contact = old;
		const bool isGone =
			m_Gone.contains(static_cast<uint32_t>(old.Key >> 32)) || m_Gone.contains(static_cast<uint32_t>(old.Key));
		// Of what sleeps Jolt says nothing, and it still lies where it lay.
		const bool stays = !isGone && !isAwake(*old.Parts[0]->Whole) && !isAwake(*old.Parts[1]->Whole) &&
						   old.Parts[0]->Whole->Solid && old.Parts[1]->Whole->Solid;
		contact.Phase = stays ? TouchPhase::Stays : TouchPhase::Ends;
		contact.Speed = 0;
		all.push_back(contact);
		if (stays)
			now.push_back(contact);
	};
	for (Contact& contact : m_Noted)
	{
		for (; before != m_Contacts.end() && before->Key < contact.Key; ++before)
			finish(*before);
		if (before != m_Contacts.end() && before->Key == contact.Key)
		{
			contact.Phase = TouchPhase::Stays;
			contact.Speed = 0;
			++before;
		}
		all.push_back(contact);
		now.push_back(contact);
	}
	for (; before != m_Contacts.end(); ++before)
		finish(*before);
	m_Contacts = std::move(now);
	m_Gone.clear();

	m_Touches.clear();
	for (const Contact& contact : all)
		for (int i = 0; i < 2; i++)
			m_Touches.push_back({.Thing = contact.At[i],
				.Part = contact.PartAt[i],
				.Other = contact.At[1 - i],
				.OtherPart = contact.PartAt[1 - i],
				.Phase = contact.Phase,
				.IsTrigger = contact.IsTrigger,
				.Position = contact.Position,
				.Normal = i == 0 ? contact.Normal : -contact.Normal,
				.Speed = contact.Speed});
}

// --- questions ---

class PhysicsWorld::Bodies::Filter final : public JPH::ObjectLayerFilter,
										   public JPH::BodyFilter,
										   public JPH::ShapeFilter
{
public:
	Filter(const Bodies& bodies, const PhysicsFilter& filter)
		: m_Bodies(bodies),
		  m_SeesTriggers(filter.SeesTriggers)
	{
		if (const auto except = bodies.m_ByEntity.find(filter.Except); except != bodies.m_ByEntity.end())
			m_Except = except->second;
		if (filter.Layers.empty())
			return;
		m_Members = 0;
		for (const std::string& name : filter.Layers)
			m_Members |= bodies.m_Layers.Find(name).value_or(0);
	}
	bool ShouldCollide(JPH::ObjectLayer layer) const override
	{
		return (m_Bodies.m_Layers.MembersOf(layer) & m_Members) != 0;
	}
	bool ShouldCollide(const JPH::BodyID&) const override { return true; }
	bool ShouldCollideLocked(const JPH::Body& body) const override
	{
		return &ThingOf(body) != m_Except && (m_SeesTriggers || !body.IsSensor());
	}
	bool ShouldCollide(const JPH::Shape* shape, const JPH::SubShapeID&) const override
	{
		// Only the pieces know to which collider they belong, not what holds them together.
		const Part* part = reinterpret_cast<const Part*>(shape->GetUserData());
		return !part || ((m_SeesTriggers || !part->Settings.IsTrigger) && (part->Members & m_Members) != 0);
	}
	bool ShouldCollide(
		const JPH::Shape*, const JPH::SubShapeID&, const JPH::Shape* shape, const JPH::SubShapeID& at) const override
	{
		return ShouldCollide(shape, at);
	}

private:
	const Bodies& m_Bodies;
	bool m_SeesTriggers;
	const Thing* m_Except = nullptr;
	uint64_t m_Members = ~0ull;
};

std::optional<PhysicsHit> PhysicsWorld::Bodies::CastRay(
	const vec3& from, const vec3& direction, float length, const PhysicsFilter& filter) const
{
	const vec3 way = InPlane(direction);
	const float size = glm::length(way);
	if (!m_System || !IsSound(from) || !IsSound(way) || !(size > 0) || !(length > 0))
		return {};
	length = std::min(length, s_FarthestLook);
	const JPH::RRayCast ray(ToJolt(InPlane(from)), ToJolt(way / size * length));
	JPH::RayCastSettings settings;
	settings.mTreatConvexAsSolid = false;
	JPH::ClosestHitCollisionCollector<JPH::CastRayCollector> closest;
	const Filter only(*this, filter);
	m_System->GetNarrowPhaseQueryNoLock().CastRay(ray, settings, closest, {}, only, only, only);
	if (!closest.HadHit())
		return {};
	const JPH::Body& solid = *TryGetSolid(closest.mHit.mBodyID);
	const JPH::RVec3 at = ray.GetPointOnRay(closest.mHit.mFraction);
	const Part& part = PartOf(solid, closest.mHit.mSubShapeID2);
	return PhysicsHit{part.Whole->At, part.At, FromJolt(at),
		FromJolt(solid.GetWorldSpaceSurfaceNormal(closest.mHit.mSubShapeID2, at)), closest.mHit.mFraction * length};
}

Result<PlacedShape> PhysicsWorld::Bodies::ShapeToLookWith(const Collider& shape, const quat& rotation) const
{
	if (shape.Shape != ColliderShape::Convex)
		return MakeShape(shape, {.IsFlat = m_Rules.IsFlat});
	const MeshSource named{.Asset = shape.Mesh, .IsNamed = true};
	const ShownMeshes meshes{
		m_Assets.Kept<SolidMeshes>(), std::span(&named, shape.Mesh ? 1 : 0), false, glm::normalize(rotation)};
	return MakeShape(shape, {.IsFlat = m_Rules.IsFlat, .Meshes = &meshes});
}

std::optional<PhysicsHit> PhysicsWorld::Bodies::CastShape(const Collider& shape, const vec3& from, const quat& rotation,
	const vec3& direction, float length, const PhysicsFilter& filter) const
{
	const vec3 way = InPlane(direction);
	const float size = glm::length(way);
	if (!m_System || !IsSound(Pose{glm::translate(mat4(1), from), rotation}) || !IsSound(way) || !(size > 0) ||
		!(length > 0))
		return {};
	length = std::min(length, s_FarthestLook);
	const Result<PlacedShape> made = ShapeToLookWith(shape, rotation);
	if (!made)
		return {};
	const JPH::RefConst<JPH::Shape> whole = Join(std::span(&*made, 1));
	const JPH::RMat44 start = CenterOfMassPlace(*whole, InPlane(from), rotation);
	const JPH::RShapeCast cast(whole, JPH::Vec3::sOne(), start, ToJolt(way / size * length));
	JPH::ShapeCastSettings settings;
	settings.mReturnDeepestPoint = true;
	JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> closest;
	const Filter only(*this, filter);
	const JPH::RVec3 base = start.GetTranslation(); // Places count from there, so that they are exact far away as well.
	m_System->GetNarrowPhaseQueryNoLock().CastShape(cast, settings, base, closest, {}, only, only, only);
	if (!closest.HadHit())
		return {};
	const Part& part = PartOf(*TryGetSolid(closest.mHit.mBodyID2), closest.mHit.mSubShapeID2);
	return PhysicsHit{part.Whole->At, part.At, FromJolt(base + closest.mHit.mContactPointOn2),
		FromJolt(-closest.mHit.mPenetrationAxis.NormalizedOr(JPH::Vec3::sZero())), closest.mHit.mFraction * length};
}

std::vector<Entity> PhysicsWorld::Bodies::Overlap(
	const Collider& shape, const vec3& at, const quat& rotation, const PhysicsFilter& filter) const
{
	const Result<PlacedShape> made = ShapeToLookWith(shape, rotation);
	if (!m_System || !IsSound(Pose{glm::translate(mat4(1), at), rotation}) || !made)
		return {};
	const JPH::RefConst<JPH::Shape> whole = Join(std::span(&*made, 1));
	const JPH::RMat44 place = CenterOfMassPlace(*whole, InPlane(at), rotation);
	JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> hits;
	const Filter only(*this, filter);
	JPH::CollideShapeSettings settings;
	// Who looks from inside of a closed mesh sees all its triangles from behind, and has to notice them as well.
	settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
	m_System->GetNarrowPhaseQueryNoLock().CollideShape(
		whole, JPH::Vec3::sOne(), place, settings, place.GetTranslation(), hits, {}, only, only, only);
	std::vector<const Part*> parts;
	for (const JPH::CollideShapeResult& hit : hits.mHits)
		parts.push_back(&PartOf(*TryGetSolid(hit.mBodyID2), hit.mSubShapeID2));
	std::ranges::sort(parts, {}, &Part::Number);
	std::vector<Entity> out;
	for (const Part* part : parts)
		if (std::ranges::find(out, part->Whole->At) == out.end())
			out.push_back(part->Whole->At);
	return out;
}

PhysicsCounts PhysicsWorld::Bodies::Counts() const
{
	PhysicsCounts counts;
	counts.Things = static_cast<uint32_t>(m_Things.size());
	counts.Touches = static_cast<uint32_t>(m_Contacts.size());
	counts.Joints = m_Joints.CountHeld();
	for (const std::unique_ptr<Thing>& thing : m_Things)
		counts.Awake += thing->How != Motion::Still && thing->Solid && thing->Solid->IsActive() ? 1 : 0;
	return counts;
}

FoundRules FindRules(const World& world)
{
	FoundRules found;
	world.Each<PhysicsRules>(
		[&](Entity entity, const PhysicsRules& rules)
		{
			found.AreSeveral = found.At != Entity::None;
			found.At = entity;
			found.Rules = rules;
		});
	if (found.AreSeveral)
		for (const World::OutlineEntry& entry : world.Outline())
			if (const PhysicsRules* first = world.TryGet<PhysicsRules>(entry.At))
			{
				found.At = entry.At;
				found.Rules = *first;
				break;
			}
	return found;
}

PhysicsWorld::PhysicsWorld(World& world, AssetView& assets, const std::vector<CollisionLayer>& layers)
	: m_Bodies(std::make_unique<Bodies>(world, assets, layers))
{
	for (const CollisionLayer& layer : layers)
		m_LayerNames.push_back(layer.Name);
}

PhysicsWorld::~PhysicsWorld() = default;

void PhysicsWorld::Step(float seconds)
{
	m_Bodies->Step(seconds);
}

PhysicsCounts PhysicsWorld::Counts() const
{
	return m_Bodies->Counts();
}

std::optional<PhysicsHit> PhysicsWorld::CastRay(
	const vec3& from, const vec3& direction, float length, const PhysicsFilter& filter) const
{
	return m_Bodies->CastRay(from, direction, length, filter);
}

std::optional<PhysicsHit> PhysicsWorld::CastShape(const Collider& shape, const vec3& from, const quat& rotation,
	const vec3& direction, float length, const PhysicsFilter& filter) const
{
	return m_Bodies->CastShape(shape, from, rotation, direction, length, filter);
}

std::vector<Entity> PhysicsWorld::Overlap(
	const Collider& shape, const vec3& at, const quat& rotation, const PhysicsFilter& filter) const
{
	return m_Bodies->Overlap(shape, at, rotation, filter);
}

std::span<const Touch> PhysicsWorld::Touches() const
{
	return m_Bodies->Touches();
}

std::span<const JointBreak> PhysicsWorld::Breaks() const
{
	return m_Bodies->Breaks();
}

} // namespace Engine
