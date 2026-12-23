#include "Editor/Commands/Change.h"

#include "Engine/Reflect/Value.h"

#include <algorithm>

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

void SetProject(ProjectSettings* project, const Json& settings)
{
	assert(project);
	[[maybe_unused]] const Result<void> good = FromJson(TypeOf<ProjectSettings>(), project, settings, "settings");
	assert(good.IsOk());
}

struct Redoer
{
	World& Target;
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
	void operator()(const ProjectChanged& change) const { SetProject(Project, change.After); }
};

struct Undoer
{
	World& Target;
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
	void operator()(const ProjectChanged& change) const { SetProject(Project, change.Before); }
};

} // namespace

void ChangeList::Add(Change change)
{
	if (auto* component = std::get_if<ComponentChanged>(&change))
	{
		// What lies between the two does not matter: nothing but the entity's own coming and going touches a component.
		const auto [latest, isFirst] =
			m_LatestOfComponent.try_emplace({component->Id, component->Name}, m_Changes.size());
		if (!isFirst)
		{
			std::get<ComponentChanged>(m_Changes[latest->second]).After = std::move(component->After);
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
	return std::ranges::any_of(
		m_Changes, [](const Change& change) { return !std::holds_alternative<ProjectChanged>(change); });
}

void ChangeList::RemoveUnchanged()
{
	std::erase_if(m_Changes,
		[](const Change& change)
		{
			if (const auto* component = std::get_if<ComponentChanged>(&change))
				return component->Before == component->After;
			if (const auto* renamed = std::get_if<EntityRenamed>(&change))
				return renamed->Before == renamed->After;
			if (const auto* moved = std::get_if<EntityMoved>(&change))
				return moved->Before == moved->After;
			if (const auto* project = std::get_if<ProjectChanged>(&change))
				return project->Before == project->After;
			return false;
		});
	m_LatestOfComponent.clear();
	for (size_t i = 0; i < m_Changes.size(); i++)
	{
		if (const auto* component = std::get_if<ComponentChanged>(&m_Changes[i]))
			m_LatestOfComponent[{component->Id, component->Name}] = i;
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
		std::visit(Undoer{document.Scene, document.Project}, *change);
}

void ChangeList::Redo(const Document& document) const
{
	for (const Change& change : m_Changes)
		std::visit(Redoer{document.Scene, document.Project}, change);
}

} // namespace Engine::Editor
