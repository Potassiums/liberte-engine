// What the window asks about scenes and projects, and its two windows of help.
#include "Editor/Desktop.h"
#include "Editor/Window/Shell.h"
#include "Editor/Window/Start/Fulfil.h"
#include "Editor/Window/ViewportPanel.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"

#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr int s_PicturesOfOpening = 2; // The first is on the screen by the time the second one is made.

// A label above a field as wide as the question. True: Enter was pressed in it.
bool Field(const char* label, std::string& text, const char* hint = "", float reservedAtRight = 0)
{
	ImGui::TextDisabled("%s", label);
	ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - reservedAtRight);
	return ImGui::InputTextWithHint(
		std::format("##{}", label).c_str(), hint, &text, ImGuiInputTextFlags_EnterReturnsTrue);
}

void ProblemLine(const std::string& problem)
{
	if (problem.empty())
		return;
	ImGui::PushStyleColor(ImGuiCol_Text, s_Colors.Bad);
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
	ImGui::TextUnformatted(problem.c_str());
	ImGui::PopTextWrapPos();
	ImGui::PopStyleColor();
}

} // namespace

// --- saving ---

void Shell::WhenSaved(std::function<void()> run)
{
	if (!m_Workspace.Edited.IsModified() && !m_Workspace.Edited.IsProjectModified() &&
		!m_Workspace.ModelTools().IsReady())
	{
		run();
		return;
	}
	m_WhenAnswered = std::move(run);
	m_AsksAboutSaving = true;
}

void Shell::Save(std::function<void()> then)
{
	Workspace& shared = m_Workspace;
	// Also one with nothing in it yet, if there is nothing else that could be meant.
	if (shared.Edited.ScenePath().empty() && (shared.Edited.IsModified() || !shared.Edited.IsProjectModified()))
	{
		m_AfterSaving = std::move(then);
		AskForSceneName();
		return;
	}
	if (!shared.Edited.ScenePath().empty() && !shared.Run("Scene.Save"))
		return;
	if (shared.Edited.IsProjectModified() && !shared.Run("Project.Save"))
		return;
	// Later ones are made when it is closed. This one is for a project that never gets that far.
	const std::filesystem::path picture =
		PictureOfProject(shared.Edited.ProjectPictures(), PathToUtf8(shared.Edited.ProjectFolder()));
	if (std::error_code code; !picture.empty() && !std::filesystem::exists(picture, code))
		KeepPicture(shared.Edited);
	const Modeller& tools = shared.ModelTools();
	shared.Say(tools.IsReady() ? std::format("Saved, but without the {}: it is not accepted yet", tools.Text().Name)
							   : "Saved");
	if (then)
		then();
}

void Shell::DrawUnsavedQuestion()
{
	if (std::exchange(m_AsksAboutSaving, false))
		ImGui::OpenPopup("unsaved");
	if (!BeginQuestion("unsaved", "Save the changes?"))
		return;
	const Session& session = m_Workspace.Edited;
	if (session.IsModified())
		ImGui::TextUnformatted(std::format(
			"The {} {} has changes that are not saved.", session.OpenPrefab() ? "prefab" : "scene", NameOfScene())
				.c_str());
	if (session.IsProjectModified())
		ImGui::TextUnformatted("The project's settings have changes that are not saved.");
	const Modeller& tools = m_Workspace.ModelTools();
	if (tools.IsReady())
		ImGui::TextUnformatted(std::format("{} is not accepted yet. Saving accepts it.", tools.Text().Name).c_str());
	constexpr const char* answers[] = {"Save", "Don't Save", "Cancel"};
	const int answer = Answers(answers);
	if (answer >= 0)
		ImGui::CloseCurrentPopup();
	EndQuestion();
	if (answer < 0)
		return;
	std::function<void()> run = std::exchange(m_WhenAnswered, {});
	if (answer == 0)
	{
		m_Workspace.ModelTools().Accept();
		Save(std::move(run));
	}
	else if (answer == 1 && run)
		run();
}

void Shell::AskForSceneName()
{
	const Session& session = m_Workspace.Edited;
	if (!session.ScenePath().empty())
		m_SceneName = session.NameFile(session.ScenePath());
	else
		m_SceneName = session.Project() ? "Scenes/Main.scene" : PathToUtf8(DocumentsFolder() / "Main.scene");
	m_AsksForName = true;
	m_Problem.clear();
}

void Shell::DrawSaveAs()
{
	if (std::exchange(m_AsksForName, false))
		ImGui::OpenPopup("save as");
	Session& session = m_Workspace.Edited;
	const bool isPrefab = session.OpenPrefab() != AssetId();
	if (!BeginQuestion("save as", isPrefab ? "Save the prefab as" : "Save the scene as", 460))
		return;
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	Field(session.Project() ? "In the project's folder" : "Its whole path", m_SceneName,
		isPrefab ? "Prefabs/Lamp.prefab" : "Scenes/Main.scene");
	std::string path = m_SceneName;
	if (!path.empty() && !path.ends_with(".scene") && !path.ends_with(".prefab"))
		path += isPrefab ? ".prefab" : ".scene";
	const Result<std::filesystem::path> whole = session.FindFile(path);
	std::error_code code;
	const bool isOther = whole && *whole != session.ScenePath() && std::filesystem::exists(*whole, code);
	if (isOther)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, s_Colors.Warning);
		ImGui::TextUnformatted("There is a file with this name already. It would be replaced.");
		ImGui::PopStyleColor();
	}
	ProblemLine(m_Problem);
	const char* const answers[] = {isOther ? "Replace" : "Save", "Cancel"};
	const int answer = Answers(answers, !path.empty());
	if (answer == 0)
	{
		const Result<Json> saved =
			session.Run("Scene.Save", Json::MakeObject({{"Path", path}, {"Overwrite", isOther}}));
		m_Problem = saved ? "" : saved.GetError().Describe();
	}
	const bool isSaved = answer == 0 && m_Problem.empty();
	if (isSaved || answer == 1)
		ImGui::CloseCurrentPopup();
	EndQuestion();
	if (isSaved) // It has its file now, and what else there is to save follows.
		Save(std::exchange(m_AfterSaving, {}));
}

// --- projects ---

void Shell::OpenScene(const std::string& path)
{
	WhenSaved(
		[this, path]
		{
			Session& session = m_Workspace.Edited;
			const bool isBack = session.OpenPrefab() && m_SceneSeen.Path == path;
			if (!m_Workspace.Run("Scene.Open", Json::MakeObject({{"Path", path}, {"DiscardChanges", true}})))
				return;
			if (isBack) // From a prefab, to what one was at before.
				session.View() = m_SceneSeen.From;
			else
				m_WantsToFrame = true;
		});
}

void Shell::BeginWith(size_t problems)
{
	m_WantsToFrame = true;
	if (problems > 0)
		m_Workspace.Say(ProblemsText(problems), LogLevel::Warning);
}

void Shell::Follow(const ProjectWish& wish)
{
	WhenSaved([this, wish] { m_Opened = {wish, 0}; });
}

// The window stands still while a project is opened. So that somebody knows why, this is seen first.
void Shell::DrawOpening()
{
	if (!m_Opened)
		return;
	m_Workspace.StayAwake();
	if (m_Opened->second++ < s_PicturesOfOpening)
	{
		const ProjectWish& wish = m_Opened->first;
		const std::string text = std::format("{} {}...", wish.What == ProjectWish::Kind::Create ? "Making" : "Opening",
			wish.Name.empty() ? PathToUtf8(wish.Folder.filename()) : wish.Name);
		const ImVec2 middle = ImGui::GetMainViewport()->GetCenter();
		const ImVec2 half(std::ceil(TextWidth(text) / 2) + Pixels(28), Pixels(26));
		const ImVec2 low(std::floor(middle.x - half.x), std::floor(middle.y - half.y)),
			high(std::floor(middle.x + half.x), std::floor(middle.y + half.y));
		ImDrawList* list = ImGui::GetForegroundDrawList();
		list->AddRectFilled(low, high, s_Colors.Popup, Pixels(6));
		list->AddRect(low, high, s_Colors.Edge, Pixels(6), 1.0f);
		TextIn(list, low, high, text, s_Colors.Bright, 0.5f);
		return;
	}
	const ProjectWish wish = std::exchange(m_Opened, {})->first;
	const Result<size_t> done = Fulfil(m_Workspace.Edited, wish);
	if (done)
	{
		BeginWith(*done);
		return;
	}
	// Said where it was asked, with everything as it was.
	m_AsksForProject = true;
	m_Projects.Say(done.GetError().Describe());
}

// Whoever opened it, the window or an agent.
void Shell::OpenProject(const std::filesystem::path& folder)
{
	m_Projects.Reset();
	Follow({.What = ProjectWish::Kind::Open, .Folder = folder});
}

void Shell::FollowProject()
{
	KnownProject* known = m_Workspace.Known();
	const Session& session = m_Workspace.Edited;
	if (!session.ScenePath().empty() && !session.OpenPrefab())
	{
		m_SceneSeen = {session.NameFile(session.ScenePath()), session.View()};
		if (known)
			known->LastScene = m_SceneSeen.Path;
	}
	if (known)
		known->Name = session.Project()->Name;
	if (!m_Workspace.SceneToOpen.empty())
		OpenScene(std::exchange(m_Workspace.SceneToOpen, {}));
	if (std::exchange(m_WantsToFrame, false))
		m_Viewport->Frame(m_Workspace, {});
}

void Shell::ShowProjects(bool isForNew)
{
	m_Projects.Reset(isForNew);
	m_AsksForProject = true;
}

void Shell::DrawProjectsMenu()
{
	if (m_AsksForProject && !IsSettling())
	{
		m_AsksForProject = false;
		ImGui::OpenPopup("projects menu");
	}
	const ImGuiViewport* screen = ImGui::GetMainViewport();
	// As large as on the desktop, unless the window is too small for that.
	const float scale = std::min({Pixels(1000) / 1000, (screen->Size.x - Pixels(24)) / s_ProjectsMenuSize.x,
		(screen->Size.y - Pixels(24)) / s_ProjectsMenuSize.y});
	const ImVec2 size(std::floor(s_ProjectsMenuSize.x * scale), std::floor(s_ProjectsMenuSize.y * scale));
	ImGui::SetNextWindowPos({std::floor(screen->Pos.x + (screen->Size.x - size.x) / 2),
		std::floor(screen->Pos.y + (screen->Size.y - size.y) / 2)});
	ImGui::SetNextWindowSize(size);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
	ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 0);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
	const bool isOpen = ImGui::BeginPopupModal("projects menu", nullptr,
		ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
	ImGui::PopStyleVar(4);
	if (!isOpen)
		return;
	const ProjectWish wish = m_Projects.Draw();
	if (m_Projects.IsWaiting())
		m_Workspace.StayAwake();
	if (wish.What != ProjectWish::Kind::None)
		ImGui::CloseCurrentPopup();
	ImGui::EndPopup();
	if (wish.What == ProjectWish::Kind::Open || wish.What == ProjectWish::Kind::Create)
		Follow(wish);
}

void Shell::DrawQuestions()
{
	DrawProjectsMenu();
	DrawSaveAs();
	DrawUnsavedQuestion();
	DrawOpening();
}

// --- help ---

void Shell::DrawKeysWindow()
{
	if (!m_IsKeysWindowOpen)
		return;
	const ImGuiViewport* screen = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(screen->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
	ImGui::SetNextWindowSize({Pixels(620), std::min(Pixels(680), screen->Size.y - Pixels(80))}, ImGuiCond_Appearing);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Pixels(14), Pixels(12)));
	const bool isSeen = ImGui::Begin(PanelName("Keys and Mouse").c_str(), &m_IsKeysWindowOpen,
		ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
	ImGui::PopStyleVar();
	PanelIcon(Icon::Keys);
	if (!isSeen)
	{
		ImGui::End();
		return;
	}
	SearchField("search keys", "Search...", m_KeysSearch, ImGui::GetContentRegionAvail().x);
	ImGui::BeginChild("keys");
	const bool isSearching = m_KeysSearch.find_first_not_of(' ') != std::string::npos;
	const auto heading = [&](const char* text)
	{
		if (isSearching)
			return;
		ImGui::Dummy({1, Pixels(4)});
		PushFace(Face::Strong);
		ImGui::TextUnformatted(text);
		PopFace();
	};
	const auto line = [&](std::string_view keys, std::string_view what)
	{
		if (keys.empty() || (isSearching && !HasWords(std::format("{} {}", keys, what), m_KeysSearch)))
			return;
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float width = ImGui::GetContentRegionAvail().x, split = Pixels(220), height = Pixels(22);
		ImDrawList* list = ImGui::GetWindowDrawList();
		TextIn(list, at, {at.x + split - Pixels(10), at.y + height}, keys, s_Colors.Bright);
		TextIn(list, {at.x + split, at.y}, {at.x + width, at.y + height}, what, s_Colors.Text);
		ImGui::Dummy({width, Pixels(20)});
	};
	heading("In the viewport");
	line("Right button", "Hold it to look round");
	line("Right button + W A S D", "Fly; E and Q up and down");
	line("Right button + wheel", "Fly faster or slower");
	line("Middle button", "Hold it to shift the view");
	line("Alt + left button", "Look at it from all round");
	line("Wheel", "Nearer and farther, towards the pointer");
	line("Click", "Select; Shift adds, Ctrl adds or takes away");
	line("Drag the gizmo", "Move, turn or scale; Esc takes it back");
	line("Ctrl while dragging", "In steps; with snapping on, without them");
	line("Shift while dragging", "Finer");
	line("The gizmo at the top right", "Click: look from that side. Drag: turn the view");
	heading("In the Modelling Mode");
	line("Click", "Puts down what the tool makes; Shift: and goes on with the next");
	line("Enter", "Accepts it: then it is in the scene, in one step");
	line("Esc", "Breaks off what is under way; again: throws it away");
	line("Ctrl+Z, Ctrl+Y", "The tool's own steps, until it is accepted");
	heading("While a game is played");
	line("Esc", "Gives back the keys and the mouse; again: stops");
	line("Click into the picture", "Gives them to the game again");
	heading("On the Interface page");
	line("V  S  R  P  T  B", "Select, Screen, Panel, Picture, Text, Button");
	line("Click", "The outer one; double click: what is in it; Ctrl: what is on top");
	line("Shift + click, drag around", "Several");
	line("A, Alt+A", "Everything beside it, nothing");
	line("Enter, Shift+Enter or Backspace", "What is in it, what it lies in");
	line("Tab", "Its neighbour; Shift: the one before");
	line("Drag", "Ctrl: without stopping in line, Shift: straight, Space: keeps its parent");
	line("Alt + drag, Ctrl+D or Shift+D", "A copy; a click puts it down");
	line("G", "Moves with the mouse until a click");
	line("Handles", "Shift: in shape, Alt: both sides. Beside a corner it is turned");
	line("Arrow keys", "By one unit; Shift: ten. In a row: to another place");
	line("[ and ]", "Backward, forward; Shift: all the way");
	line("Ctrl+G", "Puts them into a new Box");
	line("Shift+A", "Adds something where the mouse is");
	line("Del or X", "Deletes them");
	line("Alt", "Hold it to see how far things are apart");
	line("F, Home", "All of what is selected, all of the Screens");
	line("Right button", "Drag: moves the paper. Click: a menu");
	heading("On the VFX page");
	line("Space", "Holds the effect, or lets it go on");
	line("Home", "Plays it from the beginning");
	line("Arrow keys", "To the next emitter or part");
	line("Alt + arrow keys, or drag it", "To another place; Alt while dragging: a copy");
	line("Shift+A", "Another emitter");
	line("Ctrl+X, Ctrl+C, Ctrl+V, Ctrl+D", "Cut, copy, paste, duplicate an emitter or a part");
	line("H, F2, Del", "Switch it off, rename the emitter, delete it");
	line("Esc", "From a part to its emitter, and to the effect");
	heading("In the Outliner");
	line("Drag", "Onto another: into it. Between two: to that place");
	line("Double click", "Goes to where it is in the picture");
	line("F2", "Rename");
	line("Click on an eye", "Hides it in the editor; a game shows it");
	heading("In the Content Browser");
	line("Double click, Enter", "Opens it");
	line("Backspace", "To the folder that this one lies in");
	line("Drag", "Into the viewport, onto a property, into a folder");
	line("Ctrl+X, Ctrl+C, Ctrl+V", "Cut, copy and paste files");
	line("Ctrl+D, F2, Del", "Duplicate, rename, delete them");
	line("Ctrl+Shift+N", "A new folder");
	line("Ctrl + wheel", "The size of the tiles");
	heading("In fields");
	line("Drag sideways", "Changes the number; Shift: finer, Ctrl: coarser, Esc: back");
	line("Click", "Type it; 90/4 is worked out");
	line("Right click", "Copy, paste, back to the standard");
	heading("Everywhere");
	for (size_t i = 0; i < static_cast<size_t>(ActionId::Count); i++)
	{
		const ActionId id = static_cast<ActionId>(i);
		line(m_Workspace.Actions.KeysOf(id), m_Workspace.Actions[id].Name);
	}
	ImGui::EndChild();
	ImGui::End();
}

void Shell::DrawAbout()
{
	if (std::exchange(m_IsAboutOpen, false))
		ImGui::OpenPopup("about");
	if (!BeginQuestion("about", ProductName))
		return;
	ImGui::TextUnformatted("An engine and an editor for games in 2D and 3D.");
	ImGui::TextDisabled("%s", std::format("Version {}", ProductVersion).c_str());
	ImGui::TextDisabled("Its window is drawn with Dear ImGui %s, its words in Inter.", IMGUI_VERSION);
	constexpr const char* answers[] = {"Close"};
	if (Answers(answers) >= 0)
		ImGui::CloseCurrentPopup();
	EndQuestion();
}

} // namespace Engine::Editor::Ui
