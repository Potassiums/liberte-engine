#pragma once
// A world as a plugin sees it: Engine/PluginApi/WorldAccess.h.
#include "Engine/PluginApi/WorldAccess.h"
#include "Engine/World/World.h"

namespace Engine
{

class WorldPort final : public WorldAccess
{
public:
	explicit WorldPort(World& world)
		: m_World(world)
	{
	}

	Entity Find(EntityId id) const override { return m_World.Find(id); }
	EntityId IdOf(Entity entity) const override { return m_World.IdOf(Checked(entity)); }
	const std::string& NameOf(Entity entity) const override { return m_World.NameOf(Checked(entity)); }
	Entity ParentOf(Entity entity) const override { return m_World.ParentOf(Checked(entity)); }
	std::vector<Entity> ChildrenOf(Entity entity) const override { return m_World.ChildrenOf(CheckedOrNone(entity)); }
	std::vector<Entity> InOrder(Entity from) const override { return m_World.InOrder(CheckedOrNone(from)); }
	mat4 PlaceOf(Entity entity) const override;
	Entity Create(std::string name, Entity parent) override
	{
		return m_World.Create(std::move(name), CheckedOrNone(parent));
	}
	void Destroy(Entity entity) override { m_World.Destroy(Checked(entity)); }

	// The engine asserts that an entity exists. A plugin's mistake must not end the program, so here it is an
	// exception, which the plugin's guard catches.
	Entity Checked(Entity entity) const;
	Entity CheckedOrNone(Entity entity) const { return entity == Entity::None ? entity : Checked(entity); }

protected:
	const void* TryGetComponent(Entity entity, uint64_t type) const override;
	void EachComponent(std::span<const uint64_t> types,
		const std::function<void(Entity entity, std::span<void* const> components)>& run) const override;
	void* AddComponent(Entity entity, uint64_t type) override;
	void RemoveComponent(Entity entity, uint64_t type) override;

private:
	World& m_World;
};

} // namespace Engine
