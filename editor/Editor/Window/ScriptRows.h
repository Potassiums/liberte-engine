#pragma once
// What scripts want to be given, as rows that are changed like those of components: at entities, below the heading of
// their Scripts, and what is known of a script by itself.
#include "Editor/Window/CodeView.h"
#include "Editor/Window/PropertyRows.h"
#include "Engine/Script/Script.h"

namespace Engine::Editor::Ui
{

class ScriptRows
{
public:
	// The scripts that all of these entities have; the main one is the last. `scripts`: the component they are in, and
	// if it is one of a copy of a prefab what is different there. Returns how many values and scripts are listed. With
	// `isShown` false they are only counted.
	size_t Draw(Workspace& workspace, const std::vector<Entity>& entities, const PropertySource& scripts,
		PropertyRows& rows, const PropertyRows::Filter& filter, bool isShown = true);
	// To give them another one, or a new one.
	void DrawAdding(Workspace& workspace, const std::vector<Entity>& entities, PropertyRows& rows);

private:
	struct Listed // At all of the entities.
	{
		AssetId Id;
		std::string Name;
		std::vector<EntityId> Owners;
		std::vector<const ScriptUse*> Uses; // One for each of them.
		const PrefabFields* Copy = nullptr; // Of the component, if the prefab has the script too.
		std::string Remark;                 // Beside its name.
	};

	std::vector<Listed> Gather(const Workspace& workspace, const std::vector<Entity>& entities) const;
	void DrawHead(Workspace& workspace, const Listed& script, PropertyRows& rows, size_t changed);
	void DrawMenu(Workspace& workspace, const Listed& script, PropertyRows& rows, size_t changed);
	void DrawProblems(Workspace& workspace, const Listed& script);

	std::unordered_set<AssetId> m_Folded;
	std::string m_Words;   // Searched for among those that can be added.
	std::string m_NewName; // Of one that is to be made.
	bool m_IsNaming = false, m_IsNamingNew = false;
};

// A script that was clicked in the Content Browser: what it wants to be given, what the engine calls of it, what is
// wrong with it, and its text.
class ScriptPanel
{
public:
	void Draw(Workspace& workspace, const AssetEntry& entry, PropertyRows& rows);

private:
	AssetId m_Shown;
	uint32_t m_Version = 0;
	CodeView m_Code;
	bool m_HasValues = true, m_HasText = true; // Unfolded.
};

// Said by a script or about one. A click on it leads to its file.
void DrawScriptProblem(Workspace& workspace, const char* id, const std::string& text, bool isError);
// "Scripts/Player.lua:12" in a message: the script and its line. All of them, the first one first.
struct ScriptPlaceInText
{
	AssetId Script;
	std::string Path;
	int Line = 0;
};
std::vector<ScriptPlaceInText> FindScriptPlaces(const AssetDatabase& assets, std::string_view text);

} // namespace Engine::Editor::Ui
