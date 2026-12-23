#pragma once
// The only way to change a scene or the project's settings in the editor. Every command that edits gets one; whatever
// it does through it becomes one step of the history, and is taken back as a whole when the command fails.
#include "Editor/Commands/Change.h"

namespace Engine::Editor
{

inline constexpr std::string_view NoProjectIsOpen =
	"no project is open. Project.Open opens one, Project.Create makes a new one";

class EditContext
{
public:
	explicit EditContext(const Document& document)
		: m_World(document.Scene),
		  m_Project(document.Project)
	{
	}
	const World& Scene() const { return m_World; }

	// The entity with this id, or an error that says it does not exist.
	Result<Entity> Find(EntityId id) const;
	// Those of them that are not inside another of them, without repetitions, in the order of the outliner.
	Result<std::vector<Entity>> FindTopmost(const std::vector<EntityId>& ids) const;

	Result<Entity> Create(const std::string& name, Entity parent = Entity::None, size_t index = World::AtEnd);
	void Delete(Entity entity); // With everything below it.
	Result<void> Rename(Entity entity, const std::string& name);
	// Its transform stays as it is, so it may jump.
	Result<void> Move(Entity entity, Entity parent, size_t index = World::AtEnd);

	// With `fields` as in a scene file; those left out get their default.
	Result<void> AddComponent(Entity entity, const std::string& name, const Json& fields = Json::MakeObject());
	Result<void> RemoveComponent(Entity entity, const std::string& name);
	// An object with the path of each field to change, as in FindValue, and its new value: {"Position.y": 2}. All of
	// them or none.
	Result<void> SetFields(Entity entity, const std::string& component, const Json& values);
	template <class T>
	void SetComponent(Entity entity, const T& value)
	{
		const ComponentType& type = *m_World.Registry().Find<T>();
		const std::optional<ComponentData> before = m_World.Read(entity, type.Name);
		if (T* component = m_World.TryGet<T>(entity))
			*component = value;
		else
			m_World.Add<T>(entity, value);
		Record(entity, type.Name, before);
	}
	// Copies it and everything below it, right after it among its siblings. References between the copied entities
	// lead to the copies.
	Entity Duplicate(Entity entity);

	// `values` as for SetFields.
	Result<void> SetProject(const Json& values);

	void Rollback();
	ChangeList TakeChanges() { return std::exchange(m_Changes, {}); }

private:
	EntityPlace PlaceOf(Entity entity) const;
	void Record(Entity entity, const std::string& component, std::optional<ComponentData> before);
	Error NoSuchComponent(Entity entity, const std::string& component) const;

	World& m_World;
	ProjectSettings* m_Project;
	ChangeList m_Changes;
};

} // namespace Engine::Editor
