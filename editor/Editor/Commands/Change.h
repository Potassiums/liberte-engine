#pragma once
// What was done to a scene, to the project's settings or to an asset, as data: enough to take it back and to do it
// again. It holds JSON and names, never a pointer or a function, so it outlives the plugin whose component was changed.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Game/Project.h"
#include "Engine/Math/Math.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/World/PrefabBook.h"
#include "Engine/World/World.h"

#include <map>
#include <unordered_set>
#include <variant>

namespace Engine::Editor
{

// What is edited.
struct Document
{
	World& Scene;
	AssetDatabase& Assets;
	PrefabBook& Prefabs;
	ProjectSettings* Project = nullptr; // Null: no project is open.
};

struct EntityPlace
{
	EntityId Parent; // None: a root.
	size_t Index = 0;

	bool operator==(const EntityPlace&) const = default;
};

struct EntityCreated
{
	EntityId Id;
	std::string Name;
	EntityPlace Place;
};

// Its components were removed and its children deleted before, each as a change of its own.
struct EntityDeleted
{
	EntityId Id;
	std::string Name;
	EntityPlace Place;
};

struct EntityRenamed
{
	EntityId Id;
	std::string Before, After;
};

struct EntityMoved
{
	EntityId Id;
	EntityPlace Before, After;
};

// Added when there was none before, removed when there is none after.
struct ComponentChanged
{
	EntityId Id;
	std::string Name;
	std::optional<ComponentData> Before, After;
};

// Of a TileMap. Not the whole component, because a map may be huge and a brush changes it many times a second.
struct TileChange
{
	ivec2 Cell{0};
	int Before = 0, After = 0;
};
struct TilesChanged
{
	EntityId Id;
	std::vector<TileChange> Cells; // Each cell once, row by row from the lowest.
};

// Of an EditableMesh. Not as JSON, because a mesh is large and shared: a step of the history costs next to nothing.
struct MeshChanged
{
	EntityId Id;
	Shared<EditMesh> Before, After;
};

// An entity became the copy of a prefab, or another one, or none any more: then its parts are ordinary entities. As
// DescribeCopy gives it. Whatever is changed about the parts of a copy is a change of its own, as it is with others.
struct CopyChanged
{
	EntityId Id;
	std::optional<PrefabLink> Before, After;
};

struct ProjectChanged
{
	Json Before, After; // The settings.
};

// What is in its file, or how it is imported. That is written to the disk at once, also when it is undone.
struct AssetChanged
{
	AssetId Id;
	Json Before, After;
};

using Change = std::variant<EntityCreated, EntityDeleted, EntityRenamed, EntityMoved, ComponentChanged, TilesChanged,
	MeshChanged, CopyChanged, ProjectChanged, AssetChanged>;

// Changes in the order they were made. Dragging something for a minute changes the same component thousands of times:
// only where it began and where it is now is remembered.
class ChangeList
{
public:
	void Add(Change change);
	void Append(ChangeList later);
	bool IsEmpty() const { return m_Changes.empty(); }
	bool TouchesScene() const;                                     // And not only the project and its assets.
	void AddTouched(std::unordered_set<EntityId>& entities) const; // Those that are changed in it.
	// What it is about, for people: "Crate", or "Crate and 2 more". The document has to be as it was after it.
	std::string About(const Document& document) const;
	bool IsPartlyGone(const AssetDatabase& assets) const; // Some of the assets that it has changed, and not all of it.
	// Drops what ended as it began.
	void RemoveUnchanged();
	void Clear();

	// It has to be as it was after them, except that prefabs may have changed since: then parts of copies may be gone
	// or have other values.
	void Undo(const Document& document) const;
	void Redo(const Document& document) const; // As it was before them.

private:
	void FindLatest();

	std::vector<Change> m_Changes;
	std::map<std::pair<EntityId, std::string>, size_t> m_LatestOfComponent; // Which change can take in a further one.
};

} // namespace Engine::Editor
