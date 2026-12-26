#include "Editor/Commands/EditContext.h"

#include "Engine/Animation/Animation.h"
#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Assets/Material.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Text.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/SpriteComponents.h"

#include <algorithm>
#include <format>
#include <unordered_set>

namespace Engine::Editor
{

Result<Entity> EditContext::Find(EntityId id) const
{
	const Entity entity = m_World.Find(id);
	if (entity == Entity::None)
		return Error{
			id ? std::format("there is no entity with the id {}", id.ToText()) : "an entity is needed, not null"};
	return entity;
}

Result<std::vector<Entity>> EditContext::FindTopmost(const std::vector<EntityId>& ids) const
{
	std::unordered_set<Entity> chosen;
	for (const EntityId id : ids)
	{
		const Result<Entity> entity = Find(id);
		if (!entity)
			return entity.GetError();
		chosen.insert(*entity);
	}
	std::vector<Entity> topmost;
	for (const Entity entity : m_World.InOrder())
	{
		if (!chosen.contains(entity))
			continue;
		bool isInside = false;
		for (Entity at = m_World.ParentOf(entity); at != Entity::None && !isInside; at = m_World.ParentOf(at))
			isInside = chosen.contains(at);
		if (!isInside)
			topmost.push_back(entity);
	}
	return topmost;
}

EntityPlace EditContext::PlaceOf(Entity entity) const
{
	const Entity parent = m_World.ParentOf(entity);
	return {parent == Entity::None ? EntityId() : m_World.IdOf(parent), m_World.IndexOf(entity)};
}

size_t EditContext::BehindParts(Entity parent, size_t index) const
{
	return std::max(index, CountPartsBelow(m_World, parent));
}

void EditContext::Record(Entity entity, const std::string& component, std::optional<ComponentData> before)
{
	m_Changes.Add(ComponentChanged{m_World.IdOf(entity), m_World.Registry().NameNow(component), std::move(before),
		m_World.Read(entity, component)});
}

Error EditContext::NoSuchComponent(Entity entity, const std::string& component) const
{
	if (!m_World.Registry().Find(component))
		return Error{m_World.Registry().DescribeUnknown(component)};
	const std::vector<std::string> names = m_World.ComponentsOf(entity);
	return Error{std::format("\"{}\" has no {}. It has {}", m_World.NameOf(entity), component,
		names.empty() ? "no components" : JoinWords(names))};
}

static Result<void> CheckName(const std::string& name)
{
	if (name.empty())
		return Error{"an entity needs a name"};
	if (std::ranges::any_of(name, [](char c) { return static_cast<unsigned char>(c) < 0x20; }))
		return Error{"an entity's name is one line of text"};
	return {};
}

Result<Entity> EditContext::Create(const std::string& name, Entity parent, size_t index)
{
	if (const Result<void> good = CheckName(name); !good)
		return good.GetError();
	const Entity entity = m_World.Create(name, parent, BehindParts(parent, index));
	m_Changes.Add(EntityCreated{m_World.IdOf(entity), name, PlaceOf(entity)});
	return entity;
}

void EditContext::Delete(Entity entity)
{
	const std::vector<Entity> all = m_World.InOrder(entity);
	for (auto it = all.rbegin(); it != all.rend(); ++it)
	{
		const Entity copy = FindCopy(m_World, *it);
		if (copy != Entity::None && copy != *it && m_World.IsInside(copy, entity))
			continue; // It goes with the whole copy.
		if (copy == *it)
			m_Changes.Add(CopyChanged{m_World.IdOf(copy), DescribeCopy(m_World, copy), {}});
		else
			for (const std::string& name : m_World.ComponentsOf(*it))
				static_cast<void>(RemoveComponent(*it, name));
		m_Changes.Add(EntityDeleted{m_World.IdOf(*it), m_World.NameOf(*it), PlaceOf(*it)});
		m_World.Destroy(*it);
	}
}

Result<void> EditContext::Rename(Entity entity, const std::string& name)
{
	if (const Result<void> good = CheckName(name); !good)
		return good;
	m_Changes.Add(EntityRenamed{m_World.IdOf(entity), m_World.NameOf(entity), name});
	m_World.SetName(entity, name);
	return {};
}

Result<void> EditContext::Move(Entity entity, Entity parent, size_t index)
{
	if (parent != Entity::None && m_World.IsInside(parent, entity))
		return Error{parent == entity ? std::format("\"{}\" cannot be its own parent", m_World.NameOf(entity))
									  : std::format("\"{}\" cannot go into \"{}\", which is inside it",
											m_World.NameOf(entity), m_World.NameOf(parent))};
	if (const Entity copy = FindCopy(m_World, entity); copy != Entity::None && copy != entity)
		return Error{std::format("\"{}\" is a part of \"{}\", a copy of a prefab, and stays where the prefab has it. "
								 "Prefab.Unpack makes ordinary entities of them, and Scene.Open opens the prefab",
			m_World.NameOf(entity), m_World.NameOf(copy))};
	const EntityPlace before = PlaceOf(entity);
	m_World.SetParent(entity, parent, BehindParts(parent, index));
	m_Changes.Add(EntityMoved{m_World.IdOf(entity), before, PlaceOf(entity)});
	return {};
}

Result<void> EditContext::AddComponent(Entity entity, const std::string& name, const Json& fields)
{
	const ComponentType* type = m_World.Registry().Find(name);
	if (!type)
		return Error{m_World.Registry().DescribeUnknown(name)};
	if (m_World.Read(entity, name))
		return Error{std::format("\"{}\" already has a {}", m_World.NameOf(entity), name)};
	// Tried on a value of its own first, because the world would keep what it cannot read.
	AnyValue value(type->Description);
	if (const Result<void> good = FromJson(type->Description, value.Data(), fields, name); !good)
		return good;
	if (const Result<void> good = CheckReferences(type->Description, nullptr, value.Data(), name); !good)
		return good;
	type->Description.MoveAssign(m_World.Add(entity, *type), value.Data());
	Record(entity, name, {});
	return {};
}

Result<void> EditContext::SetComponent(Entity entity, const ComponentType& type, const void* value)
{
	AnyValue checked(type.Description);
	if (const Result<void> good =
			FromJson(type.Description, checked.Data(), ToJson(type.Description, value), type.Name);
		!good)
		return good;
	const std::optional<ComponentData> before = m_World.Read(entity, type.Name);
	void* component = m_World.TryGet(entity, type);
	if (const Result<void> good = CheckReferences(type.Description, component, checked.Data(), type.Name); !good)
		return good;
	type.Description.MoveAssign(component ? component : m_World.Add(entity, type), checked.Data());
	Record(entity, type.Name, before);
	return {};
}

Result<size_t> EditContext::PutTiles(Entity entity, std::span<const std::pair<ivec2, int>> tiles)
{
	TileMap* map = m_World.TryGet<TileMap>(entity);
	if (!map)
		return NoSuchComponent(entity, "TileMap");
	std::vector<TileChange> cells;
	cells.reserve(tiles.size());
	for (const auto& [cell, tile] : tiles)
	{
		if (std::min(cell.x, cell.y) < -Tile::FarthestCell || std::max(cell.x, cell.y) >= Tile::FarthestCell)
			return Error{std::format("the cell {}, {} is too far away: a map reaches {} cells to each side", cell.x,
				cell.y, Tile::FarthestCell)};
		cells.push_back({cell, Tile::Nothing, tile});
	}
	const auto place = [](const TileChange& change) { return std::pair(change.Cell.y, change.Cell.x); };
	std::ranges::stable_sort(cells, {}, place);
	size_t count = 0;
	for (size_t i = 0; i < cells.size(); i++)
		if (i + 1 == cells.size() || cells[i].Cell != cells[i + 1].Cell)
			cells[count++] = cells[i];
	cells.resize(count);
	for (TileChange& change : cells)
		change.Before = map->At(change.Cell);
	std::erase_if(cells, [](const TileChange& change) { return change.Before == change.After; });
	count = cells.size();
	if (count == 0)
		return count;
	for (const TileChange& change : cells)
		map->Put(change.Cell, change.After);
	map->DropEmpty();
	m_Changes.Add(TilesChanged{m_World.IdOf(entity), std::move(cells)});
	return count;
}

void EditContext::SetMesh(Entity entity, EditMesh mesh)
{
	EditableMesh* component = m_World.TryGet<EditableMesh>(entity);
	if (!component)
	{
		SetComponent(entity, EditableMesh{std::move(mesh)});
		return;
	}
	const Shared<EditMesh> before = std::exchange(component->Content, std::move(mesh));
	m_Changes.Add(MeshChanged{m_World.IdOf(entity), before, component->Content});
}

Result<void> EditContext::RemoveComponent(Entity entity, const std::string& name)
{
	const std::optional<ComponentData> before = m_World.Read(entity, name);
	if (!before)
		return NoSuchComponent(entity, name);
	m_World.Remove(entity, name);
	Record(entity, name, before);
	return {};
}

Result<void> EditContext::SetFields(Entity entity, const std::string& component, const Json& values)
{
	const ComponentType* type = m_World.Registry().Find(component);
	void* target = type ? m_World.TryGet(entity, *type) : nullptr;
	if (!target)
	{
		const auto& kept = m_World.KeptOf(entity);
		const auto found = std::ranges::find(kept, component, &KeptComponent::Name);
		if (found != kept.end())
			return Error{std::format("{} of \"{}\" cannot be changed, because it could not be read: {}", component,
				m_World.NameOf(entity), found->Reason)};
		return NoSuchComponent(entity, component);
	}
	// On a copy, so that a value that is refused leaves the component as it was.
	const Type& description = type->Description;
	AnyValue changed(description, target);
	if (const Result<void> good = Engine::SetFields(description, changed.Data(), values, component); !good)
		return good;
	if (AreEqual(description, target, changed.Data()))
		return {};
	if (const Result<void> good = CheckReferences(description, target, changed.Data(), component); !good)
		return good;
	std::optional<ComponentData> before = m_World.Read(entity, component);
	description.MoveAssign(target, changed.Data());
	Record(entity, component, std::move(before));
	return {};
}

// "Crate" gives "Crate 2", "Crate 2" gives "Crate 3", the first that no sibling has.
static std::string NextName(const World& world, Entity entity)
{
	const std::string& name = world.NameOf(entity);
	size_t digits = name.size();
	while (digits > 0 && name[digits - 1] >= '0' && name[digits - 1] <= '9')
		digits--;
	const bool isNumbered = digits > 1 && digits < name.size() && name.size() - digits < 9 && name[digits - 1] == ' ';
	const std::string base = isNumbered ? name.substr(0, digits - 1) : name;
	std::unordered_set<std::string> taken;
	for (const Entity sibling : world.ChildrenOf(world.ParentOf(entity)))
		taken.insert(world.NameOf(sibling));
	for (int number = isNumbered ? std::stoi(name.substr(digits)) + 1 : 2;; number++)
		if (std::string next = std::format("{} {}", base, number); !taken.contains(next))
			return next;
}

// What an entity is a copy of, or was if it stood here alone: a part of a copy may be one of another prefab.
static std::optional<PrefabLink> LinkOfAnother(const World& world, Entity original)
{
	const Entity copy = FindCopy(world, original);
	if (copy == Entity::None)
		return {};
	return copy == original ? DescribeCopy(world, copy) : DescribeInner(world, copy, original);
}

Result<std::vector<Entity>> EditContext::Duplicate(const std::vector<Entity>& entities)
{
	std::vector<Entity> originals, parts, tops;
	std::unordered_map<Entity, Entity> copies;
	std::unordered_map<EntityId, EntityId> ids;
	const auto note = [&](Entity original, Entity copy)
	{
		copies[original] = copy;
		ids[m_World.IdOf(original)] = m_World.IdOf(copy);
	};
	for (const Entity entity : entities)
		for (const Entity original : m_World.InOrder(entity))
		{
			if (copies.contains(original))
				continue; // It came with a copy of a prefab.
			const bool isTop = original == entity;
			const Entity parent = isTop ? m_World.ParentOf(entity) : copies.at(m_World.ParentOf(original));
			const std::string name = isTop ? NextName(m_World, entity) : m_World.NameOf(original);
			const size_t index = isTop ? m_World.IndexOf(entity) + 1 : World::AtEnd;
			const Entity copy = m_World.Create(name, parent, BehindParts(parent, index));
			m_Changes.Add(EntityCreated{m_World.IdOf(copy), name, PlaceOf(copy)});
			note(original, copy);
			if (isTop)
				tops.push_back(copy);
			std::optional<PrefabLink> link = LinkOfAnother(m_World, original);
			if (!link)
			{
				originals.push_back(original);
				continue;
			}
			const EntityId key = std::exchange(link->Key, m_World.IdOf(copy));
			if (const Result<std::vector<Error>> made = SetCopy(copy, link); !made)
				return made.GetError();
			parts.push_back(copy);
			for (const Entity part : m_World.InOrder(copy))
			{
				const EntityId id = m_World.IdOf(part);
				const Entity from = m_World.Find({id.Value ^ link->Key.Value ^ key.Value});
				if (part == copy || from == Entity::None)
					continue;
				note(from, part);
				parts.push_back(part);
			}
		}
	const auto leadToCopies = [&](const ComponentType& type, Entity copy)
	{
		bool isAny = false;
		if (void* component = m_World.TryGet(copy, type); component && CanNameEntities(type.Description))
			ForEachEntityId(type.Description, component,
				[&](EntityId& id)
				{
					if (const auto found = ids.find(id); found != ids.end())
					{
						id = found->second;
						isAny = true;
					}
				});
		return isAny;
	};
	for (const Entity original : originals)
		for (const std::string& name : m_World.ComponentsOf(original))
		{
			const Entity copy = copies.at(original);
			// The copy of a kept component is kept as well, with the ids in it as they are: nobody knows where they
			// are.
			static_cast<void>(m_World.Write(copy, name, *m_World.Read(original, name)));
			if (const ComponentType* type = m_World.Registry().Find(name))
				leadToCopies(*type, copy);
			Record(copy, name, {});
		}
	for (const Entity part : parts) // Those among each other are right already.
		for (const ComponentType* type : m_World.Registry().All())
			if (std::optional<ComponentData> before = CanNameEntities(type->Description)
														  ? m_World.Read(part, type->Name)
														  : std::optional<ComponentData>();
				before && leadToCopies(*type, part))
				Record(part, type->Name, std::move(before));
	return tops;
}

Result<std::vector<Error>> EditContext::SetCopy(Entity root, const std::optional<PrefabLink>& link)
{
	const auto describe = [&]
	{ return m_World.LinkOf(root) ? DescribeCopy(m_World, root) : std::optional<PrefabLink>(); };
	std::optional<PrefabLink> before = describe();
	std::vector<Error> problems;
	if (link)
	{
		const Result<std::shared_ptr<const PrefabContent>> content = m_Prefabs.Get(link->Prefab);
		Result<std::vector<Error>> made = MakeCopy(m_World, root, *link, m_Prefabs.GetLatest(link->Prefab));
		if (!made)
			return made;
		problems = made.Take();
		if (!content)
			problems.push_back(content.GetError());
	}
	else
		m_World.SetLink(root, nullptr);
	m_Changes.Add(CopyChanged{m_World.IdOf(root), std::move(before), describe()});
	return problems;
}

Result<void> EditContext::SetProject(const Json& values)
{
	if (!m_Project)
		return Error{std::string(NoProjectIsOpen)};
	Json before = ToJson(*m_Project);
	if (const Result<void> good = Engine::SetFields(TypeOf<ProjectSettings>(), m_Project, values, "Project"); !good)
		return good;
	m_Changes.Add(ProjectChanged{std::move(before), ToJson(*m_Project)});
	return {};
}

Result<void> EditContext::CheckReferences(
	const Type& type, const void* before, const void* after, const std::string& name) const
{
	std::unordered_set<AssetId> known;
	if (before)
		static_cast<void>(CheckAssets(
			type, before,
			[&](AssetId id, const std::string&) -> Result<void>
			{
				known.insert(id);
				return {};
			},
			name));
	return CheckAssets(
		type, after,
		[&](AssetId id, const std::string& kind) -> Result<void>
		{
			const Result<const AssetEntry*> found = m_Assets.Expect(id, kind);
			return found || known.contains(id) ? Result<void>() : found.GetError();
		},
		name);
}

Result<void> EditContext::SetAsset(AssetId id, const Json& values)
{
	if (const AssetEntry* entry = m_Assets.Find(id); entry && entry->Kind == Prefab::s_AssetKind)
		return Error{
			std::format("the prefab '{}' is changed by opening it with Scene.Open, or by changing a copy of it "
						"and Prefab.Apply",
				entry->Name)};
	return ChangeAsset(id, {}, [&](const Type& type, void* content)
		{ return Engine::SetFields(type, content, values, m_Assets.Find(id)->Kind); });
}

Result<void> EditContext::ChangeAsset(
	AssetId id, std::string_view kind, const std::function<Result<void>(const Type& type, void* content)>& change)
{
	if (!kind.empty())
		if (const Result<const AssetEntry*> found = m_Assets.Expect(id, kind); !found)
			return found.GetError();
	const AssetEntry* entry = m_Assets.Find(id);
	if (!entry)
		return Error{std::format("there is no asset {}. Asset.List lists those there are", id.ToText())};
	const Type* type = m_Assets.EditableTypeOf(id);
	const bool isMadeHere = std::ranges::any_of(m_Assets.Importers(),
		[&](const AssetImporter& importer) { return importer.Content && importer.Kind == entry->Kind; });
	if (!type && isMadeHere)
		return Error{std::format("the {} '{}' {}. Asset.Create makes one that can be changed, also as a copy of it",
			entry->Kind, entry->Name,
			entry->Whole               ? "is a part of " + entry->Path + " and changes with that file only"
			: !entry->Provider.empty() ? "comes from " + entry->Provider + ", outside of the project"
									   : "belongs to the engine")};
	if (!type && !entry->Provider.empty())
		return Error{std::format(
			"'{}' comes from {}, outside of the project, and nothing can be set of it", entry->Name, entry->Provider)};
	if (!type)
		return Error{std::format("'{}' is a part of {}, and nothing can be set of it", entry->Name, entry->Path)};
	const Result<AnyValue> before = m_Assets.ReadValues(id);
	if (!before)
		return before.GetError();
	AnyValue after(*type, before->Data());
	if (const Result<void> good = change(*type, after.Data()); !good)
		return good;
	if (AreEqual(*type, before->Data(), after.Data()))
		return {};
	const auto isLocked = [](const AnyValue& clip)
	{ return static_cast<const AnimationCurves*>(clip.Data())->IsLocked; };
	if (entry->Kind == Animation::s_AssetKind && isLocked(*before) && isLocked(after))
		return Error{std::format("{} is locked. Asset.Set with {{\"IsLocked\": false}} unlocks it", entry->Name)};
	if (const Result<void> good = CheckReferences(*type, before->Data(), after.Data(), entry->Kind); !good)
		return good;
	if (const Result<void> good = m_Assets.WriteValues(id, after); !good)
		return good;
	m_Changes.Add(AssetChanged{id, ToJson(*type, before->Data()), ToJson(*type, after.Data())});
	if (entry->Kind == Prefab::s_AssetKind)
		for (const Error& problem : RefreshCopies(m_World, m_Prefabs))
			Log::Warning("Scene", "{}", problem.Describe());
	return {};
}

void EditContext::Rollback()
{
	TakeChanges().Undo({m_World, m_Assets, m_Prefabs, m_Project});
}

} // namespace Engine::Editor
