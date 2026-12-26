#pragma once
// The whole of the editor's window: the title row with the menus, the toolbar, the panels, the status bar and the
// questions that are asked in front of all of it. It draws one picture after the other with Dear ImGui and knows
// neither the window nor the graphics card, so a test can use it with a made-up mouse.
#include "Editor/Window/Animation/AnimationPage.h"
#include "Editor/Window/Pages.h"
#include "Editor/Window/Panel.h"
#include "Editor/Window/Settings/ProjectSettingsWindow.h"
#include "Editor/Window/Start/CardShelf.h"
#include "Editor/Window/Start/ProjectsMenu.h"

#include <nvrhi/nvrhi.h>

struct ImGuiWindow;

namespace Engine::Editor::Ui
{

class EffectsPanel;
class InterfacePanel;
class ShaderPanel;
class ViewportPanel;

class Shell
{
public:
	explicit Shell(Session& session);
	~Shell();
	Shell(const Shell&) = delete;
	Shell& operator=(const Shell&) = delete;

	Workspace& Shared() { return m_Workspace; }
	// Between Interface::Begin and End.
	void Draw();
	// What the panels show of the scene, before the interface that has it in it. Not needed without a graphics card.
	void DrawPictures(nvrhi::ICommandList* commands);
	// What was pressed goes to the game while that has it, and to the question which key is meant.
	void SendToGame(const std::vector<InputEvent>& events, vec2 pixelsPerPoint);
	// Whether something moves, so that another picture is needed although nothing was pressed.
	bool IsAwake() const { return m_Workspace.IsAwake; }
	double LongestRest() const { return m_Workspace.LongestRest; }
	bool HasEnded() const { return m_HasEnded; }
	// The projects menu, in front of everything else.
	void ShowProjects(bool isForNew = false);
	// Shows all of the project that has just been opened, and says if some of it could not be read.
	void BeginWith(size_t problems);
	// Puts where the panels are among the user's settings. Now and then it does so by itself.
	void KeepLayout();

private:
	void AddActions();
	void AddPanelActions();
	void UpdateActions(); // Keys.
	void SetMode(EditMode mode);
	void DrawTitle();
	void DrawTitleButtons(float left);
	void DrawMenus();
	void DrawToolbar();
	void DrawModeMenu(float y, bool hasName);
	float DrawPlayControls(float left, float middle, float y); // Returns where they end.
	void DrawSceneMenu(float left, float right, float y);
	void DrawStatusBar();
	void DrawPanels();
	void DefaultLayout(ImGuiID space, ImVec2 size);
	void PlaceModelling();
	bool IsPanelThere(PanelId panel) const;
	bool IsSettling() const { return m_Settling > 0 || !m_ToFrontLater.empty(); }
	void FollowUse();

	// Runs it at once, or after the question whether what is not saved may be lost.
	void WhenSaved(std::function<void()> run);
	void DrawUnsavedQuestion();
	void Save(std::function<void()> then = {});
	void AskForSceneName();
	void DrawSaveAs();
	void DrawProjectsMenu();
	void Follow(const ProjectWish& wish);
	void DrawOpening();
	void OpenProject(const std::filesystem::path& folder); // Without the menu, which is shown only if it fails.
	void OpenScene(const std::string& path);               // From the project's folder.
	void FollowProject();
	void DrawKeysWindow();
	void DrawAbout();
	void DrawQuestions();

	std::string NameOfScene() const;

	Workspace m_Workspace;
	AnimationPage m_Animation{m_Workspace};
	std::array<std::unique_ptr<Panel>, s_PanelCount> m_Panels;
	ViewportPanel* m_Viewport = nullptr;
	ShaderPanel* m_Shaders = nullptr;
	InterfacePanel* m_Interface = nullptr;
	EffectsPanel* m_Effects = nullptr;
	Pages m_Pages{m_Workspace};
	ProjectSettingsWindow m_ProjectSettings;

	bool m_HasEnded = false;
	bool m_IsLayoutLoaded = false;
	bool m_WantsDefaultLayout = false;
	std::vector<PanelId> m_ToFrontLater; // When a new layout has settled.
	int m_Settling = 2;                  // Pictures. Until then panels come to the front, which closes a question.
	float m_PlayMiddle = 0;              // Over it stands the project's name.
	bool m_KeysAreForScene = true;
	bool m_IsEscapeForGame = false; // The one that was just sent. After its step the game would no longer say so.

	std::function<void()> m_AfterSaving;
	std::function<void()> m_WhenAnswered;
	bool m_AsksAboutSaving = false;
	bool m_AsksForName = false;
	std::optional<std::pair<ProjectWish, int>> m_Opened; // What is about to be, and in how many pictures it was said.
	bool m_AsksForProject = false;                       // The menu is wanted; the popup itself says when it is closed.
	bool m_IsKeysWindowOpen = false;
	bool m_IsAboutOpen = false;
	std::string m_SceneName;
	bool m_WantsToFrame = false; // All of the scene that was just opened.
	struct
	{
		std::string Path;
		ViewCamera From;
	} m_SceneSeen;         // The last one that was open, and is again when one comes back from a prefab.
	std::string m_Problem; // Of what was typed into the question that is open.
	std::string m_KeysSearch;

	std::unique_ptr<CardShelf> m_Pictures; // Null without a graphics card.
	ProjectsMenu m_Projects;
};

} // namespace Engine::Editor::Ui
