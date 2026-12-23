#pragma once
// What was done to a world, as data: enough to take it back and to do it again. It holds JSON and names, never a
// pointer or a function, so it outlives the plugin whose component was changed.
#include "Engine/World/World.h"

#include <map>
#include <variant>

namespace Engine::Editor
{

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

using Change = std::variant<EntityCreated, EntityDeleted, EntityRenamed, EntityMoved, ComponentChanged>;

// Changes in the order they were made. Dragging something for a minute changes the same component thousands of times:
// only where it began and where it is now is remembered.
class ChangeList
{
public:
	void Add(Change change);
	void Append(ChangeList later);
	bool IsEmpty() const { return m_Changes.empty(); }
	// Drops what ended as it began.
	void RemoveUnchanged();
	void Clear();

	void Undo(World& world) const; // The world has to be as it was after them.
	void Redo(World& world) const; // The world has to be as it was before them.

private:
	std::vector<Change> m_Changes;
	std::map<std::pair<EntityId, std::string>, size_t> m_LatestOfComponent; // Which change can take in a further one.
};

} // namespace Engine::Editor
