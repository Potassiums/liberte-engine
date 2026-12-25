#pragma once
// What the window has for prefabs: how they are made and opened, the row in Details that says what something is a copy
// of, and the list of what is different about it.
#include "Editor/Window/PropertyRows.h"
#include "Editor/Window/Workspace.h"
#include "Engine/World/Prefab.h"

namespace Engine::Editor::Ui
{

// Writes an entity into a file in this folder of the project, under a name that is free there. The entity becomes the
// first copy of it.
void MakePrefab(Workspace& workspace, EntityId entity, const std::string& folder = "Prefabs");
// Not one that a plugin brings.
bool CanOpenPrefab(const Workspace& workspace, AssetId prefab);
// Opens it in place of the scene. First it is asked whether that is to be saved.
void OpenPrefab(Workspace& workspace, AssetId prefab);
// A menu inside of another one, for what is selected. Returns what is to be done once that menu is drawn, or nothing.
std::function<void()> PrefabMenu(Workspace& workspace);
// The file itself in Details: what is in it, and which copies of it there are.
void DrawPrefab(Workspace& workspace, const AssetEntry& entry, PropertyRows& rows);

// An entity that belongs to a copy, beside its original.
struct PrefabPart
{
	EntityId Id;
	std::shared_ptr<const PrefabContent> Content; // With the original in it.
	Entity Original = Entity::None;
	EntityChanges Own; // What is different about it.
};

class PrefabRow
{
public:
	// For the only entity that is selected. False: it belongs to no copy, and there is no row.
	bool Draw(Workspace& workspace, Entity entity, PropertyRows& rows);
	// The entity it was drawn for last. Null: it belongs to no copy, or to one whose prefab cannot be read.
	const PrefabPart* Part() const { return m_Part ? &*m_Part : nullptr; }

private:
	// What was compared. As soon as something else is there it has to be done anew.
	struct Stamp
	{
		const World* Shown = nullptr;
		std::shared_ptr<const PrefabLink> Link; // Another one for each time the copy was made anew.
		uint64_t Revision = 0, State = 0;
		EntityId Id;
		bool operator==(const Stamp&) const = default;
	};
	void Compare(Workspace& workspace, Entity copy, Entity entity);
	void DrawChanges(Workspace& workspace, const std::string& copy, ImVec2 at, PropertyRows& rows);
	void DrawChange(Workspace& workspace, const std::string& copy, const Json& change, float width, PropertyRows& rows);

	Stamp m_Stamp;
	std::optional<PrefabPart> m_Part;
	Json m_Changes = Json::MakeArray(); // Of the whole copy, as Prefab.Changes tells them.
};

} // namespace Engine::Editor::Ui
