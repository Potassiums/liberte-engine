#pragma once
// Entities, their tree and their components.
//
// Every entity has an id that is saved, a name, a place in the tree and components, at most one of each type. A
// component that cannot be understood (its plugin is missing, its file was written by a newer version, a field makes no
// sense) is *kept*: it stays on the entity as the JSON it was, is saved again unchanged, and does nothing.
#include "Engine/World/ComponentPool.h"
#include "Engine/World/ComponentRegistry.h"
#include "Engine/World/Entity.h"

#include <entt/entity/storage.hpp>

#include <array>
#include <optional>
#include <span>
#include <tuple>

namespace Engine
{

// A component as it is written.
struct ComponentData
{
	int Version = 1;
	Json Fields;

	bool operator==(const ComponentData&) const = default;
};

struct KeptComponent
{
	std::string Name;
	ComponentData Data;
	std::string Reason; // Why it could not be read.
};

struct PrefabLink; // Prefab.h

class World
{
public:
	static constexpr size_t AtEnd = static_cast<size_t>(-1);

	explicit World(const ComponentRegistry& registry);
	~World();
	World(const World&) = delete;
	World& operator=(const World&) = delete;
	const ComponentRegistry& Registry() const { return m_Registry; }
	// Another one for each world there ever was in this program, for what is remembered about it elsewhere.
	uint64_t Number() const { return m_Number; }
	// Another world with the same entities, ids, components and links. Handles of entities are not the same in it.
	std::unique_ptr<World> Copy() const;
	// Everything in here goes, and the entities of the other world come in its place, with their ids and components.
	void TakeOver(const World& other);

	// --- entities ---
	// Without a parent it is a root. `index` is its place among its siblings. Without an id it gets a new one.
	Entity Create(std::string name, Entity parent = Entity::None, size_t index = AtEnd, EntityId id = {});
	void Destroy(Entity entity); // With everything below it.
	// Copies an entity of another world, or of this one, with everything below it, and returns the first of them.
	// `idOf` gives each the id it has here. References among what is copied lead to the copies.
	Entity CopyFrom(const World& from, Entity entity, Entity parent, const std::function<EntityId(EntityId id)>& idOf);
	bool IsAlive(Entity entity) const { return m_Nodes.contains(entity); }
	size_t Count() const { return m_Ids.size(); }
	// Counts how often an entity was created, destroyed or moved in the tree, or got or lost a component. What is in
	// the components does not count.
	uint64_t Revision() const { return m_Revision; }
	// To which entities that happened since then, some more than once; those that were destroyed are not alive any
	// more. Nothing if it is too long ago: then it may be any of them. Good until the next change.
	std::optional<std::span<const Entity>> ChangedSince(uint64_t revision) const;

	EntityId IdOf(Entity entity) const { return Get(entity).Id; }
	Entity Find(EntityId id) const; // None if there is none.
	const std::string& NameOf(Entity entity) const { return Get(entity).Name; }
	void SetName(Entity entity, std::string name) { Get(entity).Name = std::move(name); }

	// --- the tree ---
	Entity ParentOf(Entity entity) const { return Get(entity).Parent; }
	// In the order of the outliner. Entity::None: the roots.
	const std::vector<Entity>& ChildrenOf(Entity entity) const
	{
		return entity == Entity::None ? m_Roots : Get(entity).Children;
	}
	size_t IndexOf(Entity entity) const;                 // Among its siblings.
	bool IsInside(Entity entity, Entity ancestor) const; // Also true for the same.
	// `index` counts after it was taken out of its old place. The parent must not be inside the entity.
	void SetParent(Entity entity, Entity parent, size_t index = AtEnd);
	// The entity and everything below it, parents first, in the order of the outliner. None: the whole world.
	std::vector<Entity> InOrder(Entity from = Entity::None) const;
	struct OutlineEntry
	{
		Entity At = Entity::None;
		uint32_t Depth = 0; // How many entities are above it.
	};
	// The whole world in the same order. Remembered until the tree changes, for what goes through it in every picture.
	// Good until then, and not to be asked for from several threads at once.
	const std::vector<OutlineEntry>& Outline() const;

	// --- components, by C++ type ---
	// The type has to be registered. A component stays where it is until it or another of its type is removed.
	// A const world gives out const components: who may only look, such as a panel of the editor, cannot change them.
	template <class T>
	T& Add(Entity entity, T value = {})
	{
		T& component = *static_cast<T*>(Add(entity, TypeFor<T>()));
		component = std::move(value);
		return component;
	}
	template <class T>
	T* TryGet(Entity entity)
	{
		return static_cast<T*>(TryGet(entity, TypeFor<T>()));
	}
	template <class T>
	const T* TryGet(Entity entity) const
	{
		return static_cast<const T*>(TryGet(entity, TypeFor<T>()));
	}
	template <class T>
	bool Has(Entity entity) const
	{
		return TryGet<T>(entity) != nullptr;
	}
	template <class T>
	bool HasAny() const // Whether any entity has one.
	{
		const ComponentPool* pool = PoolOf(TypeFor<T>());
		return pool && pool->Count() > 0;
	}
	template <class T>
	void Remove(Entity entity)
	{
		Remove(entity, TypeFor<T>());
	}
	// Looks for one type of component on many entities, in a fraction of the time that asking the world each time
	// takes. Good until a component is added of which there were none.
	template <class T>
	class Lookup
	{
	public:
		explicit Lookup(const World& world)
			: m_Pool(world.PoolOf(world.TypeFor<T>()))
		{
			if (m_Pool && m_Pool->Count() == 0)
				m_Pool = nullptr;
		}
		const T* TryGet(Entity entity) const
		{
			return m_Pool ? static_cast<const T*>(m_Pool->TryGet(entity)) : nullptr;
		}

	private:
		const ComponentPool* m_Pool;
	};
	// Calls run(entity, first&, rest&...) for every entity that has all of them. It may add components and
	// remove those of the entity it was called with, but not of others, and it must not destroy entities.
	template <class First, class... Rest, class Run>
	void Each(Run&& run)
	{
		EachOf<First, Rest...>(run);
	}
	template <class First, class... Rest, class Run>
	void Each(Run&& run) const
	{
		EachOf<First, Rest...>(
			[&](Entity entity, const First& first, const Rest&... rest) { run(entity, first, rest...); });
	}

	// --- components, by registered type ---
	void* Add(Entity entity, const ComponentType& type); // With default values.
	void* TryGet(Entity entity, const ComponentType& type) { return Locate(entity, type); }
	const void* TryGet(Entity entity, const ComponentType& type) const { return Locate(entity, type); }
	void Remove(Entity entity, const ComponentType& type);
	// As Each.
	void EachOfType(const ComponentType& type, const std::function<void(Entity entity, void* component)>& run);

	// --- components, as they are written; kept ones included ---
	std::vector<std::string> ComponentsOf(Entity entity) const; // Sorted.
	std::optional<ComponentData> Read(Entity entity, std::string_view name) const;
	// Adds or replaces it. One that cannot be understood is kept, and the error says why.
	Result<void> Write(Entity entity, const std::string& name, const ComponentData& data);
	bool Remove(Entity entity, std::string_view name); // False if it has none.
	std::span<const KeptComponent> KeptOf(Entity entity) const { return Get(entity).Kept; }

	// --- copies of prefabs: Prefab.h makes them and tells what belongs to one ---
	// Of the first entity of a copy. Null: it is no such one, though it may be a part of one.
	const PrefabLink* LinkOf(Entity entity) const;
	const std::unordered_map<Entity, std::shared_ptr<const PrefabLink>>& Links() const { return m_Links; }
	void SetLink(Entity entity, std::shared_ptr<const PrefabLink> link); // Null: from now on it is an ordinary one.
	// All are ordinary entities from now on. In a game nothing follows its prefab any more.
	void ForgetLinks() { m_Links.clear(); }

	// Before a type is taken out of the registry: turns all its components into kept ones.
	void KeepAll(const ComponentType& type, const std::string& reason);
	// After types were added: reads what was kept of them. The problems name the entities where that fails.
	std::vector<Error> ReadKept();

private:
	struct Node
	{
		EntityId Id;
		std::string Name;
		Entity Parent = Entity::None;
		std::vector<Entity> Children;
		std::vector<KeptComponent> Kept;
	};

	const Node& Get(Entity entity) const
	{
		assert(IsAlive(entity));
		return m_Nodes.get(entity);
	}
	Node& Get(Entity entity)
	{
		assert(IsAlive(entity));
		return m_Nodes.get(entity);
	}
	void NoteChange(Entity entity);
	void CopyComponents(const World& other, Entity from, Entity to, const std::vector<const ComponentType*>& types);
	std::vector<Entity>& SiblingsUnder(Entity parent) // To change them.
	{
		m_IsOutlineOld = true;
		return parent == Entity::None ? m_Roots : Get(parent).Children;
	}
	template <class T>
	const ComponentType& TypeFor() const
	{
		const ComponentType* type = m_Registry.Find<T>();
		assert(type && "this component type was never registered");
		return *type;
	}
	const ComponentPool* PoolOf(const ComponentType& type) const
	{
		return type.Index < m_Pools.size() ? m_Pools[type.Index].get() : nullptr;
	}
	void* Locate(Entity entity, const ComponentType& type) const
	{
		assert(IsAlive(entity));
		const ComponentPool* pool = PoolOf(type);
		return pool ? pool->TryGet(entity) : nullptr;
	}
	template <class First, class... Rest, class Run>
	void EachOf(Run&& run) const
	{
		const ComponentPool* first = PoolOf(TypeFor<First>());
		const std::array<const ComponentPool*, sizeof...(Rest)> rest = {PoolOf(TypeFor<Rest>())...};
		if (!first)
			return;
		for (size_t i = first->Count(); i-- > 0;)
			RunOn<First, Rest...>(run, first->EntityAt(i), first->At(i), rest, std::index_sequence_for<Rest...>());
	}
	template <class First, class... Rest, class Run, size_t... I>
	static void RunOn(Run& run, Entity entity, void* first,
		const std::array<const ComponentPool*, sizeof...(Rest)>& pools, std::index_sequence<I...>)
	{
		const std::array<void*, sizeof...(Rest)> rest = {(pools[I] ? pools[I]->TryGet(entity) : nullptr)...};
		if ((rest[I] && ...))
			run(entity, *static_cast<First*>(first), *static_cast<Rest*>(rest[I])...);
	}

	const ComponentRegistry& m_Registry;
	entt::basic_storage<Entity, Entity> m_Entities; // Gives out the handles.
	entt::basic_storage<Node, Entity> m_Nodes;
	std::unordered_map<EntityId, Entity> m_Ids;
	std::unordered_map<Entity, std::shared_ptr<const PrefabLink>> m_Links;
	std::vector<Entity> m_Roots;
	mutable std::vector<OutlineEntry> m_Outline;
	mutable bool m_IsOutlineOld = true;
	uint64_t m_Revision = 0;
	uint64_t m_Number = 0;
	std::vector<Entity> m_Changed;                       // In the last of the changes that m_Revision counts.
	std::vector<std::unique_ptr<ComponentPool>> m_Pools; // By ComponentType::Index; empty until the first is added.
};

} // namespace Engine
