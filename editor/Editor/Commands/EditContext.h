#pragma once
// The only way to change a scene, the project's settings or what is in an asset in the editor. Every command that edits
// gets one; whatever it does through it becomes one step of the history, and is taken back as a whole when the command
// fails.
#include "Editor/Commands/Change.h"

#include <span>

namespace Engine::Editor
{

inline constexpr std::string_view NoProjectIsOpen =
	"no project is open. Project.Open opens one, Project.Create makes a new one";

class EditContext
{
public:
	explicit EditContext(const Document& document)
		: m_World(document.Scene),
		  m_Assets(document.Assets),
		  m_Prefabs(document.Prefabs),
		  m_Project(document.Project)
	{
	}
	const World& Scene() const { return m_World; }
	AssetDatabase& Assets() const { return m_Assets; } // To read. What is in them is changed by SetAsset.
	PrefabBook& Prefabs() const { return m_Prefabs; }

	// The entity with this id, or an error that says it does not exist.
	Result<Entity> Find(EntityId id) const;
	// Those of them that are not inside another of them, without repetitions, in the order of the outliner.
	Result<std::vector<Entity>> FindTopmost(const std::vector<EntityId>& ids) const;

	// Below an entity of a copy it comes after the parts of that, whatever the index.
	Result<Entity> Create(const std::string& name, Entity parent = Entity::None, size_t index = World::AtEnd);
	void Delete(Entity entity); // With everything below it.
	Result<void> Rename(Entity entity, const std::string& name);
	// Its transform stays as it is, so it may jump. Parts of a copy stay where the prefab has them.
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
	// Puts tiles into cells of its TileMap, and returns how many changed. Of a cell that is named twice the last one
	// counts.
	Result<size_t> PutTiles(Entity entity, std::span<const std::pair<ivec2, int>> tiles);
	// Of its EditableMesh; without one it gets one.
	void SetMesh(Entity entity, EditMesh mesh);
	// For a value that comes from a plugin: it is checked as one from a file would be.
	Result<void> SetComponent(Entity entity, const ComponentType& type, const void* value);
	// Copies each with everything below it, right after it among its siblings, and returns the copies. References
	// between all that is copied lead to the copies. None of them may be below another one.
	Result<std::vector<Entity>> Duplicate(const std::vector<Entity>& entities);

	// Makes an entity the copy of a prefab that `link` describes, as DescribeCopy gives it, with all parts. Without one
	// they become ordinary entities. Returns what could not be read of it and was kept.
	Result<std::vector<Error>> SetCopy(Entity root, const std::optional<PrefabLink>& link);

	// `values` as for SetFields.
	Result<void> SetProject(const Json& values);
	// Of what is in its file or of its import settings: see AssetDatabase::EditableTypeOf. `values` as for SetFields.
	Result<void> SetAsset(AssetId asset, const Json& values);
	// The same by a function that changes the value itself, or says why it cannot be. With `kind` only one of that.
	Result<void> ChangeAsset(AssetId asset, std::string_view kind,
		const std::function<Result<void>(const Type& type, void* content)>& change);

	void Rollback();
	ChangeList TakeChanges() { return std::exchange(m_Changes, {}); }

private:
	EntityPlace PlaceOf(Entity entity) const;
	size_t BehindParts(Entity parent, size_t index) const;
	void Record(Entity entity, const std::string& component, std::optional<ComponentData> before);
	Error NoSuchComponent(Entity entity, const std::string& component) const;

	// Whether all assets it names are there. What `before` named already may be missing: that is no reason to refuse
	// another change.
	Result<void> CheckReferences(
		const Type& type, const void* before, const void* after, const std::string& name) const;

	World& m_World;
	AssetDatabase& m_Assets;
	PrefabBook& m_Prefabs;
	ProjectSettings* m_Project;
	ChangeList m_Changes;
};

} // namespace Engine::Editor
