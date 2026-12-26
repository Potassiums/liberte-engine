#include "Editor/Commands/Change.h"

#include "Engine/Core/Log.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/SpriteComponents.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

// None is no mistake: a part of a copy goes when its prefab has it no longer, and what was below it moves up.
Entity Find(const World& world, EntityId id)
{
	return id ? world.Find(id) : Entity::None;
}

// What the scene puts below an entity of a copy stands behind the parts of that, however many there are by now.
size_t IndexOf(const World& world, Entity parent, EntityId id, size_t index)
{
	const Entity copy = parent == Entity::None ? Entity::None : FindCopy(world, parent);
	if (copy == Entity::None)
		return index;
	const PrefabLink& link = *world.LinkOf(copy);
	const bool isPart = link.Content && link.Content->Entities->Find(link.Flip(id)) != Entity::None;
	return isPart ? index : std::max(index, CountPartsBelow(world, parent));
}

void Create(World& world, EntityId id, const std::string& name, const EntityPlace& place)
{
	if (Find(world, id) != Entity::None)
		return;
	const Entity parent = Find(world, place.Parent);
	world.Create(name, parent, IndexOf(world, parent, id, place.Index), id);
}

void Destroy(World& world, EntityId id)
{
	if (const Entity entity = Find(world, id); entity != Entity::None)
		world.Destroy(entity);
}

void Rename(World& world, EntityId id, const std::string& name)
{
	if (const Entity entity = Find(world, id); entity != Entity::None)
		world.SetName(entity, name);
}

void Move(World& world, EntityId id, const EntityPlace& place)
{
	const Entity entity = Find(world, id), parent = Find(world, place.Parent);
	if (entity != Entity::None && (parent == Entity::None || !world.IsInside(parent, entity)))
		world.SetParent(entity, parent, IndexOf(world, parent, id, place.Index));
}

// Whether it was enough to change what is different between the two, because the component of a copy is not as the step
// left it: its prefab has changed since, and going back to the whole of it would undo that here.
bool SetDifference(
	World& world, Entity entity, const ComponentType& type, const ComponentData& from, const ComponentData& to)
{
	void* const now = world.TryGet(entity, type);
	if (!now || FindCopy(world, entity) == Entity::None)
		return false;
	const Type& description = type.Description;
	AnyValue left(description), wanted(description);
	if (!FromVersionedJson(description, left.Data(), from.Version, from.Fields, type.Name) ||
		AreEqual(description, now, left.Data()) ||
		!FromVersionedJson(description, wanted.Data(), to.Version, to.Fields, type.Name))
		return false;
	std::vector<Error> problems;
	SetWhatFits(description, now, FindChanges(description, left.Data(), wanted.Data()), type.Name, problems);
	for (const Error& problem : problems)
		Log::Warning("Scene", "{}: {}", world.NameOf(entity), problem.Describe());
	return true;
}

void SetComponent(World& world, EntityId id, const std::string& name, const std::optional<ComponentData>& from,
	const std::optional<ComponentData>& to)
{
	const Entity entity = Find(world, id);
	if (entity == Entity::None)
		return;
	if (!to)
	{
		world.Remove(entity, name);
		return;
	}
	const ComponentType* const type = world.Registry().Find(name);
	if (type && from && SetDifference(world, entity, *type, *from, *to))
		return;
	// One that cannot be read any more, because its plugin was unloaded since, is kept: nothing is lost.
	static_cast<void>(world.Write(entity, name, *to));
}

// That of a component whose changes are told apart by their cells.
constexpr const char* s_TileMap = "TileMap";

void SetTiles(World& world, const TilesChanged& change, int TileChange::* to)
{
	const Entity entity = Find(world, change.Id);
	TileMap* map = entity == Entity::None ? nullptr : world.TryGet<TileMap>(entity);
	if (!map)
		return;
	for (const TileChange& cell : change.Cells)
		map->Put(cell.Cell, cell.*to);
	map->DropEmpty();
}

constexpr const char* s_EditableMesh = "EditableMesh"; // The same.

void SetMesh(World& world, EntityId id, const Shared<EditMesh>& mesh)
{
	const Entity entity = Find(world, id);
	if (EditableMesh* component = entity == Entity::None ? nullptr : world.TryGet<EditableMesh>(entity))
		component->Content = mesh;
}

void SetCopy(const Document& document, EntityId id, const std::optional<PrefabLink>& link)
{
	World& world = document.Scene;
	const Entity root = Find(world, id);
	if (root == Entity::None)
		return;
	if (!link)
	{
		world.SetLink(root, nullptr);
		return;
	}
	const std::shared_ptr<const PrefabContent> content = document.Prefabs.GetLatest(link->Prefab);
	const auto fail = [&](std::string_view reason)
	{ Log::Error("Scene", "\"{}\" cannot be a copy of its prefab again: {}", world.NameOf(root), reason); };
	// Nobody can say which of the entities below it would be parts. As strangers they would be in the way of these
	// later.
	if (!content && !world.LinkOf(root) && !world.ChildrenOf(root).empty())
		return fail("it cannot be read");
	if (const Result<std::vector<Error>> made = MakeCopy(world, root, *link, content); !made)
		fail(made.GetError().Message);
}

bool IsBefore(const TileChange& a, const TileChange& b)
{
	return std::pair(a.Cell.y, a.Cell.x) < std::pair(b.Cell.y, b.Cell.x);
}

void SetProject(ProjectSettings* project, const Json& settings)
{
	assert(project);
	[[maybe_unused]] const Result<void> good = FromJson(TypeOf<ProjectSettings>(), project, settings, "settings");
	assert(good.IsOk());
}

void SetAsset(const Document& document, AssetId id, const Json& from, const Json& to)
{
	AssetDatabase& assets = document.Assets;
	const AssetEntry* entry = assets.Find(id);
	const auto set = [&]() -> Result<void>
	{
		if (!entry || !assets.EditableTypeOf(id))
			return Error{"it is not there any more"};
		Result<AnyValue> values = assets.ReadValues(id);
		if (!values)
			return values.GetError();
		if (ToJson(values->GetType(), values->Data()) != from)
			return Error{"another program changed it since, so it is left as it is"};
		if (const Result<void> good = FromJson(values->GetType(), values->Data(), to, "values"); !good)
			return good;
		return assets.WriteValues(id, *values);
	};
	if (const Result<void> good = set(); !good)
		Log::Error("Assets", "The change to {} cannot be taken back or done again: {}",
			entry ? entry->Path : id.ToText(), good.GetError().Describe());
	else if (entry->Kind == Prefab::s_AssetKind)
		RefreshCopies(
			document.Scene, document.Prefabs); // The other changes of the step are about what it makes of them.
}

struct Redoer
{
	const Document& To;
	void operator()(const EntityCreated& change) const { Create(To.Scene, change.Id, change.Name, change.Place); }
	void operator()(const EntityDeleted& change) const { Destroy(To.Scene, change.Id); }
	void operator()(const EntityRenamed& change) const { Rename(To.Scene, change.Id, change.After); }
	void operator()(const EntityMoved& change) const { Move(To.Scene, change.Id, change.After); }
	void operator()(const ComponentChanged& change) const
	{
		SetComponent(To.Scene, change.Id, change.Name, change.Before, change.After);
	}
	void operator()(const TilesChanged& change) const { SetTiles(To.Scene, change, &TileChange::After); }
	void operator()(const MeshChanged& change) const { SetMesh(To.Scene, change.Id, change.After); }
	void operator()(const CopyChanged& change) const { SetCopy(To, change.Id, change.After); }
	void operator()(const ProjectChanged& change) const { SetProject(To.Project, change.After); }
	void operator()(const AssetChanged& change) const { SetAsset(To, change.Id, change.Before, change.After); }
};

struct Undoer
{
	const Document& To;
	void operator()(const EntityCreated& change) const { Destroy(To.Scene, change.Id); }
	void operator()(const EntityDeleted& change) const { Create(To.Scene, change.Id, change.Name, change.Place); }
	void operator()(const EntityRenamed& change) const { Rename(To.Scene, change.Id, change.Before); }
	void operator()(const EntityMoved& change) const { Move(To.Scene, change.Id, change.Before); }
	void operator()(const ComponentChanged& change) const
	{
		SetComponent(To.Scene, change.Id, change.Name, change.After, change.Before);
	}
	void operator()(const TilesChanged& change) const { SetTiles(To.Scene, change, &TileChange::Before); }
	void operator()(const MeshChanged& change) const { SetMesh(To.Scene, change.Id, change.Before); }
	void operator()(const CopyChanged& change) const { SetCopy(To, change.Id, change.Before); }
	void operator()(const ProjectChanged& change) const { SetProject(To.Project, change.Before); }
	void operator()(const AssetChanged& change) const { SetAsset(To, change.Id, change.After, change.Before); }
};

} // namespace

void ChangeList::Add(Change change)
{
	if (auto* component = std::get_if<ComponentChanged>(&change))
	{
		// What lies between the two does not matter: nothing but the entity's own coming and going, and what is below,
		// touches a component.
		const auto [latest, isFirst] =
			m_LatestOfComponent.try_emplace({component->Id, component->Name}, m_Changes.size());
		if (!isFirst)
		{
			std::get<ComponentChanged>(m_Changes[latest->second]).After = std::move(component->After);
			return;
		}
	}
	else if (auto* tiles = std::get_if<TilesChanged>(&change))
	{
		// Only what follows the tiles may say how the whole component was before and after it.
		m_LatestOfComponent.erase({tiles->Id, s_TileMap});
		auto* last = m_Changes.empty() ? nullptr : std::get_if<TilesChanged>(&m_Changes.back());
		if (last && last->Id == tiles->Id)
		{
			std::vector<TileChange> all;
			all.reserve(last->Cells.size() + tiles->Cells.size());
			auto earlier = last->Cells.cbegin();
			for (const TileChange& later : tiles->Cells)
			{
				for (; earlier != last->Cells.cend() && IsBefore(*earlier, later); ++earlier)
					all.push_back(*earlier);
				const bool isSame = earlier != last->Cells.cend() && earlier->Cell == later.Cell;
				all.push_back({later.Cell, isSame ? earlier->Before : later.Before, later.After});
				if (isSame)
					++earlier;
			}
			all.insert(all.end(), earlier, last->Cells.cend());
			last->Cells = std::move(all);
			return;
		}
	}
	else if (auto* mesh = std::get_if<MeshChanged>(&change))
	{
		m_LatestOfComponent.erase({mesh->Id, s_EditableMesh}); // As for the tiles.
		auto* last = m_Changes.empty() ? nullptr : std::get_if<MeshChanged>(&m_Changes.back());
		if (last && last->Id == mesh->Id)
		{
			last->After = std::move(mesh->After);
			return;
		}
	}
	else if (auto* project = std::get_if<ProjectChanged>(&change))
	{
		if (auto* last = m_Changes.empty() ? nullptr : std::get_if<ProjectChanged>(&m_Changes.back()))
		{
			last->After = std::move(project->After);
			return;
		}
	}
	else if (std::holds_alternative<CopyChanged>(change))
		m_LatestOfComponent.clear(); // It touches all that belong to the copy.
	else if (auto* asset = std::get_if<AssetChanged>(&change))
	{
		m_LatestOfComponent.clear(); // So does a prefab, with all copies.
		auto* last = m_Changes.empty() ? nullptr : std::get_if<AssetChanged>(&m_Changes.back());
		if (last && last->Id == asset->Id)
		{
			last->After = std::move(asset->After);
			return;
		}
	}
	else if (std::holds_alternative<EntityCreated>(change) || std::holds_alternative<EntityDeleted>(change))
	{
		const auto* created = std::get_if<EntityCreated>(&change);
		const EntityId id = created ? created->Id : std::get<EntityDeleted>(change).Id;
		std::erase_if(m_LatestOfComponent, [&](const auto& entry) { return entry.first.first == id; });
	}
	m_Changes.push_back(std::move(change));
}

void ChangeList::Append(ChangeList later)
{
	for (Change& change : later.m_Changes)
		Add(std::move(change));
}

bool ChangeList::TouchesScene() const
{
	return std::ranges::any_of(m_Changes, [](const Change& change)
		{ return !std::holds_alternative<ProjectChanged>(change) && !std::holds_alternative<AssetChanged>(change); });
}

void ChangeList::AddTouched(std::unordered_set<EntityId>& entities) const
{
	for (const Change& change : m_Changes)
		std::visit(
			[&](const auto& what)
			{
				if constexpr (requires { requires std::same_as<std::decay_t<decltype(what.Id)>, EntityId>; })
					entities.insert(what.Id);
			},
			change);
}

std::string ChangeList::About(const Document& document) const
{
	std::vector<std::pair<uint64_t, std::string>> names; // Each thing once.
	const auto add = [&](uint64_t id, std::string name, bool isFirst = false)
	{
		if (std::ranges::find(names, id, &std::pair<uint64_t, std::string>::first) == names.end())
			names.insert(isFirst ? names.begin() : names.end(), {id, std::move(name)});
	};
	for (const Change& change : m_Changes)
		std::visit(
			[&](const auto& what)
			{
				using T = std::decay_t<decltype(what)>;
				if constexpr (std::same_as<T, AssetChanged>)
				{
					if (const AssetEntry* asset = document.Assets.Find(what.Id))
						add(what.Id.Value, asset->Name);
				}
				else if constexpr (std::same_as<T, EntityDeleted>)
					add(what.Id.Value, what.Name, true); // Those below it went before it.
				else if constexpr (std::same_as<T, EntityRenamed>)
					add(what.Id.Value, what.After);
				else if constexpr (!std::same_as<T, ProjectChanged>)
				{
					if (const Entity entity = document.Scene.Find(what.Id); entity != Entity::None)
						add(what.Id.Value, document.Scene.NameOf(entity));
				}
			},
			change);
	if (names.empty())
		return {};
	return names.size() == 1 ? names[0].second : std::format("{} and {} more", names[0].second, names.size() - 1);
}

bool ChangeList::IsPartlyGone(const AssetDatabase& assets) const
{
	const auto isGone = [&](const Change& change)
	{
		const auto* asset = std::get_if<AssetChanged>(&change);
		return asset && !assets.Find(asset->Id);
	};
	return std::ranges::any_of(m_Changes, isGone) && !std::ranges::all_of(m_Changes, isGone);
}

void ChangeList::RemoveUnchanged()
{
	std::erase_if(m_Changes,
		[](Change& change)
		{
			if (auto* tiles = std::get_if<TilesChanged>(&change))
			{
				std::erase_if(tiles->Cells, [](const TileChange& cell) { return cell.Before == cell.After; });
				return tiles->Cells.empty();
			}
			if (const auto* component = std::get_if<ComponentChanged>(&change))
				return component->Before == component->After;
			if (const auto* mesh = std::get_if<MeshChanged>(&change))
				return mesh->Before == mesh->After;
			if (const auto* renamed = std::get_if<EntityRenamed>(&change))
				return renamed->Before == renamed->After;
			if (const auto* moved = std::get_if<EntityMoved>(&change))
				return moved->Before == moved->After;
			if (const auto* copy = std::get_if<CopyChanged>(&change))
				return copy->Before == copy->After;
			if (const auto* project = std::get_if<ProjectChanged>(&change))
				return project->Before == project->After;
			if (const auto* asset = std::get_if<AssetChanged>(&change))
				return asset->Before == asset->After;
			return false;
		});
	FindLatest();
}

void ChangeList::FindLatest()
{
	m_LatestOfComponent.clear();
	for (size_t i = 0; i < m_Changes.size(); i++)
	{
		if (const auto* component = std::get_if<ComponentChanged>(&m_Changes[i]))
			m_LatestOfComponent[{component->Id, component->Name}] = i;
		else if (const auto* tiles = std::get_if<TilesChanged>(&m_Changes[i]))
			m_LatestOfComponent.erase({tiles->Id, s_TileMap});
		else if (const auto* mesh = std::get_if<MeshChanged>(&m_Changes[i]))
			m_LatestOfComponent.erase({mesh->Id, s_EditableMesh});
		else if (std::holds_alternative<CopyChanged>(m_Changes[i]) ||
				 std::holds_alternative<AssetChanged>(m_Changes[i]))
			m_LatestOfComponent.clear();
	}
}

void ChangeList::Clear()
{
	m_Changes.clear();
	m_LatestOfComponent.clear();
}

void ChangeList::Undo(const Document& document) const
{
	for (auto change = m_Changes.rbegin(); change != m_Changes.rend(); ++change)
		std::visit(Undoer{document}, *change);
}

void ChangeList::Redo(const Document& document) const
{
	for (const Change& change : m_Changes)
		std::visit(Redoer{document}, change);
}

} // namespace Engine::Editor
