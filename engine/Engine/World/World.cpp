#include "Engine/World/World.h"

#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <atomic>
#include <format>

namespace Engine
{

World::World(const ComponentRegistry& registry)
	: m_Registry(registry)
{
	static std::atomic<uint64_t> last = 0;
	m_Number = ++last;
}

World::~World() = default;

std::unique_ptr<World> World::Copy() const
{
	auto copy = std::make_unique<World>(m_Registry);
	copy->TakeOver(*this);
	return copy;
}

void World::TakeOver(const World& other)
{
	assert(&other != this && &other.m_Registry == &m_Registry);
	while (!m_Roots.empty())
		Destroy(m_Roots.back());
	std::unordered_map<Entity, Entity> copies = {{Entity::None, Entity::None}};
	const std::vector<const ComponentType*> types = m_Registry.All();
	for (const Entity entity : other.InOrder())
	{
		const Entity to = Create(other.NameOf(entity), copies.at(other.ParentOf(entity)), AtEnd, other.IdOf(entity));
		copies[entity] = to;
		CopyComponents(other, entity, to, types);
		if (const auto link = other.m_Links.find(entity); link != other.m_Links.end())
			m_Links[to] = link->second;
	}
}

void World::CopyComponents(const World& other, Entity from, Entity to, const std::vector<const ComponentType*>& types)
{
	Get(to).Kept = std::vector(other.Get(from).Kept);
	for (const ComponentType* type : types)
		if (const void* component = other.TryGet(from, *type))
		{
			AnyValue value(type->Description, component);
			type->Description.MoveAssign(Add(to, *type), value.Data());
		}
}

Entity World::CopyFrom(
	const World& from, Entity entity, Entity parent, const std::function<EntityId(EntityId id)>& idOf)
{
	assert(&from.m_Registry == &m_Registry);
	std::unordered_map<Entity, Entity> copies;
	std::unordered_map<EntityId, EntityId> ids;
	std::vector<Entity> made;
	const std::vector<const ComponentType*> types = m_Registry.All();
	for (const Entity original : from.InOrder(entity))
	{
		const EntityId id = from.IdOf(original);
		const Entity above = original == entity ? parent : copies.at(from.ParentOf(original));
		const Entity copy = Create(std::string(from.NameOf(original)), above, AtEnd, idOf(id));
		copies[original] = copy;
		ids[id] = IdOf(copy);
		made.push_back(copy);
		CopyComponents(from, original, copy, types);
	}
	for (const ComponentType* type : types)
	{
		if (!CanNameEntities(type->Description))
			continue;
		for (const Entity copy : made)
			if (void* component = TryGet(copy, *type))
				ForEachEntityId(type->Description, component,
					[&](EntityId& id)
					{
						if (const auto found = ids.find(id); found != ids.end())
							id = found->second;
					});
	}
	return made.front();
}

Entity World::Create(std::string name, Entity parent, size_t index, EntityId id)
{
	if (!id)
		id = EntityId::Make();
	assert(!m_Ids.contains(id));
	const Entity entity = m_Entities.generate();
	m_Nodes.emplace(entity, Node{id, std::move(name), parent, {}, {}});
	m_Ids[id] = entity;
	std::vector<Entity>& siblings = SiblingsUnder(parent);
	siblings.insert(siblings.begin() + std::min(index, siblings.size()), entity);
	NoteChange(entity);
	return entity;
}

void World::Destroy(Entity entity)
{
	std::erase(SiblingsUnder(ParentOf(entity)), entity);
	const std::vector<Entity> all = InOrder(entity);
	for (auto it = all.rbegin(); it != all.rend(); ++it)
	{
		for (const auto& pool : m_Pools)
			if (pool && pool->Has(*it))
				pool->Remove(*it);
		m_Ids.erase(IdOf(*it));
		m_Links.erase(*it);
		m_Nodes.erase(*it);
		m_Entities.erase(*it);
		NoteChange(*it);
	}
}

Entity World::Find(EntityId id) const
{
	const auto found = m_Ids.find(id);
	return found == m_Ids.end() ? Entity::None : found->second;
}

size_t World::IndexOf(Entity entity) const
{
	const std::vector<Entity>& siblings = ChildrenOf(ParentOf(entity));
	return std::ranges::find(siblings, entity) - siblings.begin();
}

bool World::IsInside(Entity entity, Entity ancestor) const
{
	for (Entity at = entity; at != Entity::None; at = ParentOf(at))
		if (at == ancestor)
			return true;
	return false;
}

void World::SetParent(Entity entity, Entity parent, size_t index)
{
	assert(parent == Entity::None || !IsInside(parent, entity));
	std::erase(SiblingsUnder(ParentOf(entity)), entity);
	std::vector<Entity>& siblings = SiblingsUnder(parent);
	siblings.insert(siblings.begin() + std::min(index, siblings.size()), entity);
	Get(entity).Parent = parent;
	NoteChange(entity);
}

void World::NoteChange(Entity entity)
{
	constexpr size_t Most = 8192;
	if (m_Changed.size() == Most)
		m_Changed.erase(m_Changed.begin(), m_Changed.begin() + Most / 2);
	m_Changed.push_back(entity);
	m_Revision++;
}

std::optional<std::span<const Entity>> World::ChangedSince(uint64_t revision) const
{
	if (revision > m_Revision || m_Revision - revision > m_Changed.size())
		return std::nullopt;
	return std::span(m_Changed).last(static_cast<size_t>(m_Revision - revision));
}

std::vector<Entity> World::InOrder(Entity from) const
{
	std::vector<Entity> out;
	// Not recursive: a tree from a file may be deeper than the stack.
	std::vector<Entity> open;
	const auto push = [&](const std::vector<Entity>& entities)
	{ open.insert(open.end(), entities.rbegin(), entities.rend()); };
	if (from == Entity::None)
		push(m_Roots);
	else
		open.push_back(from);
	while (!open.empty())
	{
		out.push_back(open.back());
		open.pop_back();
		push(ChildrenOf(out.back()));
	}
	return out;
}

const std::vector<World::OutlineEntry>& World::Outline() const
{
	if (!m_IsOutlineOld)
		return m_Outline;
	m_Outline.clear();
	std::vector<OutlineEntry> open;
	const auto push = [&](const std::vector<Entity>& entities, uint32_t depth)
	{
		for (auto it = entities.rbegin(); it != entities.rend(); ++it)
			open.push_back({*it, depth});
	};
	push(m_Roots, 0);
	while (!open.empty())
	{
		const OutlineEntry next = open.back();
		open.pop_back();
		m_Outline.push_back(next);
		push(ChildrenOf(next.At), next.Depth + 1);
	}
	m_IsOutlineOld = false;
	return m_Outline;
}

void* World::Add(Entity entity, const ComponentType& type)
{
	assert(IsAlive(entity));
	if (type.Index >= m_Pools.size())
		m_Pools.resize(type.Index + 1);
	std::unique_ptr<ComponentPool>& pool = m_Pools[type.Index];
	if (!pool)
		pool = std::make_unique<ComponentPool>(type.Description);
	NoteChange(entity);
	return pool->Add(entity);
}

void World::Remove(Entity entity, const ComponentType& type)
{
	assert(TryGet(entity, type));
	m_Pools[type.Index]->Remove(entity);
	NoteChange(entity);
}

std::vector<std::string> World::ComponentsOf(Entity entity) const
{
	std::vector<std::string> names;
	for (const ComponentType* type : m_Registry.All())
		if (TryGet(entity, *type))
			names.push_back(type->Name);
	for (const KeptComponent& kept : KeptOf(entity))
		names.push_back(kept.Name);
	std::ranges::sort(names);
	return names;
}

std::optional<ComponentData> World::Read(Entity entity, std::string_view name) const
{
	if (const ComponentType* type = m_Registry.Find(name))
		if (const void* component = TryGet(entity, *type))
			return ComponentData{type->Description.Version, ToJson(type->Description, component)};
	const auto kept = std::ranges::find(KeptOf(entity), m_Registry.NameNow(name), &KeptComponent::Name);
	return kept == KeptOf(entity).end() ? std::nullopt : std::optional(kept->Data);
}

Result<void> World::Write(Entity entity, const std::string& name, const ComponentData& data)
{
	Error problem;
	if (const ComponentType* type = m_Registry.Find(name))
	{
		AnyValue value(type->Description);
		const Result<void> good =
			FromVersionedJson(type->Description, value.Data(), data.Version, data.Fields, type->Name);
		if (good)
		{
			std::erase_if(Get(entity).Kept,
				[&](const KeptComponent& kept) { return kept.Name == name || kept.Name == type->Name; });
			void* component = TryGet(entity, *type);
			type->Description.MoveAssign(component ? component : Add(entity, *type), value.Data());
			return {};
		}
		problem = good.GetError();
	}
	else
		problem = data.Fields.ErrorHere(m_Registry.DescribeUnknown(name));
	Remove(entity, name);
	Get(entity).Kept.push_back({m_Registry.NameNow(name), data, problem.Message});
	return problem;
}

bool World::Remove(Entity entity, std::string_view name)
{
	if (const ComponentType* type = m_Registry.Find(name))
		if (TryGet(entity, *type))
		{
			Remove(entity, *type);
			return true;
		}
	return std::erase_if(Get(entity).Kept, [&, now = m_Registry.NameNow(name)](const KeptComponent& kept)
			   { return kept.Name == name || kept.Name == now; }) > 0;
}

const PrefabLink* World::LinkOf(Entity entity) const
{
	assert(IsAlive(entity));
	const auto found = m_Links.find(entity);
	return found == m_Links.end() ? nullptr : found->second.get();
}

void World::SetLink(Entity entity, std::shared_ptr<const PrefabLink> link)
{
	assert(IsAlive(entity));
	if (link)
		m_Links[entity] = std::move(link);
	else
		m_Links.erase(entity);
}

void World::EachOfType(const ComponentType& type, const std::function<void(Entity, void*)>& run)
{
	if (const ComponentPool* pool = PoolOf(type))
		for (size_t i = pool->Count(); i-- > 0;)
			run(pool->EntityAt(i), pool->At(i));
}

void World::KeepAll(const ComponentType& type, const std::string& reason)
{
	const ComponentPool* pool = PoolOf(type);
	if (!pool)
		return;
	for (size_t i = 0; i < pool->Count(); i++)
		Get(pool->EntityAt(i))
			.Kept.push_back({type.Name, {type.Description.Version, ToJson(type.Description, pool->At(i))}, reason});
	m_Pools[type.Index].reset();
	m_Changed.clear(); // Many at once.
	m_Revision++;
}

std::vector<Error> World::ReadKept()
{
	std::vector<Error> problems;
	for (const Entity entity : InOrder())
	{
		const std::vector<KeptComponent> kept = Get(entity).Kept;
		for (const KeptComponent& component : kept)
			if (m_Registry.Find(component.Name))
				if (const Result<void> good = Write(entity, component.Name, component.Data); !good)
				{
					Error problem = good.GetError();
					problem.Message = std::format("{}: {}", NameOf(entity), problem.Message);
					problems.push_back(std::move(problem));
				}
	}
	return problems;
}

} // namespace Engine
