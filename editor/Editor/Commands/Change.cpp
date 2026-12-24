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

Entity Find(const World& world, EntityId id)
{
	const Entity entity = id ? world.Find(id) : Entity::None;
	assert(!id || entity != Entity::None);
	return entity;
}

void Create(World& world, EntityId id, const std::string& name, const EntityPlace& place)
{
	world.Create(name, Find(world, place.Parent), place.Index, id);
}

void SetComponent(World& world, EntityId id, const std::string& name, const std::optional<ComponentData>& data)
{
	// One that cannot be read any more, because its plugin was unloaded since, is kept: nothing is lost.
	if (data)
		static_cast<void>(world.Write(Find(world, id), name, *data));
	else
		world.Remove(Find(world, id), name);
}

// That of a component whose changes are told apart by their cells.
constexpr const char* s_TileMap = "TileMap";

void SetTiles(World& world, const TilesChanged& change, int TileChange::* to)
{
	TileMap* map = world.TryGet<TileMap>(Find(world, change.Id));
	assert(map);
	for (const TileChange& cell : change.Cells)
		map->Put(cell.Cell, cell.*to);
	map->DropEmpty();
}

constexpr const char* s_EditableMesh = "EditableMesh"; // The same.

void SetMesh(World& world, EntityId id, const Shared<EditMesh>& mesh)
{
	EditableMesh* component = world.TryGet<EditableMesh>(Find(world, id));
	assert(component);
	component->Content = mesh;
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

void SetAsset(AssetDatabase& assets, AssetId id, const Json& from, const Json& to)
{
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
}

struct Redoer
{
	World& Target;
	AssetDatabase& Assets;
	ProjectSettings* Project;
	void operator()(const EntityCreated& change) const { Create(Target, change.Id, change.Name, change.Place); }
	void operator()(const EntityDeleted& change) const { Target.Destroy(Find(Target, change.Id)); }
	void operator()(const EntityRenamed& change) const { Target.SetName(Find(Target, change.Id), change.After); }
	void operator()(const EntityMoved& change) const
	{
		Target.SetParent(Find(Target, change.Id), Find(Target, change.After.Parent), change.After.Index);
	}
	void operator()(const ComponentChanged& change) const
	{
		SetComponent(Target, change.Id, change.Name, change.After);
	}
	void operator()(const TilesChanged& change) const { SetTiles(Target, change, &TileChange::After); }
	void operator()(const MeshChanged& change) const { SetMesh(Target, change.Id, change.After); }
	void operator()(const ProjectChanged& change) const { SetProject(Project, change.After); }
	void operator()(const AssetChanged& change) const { SetAsset(Assets, change.Id, change.Before, change.After); }
};

struct Undoer
{
	World& Target;
	AssetDatabase& Assets;
	ProjectSettings* Project;
	void operator()(const EntityCreated& change) const { Target.Destroy(Find(Target, change.Id)); }
	void operator()(const EntityDeleted& change) const { Create(Target, change.Id, change.Name, change.Place); }
	void operator()(const EntityRenamed& change) const { Target.SetName(Find(Target, change.Id), change.Before); }
	void operator()(const EntityMoved& change) const
	{
		Target.SetParent(Find(Target, change.Id), Find(Target, change.Before.Parent), change.Before.Index);
	}
	void operator()(const ComponentChanged& change) const
	{
		SetComponent(Target, change.Id, change.Name, change.Before);
	}
	void operator()(const TilesChanged& change) const { SetTiles(Target, change, &TileChange::Before); }
	void operator()(const MeshChanged& change) const { SetMesh(Target, change.Id, change.Before); }
	void operator()(const ProjectChanged& change) const { SetProject(Project, change.Before); }
	void operator()(const AssetChanged& change) const { SetAsset(Assets, change.Id, change.After, change.Before); }
};

} // namespace

void ChangeList::Add(Change change)
{
	if (auto* component = std::get_if<ComponentChanged>(&change))
	{
		// What lies between the two does not matter: nothing but the entity's own coming and going, and the tiles and
		// meshes below, touches a component.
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
	else if (auto* asset = std::get_if<AssetChanged>(&change))
	{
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
		std::visit(Undoer{document.Scene, document.Assets, document.Project}, *change);
}

void ChangeList::Redo(const Document& document) const
{
	for (const Change& change : m_Changes)
		std::visit(Redoer{document.Scene, document.Assets, document.Project}, change);
}

} // namespace Engine::Editor
