#pragma once
// The bodies of one game. In each step it takes in what has changed in the world's components, lets Jolt move
// everything, and writes back where things are and how fast. docs/PHYSICS.md tells how.
//
// It works on one thread and in an order that depends on nothing but the world, so the same game is the same again.
#include "Engine/Assets/Asset.h"
#include "Engine/PluginApi/PhysicsView.h"
#include "Engine/World/World.h"

#include <memory>

namespace Engine
{

struct PhysicsCounts
{
	uint32_t Things = 0; // Bodies, characters and what is solid without being either.
	uint32_t Awake = 0;  // Bodies that move.
	uint32_t Touches = 0;
	uint32_t Joints = 0; // Those that hold something.
};

struct FoundRules
{
	PhysicsRules Rules;
	Entity At = Entity::None; // Whose they are. None: the scene has none, so these are the usual ones.
	bool AreSeveral = false;  // Others have some as well. The first in the outliner count.
};
FoundRules FindRules(const World& world);

class PhysicsWorld final : public PhysicsView
{
public:
	// Both have to be there for as long as this is. What can be asked is right from the start.
	PhysicsWorld(World& world, AssetView& assets, const std::vector<CollisionLayer>& layers);
	~PhysicsWorld() override;

	void Step(float seconds);
	PhysicsCounts Counts() const;
	const std::vector<std::string>& LayerNames() const { return m_LayerNames; }

	std::optional<PhysicsHit> CastRay(
		const vec3& from, const vec3& direction, float length, const PhysicsFilter& filter = {}) const override;
	std::optional<PhysicsHit> CastShape(const Collider& shape, const vec3& from, const quat& rotation,
		const vec3& direction, float length, const PhysicsFilter& filter = {}) const override;
	std::vector<Entity> Overlap(
		const Collider& shape, const vec3& at, const quat& rotation, const PhysicsFilter& filter = {}) const override;
	std::span<const Touch> Touches() const override;
	std::span<const JointBreak> Breaks() const override;

private:
	class Bodies;
	std::unique_ptr<Bodies> m_Bodies;
	std::vector<std::string> m_LayerNames;
};

} // namespace Engine
