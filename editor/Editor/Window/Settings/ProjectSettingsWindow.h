#pragma once
// All that belongs to a project and to no scene, page by page. It lies over the panels. What is changed here is a step
// that can be undone like any other, and is in Project.json once it is saved. Only the script editor is the user's own
// choice, and is among their Preferences.
#include "Editor/Window/PropertyRows.h"
#include "Editor/Window/Settings/InputPage.h"
#include "Editor/Window/Settings/LayersPage.h"

namespace Engine::Editor::Ui
{

class ProjectSettingsWindow
{
public:
	static std::string Name();
	void Draw(Workspace& workspace);
	void Hear(const std::vector<InputEvent>& events) { m_Input.Hear(events); } // What was pressed anywhere.

	bool IsOpen = false;

private:
	enum class Page : uint8_t
	{
		Game,
		Input,
		CollisionLayers,
		Audio,
		Plugins,
		ScriptEditor
	};

	void DrawPages(Workspace& workspace, float width);
	void DrawFoot(Workspace& workspace);
	void DrawGame(Workspace& workspace);
	void DrawAudio(Workspace& workspace);
	void DrawPlugins(Workspace& workspace);
	void DrawPlugin(Workspace& workspace, const PluginStatus& plugin);
	void DrawScriptEditor(Workspace& workspace);
	void DrawPluginSettings(Workspace& workspace, const LoadedPlugin& plugin);

	Page m_Page = Page::Game;
	InputPage m_Input;
	LayersPage m_Layers;
	PropertyRows m_Rows;
	std::vector<std::string> m_Scenes; // As they were when the page was opened, or the window was clicked last.
	std::unordered_set<std::string> m_Unfolded; // Plugins, by their ids.
	bool m_WasInUse = false;
};

} // namespace Engine::Editor::Ui
