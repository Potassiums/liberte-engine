// What the window asks about scenes and projects, and its two windows of help.
#include "Editor/Desktop.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Shell.h"
#include "Editor/Window/ViewportPanel.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"

#include <imgui_stdlib.h>

#include <format>

namespace Engine::Editor::Ui
{

namespace
{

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
		ImGui::TextUnformatted(std::format("The scene {} has changes that are not saved.", NameOfScene()).c_str());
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
	if (!BeginQuestion("save as", "Save the scene as", 460))
		return;
	Session& session = m_Workspace.Edited;
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	Field(session.Project() ? "In the project's folder" : "Its whole path", m_SceneName, "Scenes/Main.scene");
	std::string path = m_SceneName;
	if (!path.empty() && !path.ends_with(".scene"))
		path += ".scene";
	const Result<std::filesystem::path> whole = session.FindFile(path);
	std::error_code code;
	const bool isOther = whole && *whole != session.ScenePath() && std::filesystem::exists(*whole, code);
	if (isOther)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, s_Colors.Warning);
		ImGui::TextUnformatted("There is a scene with this name already. It would be replaced.");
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
			if (m_Workspace.Run("Scene.Open", Json::MakeObject({{"Path", path}, {"DiscardChanges", true}})))
				m_WantsToFrame = true;
		});
}

void Shell::OpenProject(const std::filesystem::path& folder)
{
	WhenSaved(
		[this, folder]
		{
			Workspace& shared = m_Workspace;
			const std::optional<Json> opened = shared.Run(
				"Project.Open", Json::MakeObject({{"Folder", PathToUtf8(folder)}, {"DiscardChanges", true}}));
			if (!opened)
				return;
			m_WantsToCloseList = true;
			m_WantsToFrame = true;
			if (const size_t count = opened->Find("Problems")->AsArray().size())
				shared.Say(std::format("{} could not be read. The Output Log says more",
							   count == 1 ? "Something" : std::format("{} things", count)),
					LogLevel::Warning);
			// Where one was the last time, rather than where the game begins.
			const std::string last = shared.Known()->LastScene;
			std::error_code code;
			const Result<std::filesystem::path> scene = last.empty() ? Error{""} : shared.Edited.FindFile(last);
			if (scene && *scene != shared.Edited.ScenePath() && std::filesystem::exists(*scene, code))
				shared.Run("Scene.Open", Json::MakeObject({{"Path", last}, {"DiscardChanges", true}}));
		});
}

// Whoever opened it, the window or an agent.
void Shell::FollowProject()
{
	KnownProject* known = m_Workspace.Known();
	const Session& session = m_Workspace.Edited;
	if (known && !session.ScenePath().empty())
		known->LastScene = session.NameFile(session.ScenePath());
	if (known)
		known->Name = session.Project()->Name;
	if (!m_Workspace.SceneToOpen.empty())
		OpenScene(std::exchange(m_Workspace.SceneToOpen, {}));
	if (std::exchange(m_WantsToFrame, false))
		m_Viewport->Frame(m_Workspace, {});
}

void Shell::AskForNewProject()
{
	m_ProjectName = "My Game";
	if (m_ProjectFolder.empty())
	{
		// Beside the last one, if there is one.
		const std::vector<KnownProject>& known = m_Workspace.Settings().Projects;
		m_ProjectFolder = PathToUtf8(known.empty() ? DocumentsFolder() / (std::string(ProductFileName) + " projects")
												   : PathFromUtf8(known.front().Folder).parent_path());
	}
	m_AsksForProject = true;
	m_Problem.clear();
}

void Shell::DrawNewProject()
{
	if (std::exchange(m_AsksForProject, false))
		ImGui::OpenPopup("new project");
	if (!BeginQuestion("new project", "New project", 520))
		return;
	Workspace& shared = m_Workspace;
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	Field("Name", m_ProjectName);
	const bool canAsk = static_cast<bool>(shared.Dialogs.AskForFolder);
	Field("In the folder", m_ProjectFolder, "", canAsk ? Pixels(90) : 0);
	if (canAsk)
	{
		ImGui::SameLine(0, Pixels(8));
		if (Button("Browse...", Icon::None, {.IsFlat = false, .Width = Pixels(82)}))
			if (const auto folder = shared.Dialogs.AskForFolder("Where the project is to be made"))
				m_ProjectFolder = PathToUtf8(*folder);
	}
	ImGui::Dummy({1, Pixels(2)});
	ImGui::TextDisabled("It begins with");
	const float half = (ImGui::GetContentRegionAvail().x - Pixels(8)) / 2;
	const auto start = [&](SceneStart which, const char* name, Icon icon, const char* hint)
	{
		if (Button(name, icon, {.IsOn = m_ProjectStart == which, .IsFlat = false, .Width = half}, hint))
			m_ProjectStart = which;
	};
	start(SceneStart::Empty, "An Empty 3D Scene", Icon::Cube, "Nothing in it yet");
	ImGui::SameLine(0, Pixels(8));
	start(SceneStart::Flat, "An Empty 2D Scene", Icon::Picture, "With a camera that looks straight at it");
	const std::filesystem::path folder = PathFromUtf8(m_ProjectFolder) / PathFromUtf8(m_ProjectName);
	ImGui::Dummy({1, Pixels(2)});
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
	ImGui::TextDisabled("%s", std::format("It is made in {}", PathToUtf8(folder)).c_str());
	ImGui::PopTextWrapPos();
	ProblemLine(m_Problem);
	constexpr const char* answers[] = {"Create", "Cancel"};
	const bool isPossible = !m_ProjectName.empty() && !m_ProjectFolder.empty() &&
							m_ProjectName.find_first_of("/\\:*?\"<>|") == std::string::npos;
	const int answer = Answers(answers, isPossible);
	if (answer >= 0)
		ImGui::CloseCurrentPopup();
	EndQuestion();
	if (answer != 0)
		return;
	const char* const begins = m_ProjectStart == SceneStart::Flat ? "Flat" : "Empty";
	WhenSaved(
		[this, folder, begins]
		{
			const Result<Json> made = m_Workspace.Edited.Run(
				"Project.Create", Json::MakeObject({{"Folder", PathToUtf8(folder)}, {"Name", m_ProjectName},
									  {"Scene", begins}, {"DiscardChanges", true}}));
			if (made)
			{
				m_WantsToCloseList = true;
				m_WantsToFrame = true;
				m_Workspace.Say(std::format("Made {}", m_ProjectName));
				return;
			}
			m_Problem = made.GetError().Describe();
			m_AsksForProject = true;
		});
}

void Shell::DrawProjectList()
{
	if (m_IsProjectListOpen && !IsSettling())
	{
		m_IsProjectListOpen = false;
		m_WantsToCloseList = false;
		ImGui::OpenPopup("projects");
	}
	if (!BeginQuestion("projects", "Projects", 620))
		return;
	Workspace& shared = m_Workspace;
	std::vector<KnownProject>& projects = shared.Settings().Projects;
	if (projects.empty())
		ImGui::TextDisabled("None was opened here yet. Make one, or open one that you have.");
	const float height = Pixels(46);
	std::string toOpen, toForget;
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, Pixels(2)));
	ImGui::BeginChild("known projects", {0, std::min(float(projects.size()), 8.0f) * (height + Pixels(2)) + 1});
	for (const KnownProject& project : projects)
	{
		const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + ImGui::GetContentRegionAvail().x, at.y + height);
		ImDrawList* list = ImGui::GetWindowDrawList();
		ImGui::PushID(project.Folder.c_str());
		ImGui::SetNextItemAllowOverlap();
		if (ImGui::InvisibleButton("project", {end.x - at.x, height}))
			toOpen = project.Folder;
		NameItem(ImGui::GetItemID(), project.Name.c_str());
		const bool isHovered = ImGui::IsItemHovered();
		std::error_code code;
		const bool isThere = std::filesystem::exists(PathFromUtf8(project.Folder), code);
		list->AddRectFilled(at, end, isHovered ? s_Colors.HeaderHot : s_Colors.Tile, Pixels(4));
		DrawIcon(list, isThere ? Icon::Folder : Icon::Warning, {at.x + Pixels(12), at.y + (height - Pixels(20)) / 2},
			Pixels(20), isThere ? s_Colors.Dim : s_Colors.Warning);
		PushFace(Face::Strong);
		TextIn(list, {at.x + Pixels(44), at.y + Pixels(4)}, {end.x - Pixels(40), at.y + Pixels(24)}, project.Name,
			s_Colors.Bright);
		PopFace();
		TextIn(list, {at.x + Pixels(44), at.y + Pixels(23)}, {end.x - Pixels(40), end.y - Pixels(4)},
			isThere ? project.Folder : "Not there any more: " + project.Folder, s_Colors.Dim);
		ImGui::SetCursorScreenPos({end.x - Pixels(34), at.y + (height - FieldHeight()) / 2});
		if (Button("##forget", Icon::Close, {.Width = Pixels(26), .IconSize = 12, .IconColor = s_Colors.Faint},
				"Take it off this list. Nothing is deleted"))
			toForget = project.Folder;
		ImGui::SetCursorScreenPos({at.x, end.y + Pixels(2)});
		ImGui::PopID();
	}
	ImGui::Dummy({0, 0});
	ImGui::EndChild();
	ImGui::PopStyleVar();
	const bool canAsk = static_cast<bool>(shared.Dialogs.AskForFolder);
	const char* const withBrowsing[] = {"New Project...", "Open Another...", "Close"};
	const char* const withoutBrowsing[] = {"New Project...", "Close"};
	const std::span<const char* const> answers = canAsk ? std::span<const char* const>(withBrowsing) : withoutBrowsing;
	const int answer = Answers(answers);
	const bool isClosed = answer == static_cast<int>(answers.size()) - 1 || std::exchange(m_WantsToCloseList, false);
	if (isClosed || answer >= 0 || !toOpen.empty())
		ImGui::CloseCurrentPopup();
	EndQuestion();
	if (!toForget.empty())
		std::erase_if(projects, [&](const KnownProject& project) { return project.Folder == toForget; });
	if (!toOpen.empty())
		OpenProject(PathFromUtf8(toOpen));
	else if (answer == 0)
		AskForNewProject();
	else if (answer == 1 && canAsk)
		shared.Actions.Run(ActionId::OpenProject);
}

void Shell::DrawQuestions()
{
	DrawProjectList();
	DrawNewProject();
	DrawSaveAs();
	DrawUnsavedQuestion();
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
