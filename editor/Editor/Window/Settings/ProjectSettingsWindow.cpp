#include "Editor/Window/Settings/ProjectSettingsWindow.h"

#include "Editor/Window/ScriptEditorMenu.h"
#include "Editor/Window/Settings/ListRow.h"
#include "Engine/Core/File.h"

#include <imgui_internal.h>

#include <algorithm>
#include <format>
#include <utility>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_NameWidth = 150, s_FootHeight = 40;

void Set(Workspace& workspace, const char* path, Json value)
{
	workspace.Run("Project.Set", Json::MakeObject({{"Values", Json::MakeObject({{path, std::move(value)}})}}),
		{.MergeKey = workspace.DragKey()});
}

} // namespace

std::string ProjectSettingsWindow::Name()
{
	return PanelName("Project Settings");
}

void ProjectSettingsWindow::Draw(Workspace& workspace)
{
	if (!workspace.Edited.Project())
		IsOpen = false;
	if (!IsOpen)
	{
		m_WasInUse = false;
		return;
	}
	const ImGuiViewport* screen = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(screen->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
	ImGui::SetNextWindowSize(
		{std::min(Pixels(760), screen->Size.x - Pixels(40)), std::min(Pixels(560), screen->Size.y - Pixels(80))},
		ImGuiCond_Appearing);
	ImGui::SetNextWindowSizeConstraints({Pixels(560), Pixels(260)}, {FLT_MAX, FLT_MAX});
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	const bool isSeen = ImGui::Begin(Name().c_str(), &IsOpen,
		ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::PopStyleVar();
	PanelIcon(Icon::Gear);
	if (!isSeen)
	{
		ImGui::End();
		return;
	}
	// Files may have come or gone while somebody was elsewhere.
	const bool isInUse = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
	if (isInUse && !std::exchange(m_WasInUse, isInUse))
	{
		m_Scenes = ScenesOf(workspace.Edited);
		workspace.Edited.Plugins().Look(workspace.Edited.ProjectFolder());
	}
	m_WasInUse = isInUse;

	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	const float left = Pixels(170), height = ImGui::GetContentRegionAvail().y - Pixels(s_FootHeight);
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Side);
	ImGui::BeginChild("pages", {left, height});
	ImGui::PopStyleColor();
	DrawPages(workspace, left);
	ImGui::EndChild();
	ImGui::SameLine();
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Panel);
	// Each page is scrolled for itself.
	ImGui::BeginChild(
		std::format("page {}", static_cast<int>(m_Page)).c_str(), {0, height}, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::PopStyleColor();
	ImGui::BeginDisabled(!workspace.IsEditing() && m_Page != Page::ScriptEditor);
	switch (m_Page)
	{
	case Page::Game:
		DrawGame(workspace);
		break;
	case Page::Input:
		m_Input.Draw(workspace);
		break;
	case Page::CollisionLayers:
		m_Layers.Layers = &workspace.Edited.Project()->CollisionLayers;
		m_Layers.Draw();
		break;
	case Page::Audio:
		DrawAudio(workspace);
		break;
	case Page::Plugins:
		DrawPlugins(workspace);
		break;
	case Page::ScriptEditor:
		DrawScriptEditor(workspace);
		break;
	}
	ImGui::EndDisabled();
	ImGui::Dummy({1, Pixels(12)});
	if (m_Page == Page::Audio)
		DragNamesWidth(workspace.Settings().NamesWidth);
	ImGui::EndChild();
	DrawFoot(workspace);
	ImGui::PopStyleVar();
	m_Input.DrawQuestion(workspace);
	ImGui::End();

	m_Input.CarryOut(workspace);
	m_Layers.CarryOut(workspace);
	m_Rows.CarryOut();
}

void ProjectSettingsWindow::DrawPages(Workspace& workspace, float width)
{
	constexpr std::array pages = {std::pair("Game", Icon::Play), std::pair("Input", Icon::Keys),
		std::pair("Collision Layers", Icon::Layers), std::pair("Audio", Icon::Sound), std::pair("Plugins", Icon::Nodes),
		std::pair("Script Editor", Icon::Code)};
	ImGui::Dummy({1, Pixels(8)});
	for (size_t i = 0; i < pages.size(); i++)
	{
		ImGui::SetCursorPosX(Pixels(8));
		if (!ChoiceRow(std::format("{}##page", pages[i].first).c_str(), pages[i].second,
				i == static_cast<size_t>(m_Page), {}, width - Pixels(16)))
			continue;
		m_Page = static_cast<Page>(i);
		workspace.StayAwake();
	}
}

void ProjectSettingsWindow::DrawFoot(Workspace& workspace)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x, top = ImGui::GetCursorScreenPos().y,
				y = top + (Pixels(s_FootHeight) - FieldHeight()) / 2, width = Pixels(120);
	const bool isModified = workspace.Edited.IsProjectModified();
	window->DrawList->AddRectFilled({left, top}, {right, top + 1}, s_Colors.Line);
	TextIn(window->DrawList, {left + Pixels(12), y}, {right - width - Pixels(20), y + FieldHeight()},
		m_Page == Page::ScriptEditor ? "Kept at once, on this computer"
		: !workspace.IsEditing()     ? "They cannot be changed while a game is played"
		: isModified                 ? "Changed, and not in Project.json yet"
									 : "A game that is started has them as they are here",
		s_Colors.Dim);
	ImGui::SetCursorScreenPos({right - width - Pixels(10), y});
	if (Button("Save Settings", Icon::Save,
			{.IsEnabled = isModified && workspace.IsEditing(), .IsFlat = false, .Width = width},
			"Writes Project.json. The scene is not saved with it"))
		workspace.Run("Project.Save");
}

void ProjectSettingsWindow::DrawGame(Workspace& workspace)
{
	const ProjectSettings& settings = *workspace.Edited.Project();
	std::vector<std::pair<const char*, Json>> changes; // Later: the settings are read on the way.
	ImGui::Dummy({1, Pixels(4)});
	{
		ListRow row(4);
		row.Words("Name", s_Colors.Text, s_NameWidth);
		std::string name = settings.Name;
		if (TextField("##project name", name, row.Rest()))
			changes.emplace_back("Name", name);
		Hint("What the game is called");
	}
	{
		ListRow row(4);
		row.Words("Start Scene", s_Colors.Text, s_NameWidth);
		std::vector<std::string> choices = {"None"};
		choices.insert(choices.end(), m_Scenes.begin(), m_Scenes.end());
		int index = 0;
		if (!settings.StartScene.empty())
		{
			const auto found = std::ranges::find(m_Scenes, settings.StartScene);
			index = static_cast<int>(found - m_Scenes.begin()) + 1;
			if (found == m_Scenes.end())
				choices.push_back(settings.StartScene + " (there is no such file)");
		}
		if (ChoiceField("##start scene", index, choices, row.Rest()))
			changes.emplace_back("StartScene", index == 0 ? std::string() : m_Scenes[static_cast<size_t>(index) - 1]);
		Hint("The scene that an exported game begins with");
	}
	bool isDone = !changes.empty(); // Each of these two is finished at once, and a step of its own.
	{
		ListRow row(4);
		row.Words("Steps per Second", s_Colors.Text, s_NameWidth);
		double steps = settings.StepsPerSecond;
		const Edit edit = NumberField("##steps per second", steps,
			{.Low = 1, .High = 1000, .Step = 1, .HasBar = false, .IsWhole = true}, row.Left(110));
		Hint("How often the simulation takes a step, whatever the frame rate is");
		if (edit.IsChanged || edit.IsTakenBack)
			changes.emplace_back("StepsPerSecond", static_cast<int>(steps));
		isDone |= edit.IsDone || edit.IsTakenBack;
	}
	for (auto& [path, value] : changes)
		Set(workspace, path, std::move(value));
	if (isDone)
		workspace.EndDrag();
}

void ProjectSettingsWindow::DrawAudio(Workspace& workspace)
{
	static const AudioSettings standard;
	m_Rows.Draw(workspace,
		{.Name = "ProjectAudio",
			.What = &TypeOf<AudioSettings>(),
			.Values = {&workspace.Edited.Project()->Audio},
			.Standard = &standard,
			.Set =
				[&workspace](const PropertyChange& change)
			{
				Json values = Json::MakeObject();
				for (const Json::Member& each : change.Values.AsObject())
					values.Set("Audio." + each.Name, each.Value);
				if (!values.AsObject().empty())
					workspace.Run("Project.Set", Json::MakeObject({{"Values", std::move(values)}}),
						{.MergeKey = workspace.DragKey()});
				if (change.IsDone)
					workspace.EndDrag();
			}},
		{});
}

void ProjectSettingsWindow::DrawPlugins(Workspace& workspace)
{
	WrappedText("A plugin is a program that runs with all your rights. Use only those you trust.", s_Colors.Dim);
	const std::vector<PluginStatus> all = workspace.Edited.Plugins().List();
	for (const PluginStatus& plugin : all)
		DrawPlugin(workspace, plugin);
	if (!all.empty())
		return;
	std::string text = "No plugins were found. They are looked for in";
	for (const std::filesystem::path& place : workspace.Edited.Plugins().Places(workspace.Edited.ProjectFolder()))
		text += "\n" + PathToUtf8(place);
	WrappedText(text.c_str(), s_Colors.Text);
}

void ProjectSettingsWindow::DrawPlugin(Workspace& workspace, const PluginStatus& plugin)
{
	const PluginManifest& manifest = plugin.Manifest;
	const LoadedPlugin* loaded = workspace.Edited.Plugins().Find(plugin.Id);
	const bool hasSettings = loaded && loaded->Settings.contains(SettingsScope::Project),
			   isOpen = hasSettings && m_Unfolded.contains(plugin.Id);
	{
		ListRow row;
		const float fold = row.Left(20);
		if (hasSettings && FoldButton(std::format("##{} settings", plugin.Id).c_str(), isOpen, fold))
		{
			if (isOpen)
				m_Unfolded.erase(plugin.Id);
			else
				m_Unfolded.insert(plugin.Id);
		}
		row.Left(20);
		bool isUsed = plugin.IsUsed;
		if (CheckBox(std::format("##use {}", plugin.Id).c_str(), isUsed))
			// Later, because it may take away what is drawn here.
			m_Rows.Later([&workspace, id = plugin.Id, isUsed]
				{ workspace.Run("Plugin.Use", Json::MakeObject({{"Plugin", id}, {"IsUsed", isUsed}})); });
		Hint(isUsed ? "The project uses it" : "The project does without it");
		row.Words(manifest.Name.empty() ? plugin.Id : manifest.Name, s_Colors.Text, 170);
		row.Words(manifest.Version, s_Colors.Dim, 50);
		row.Words(manifest.Note, s_Colors.Dim);
	}
	if (!plugin.Problem.empty())
		WrappedText(plugin.Problem.c_str(), s_Colors.Bad, 44);
	for (const std::string& failure : plugin.Failures)
		WrappedText(failure.c_str(), s_Colors.Warning, 44);
	if (isOpen)
		DrawPluginSettings(workspace, *loaded);
}

void ProjectSettingsWindow::DrawScriptEditor(Workspace& workspace)
{
	WrappedText("Your own choice, for all projects. Others who work on this one have theirs.", s_Colors.Dim);
	const Preferences& settings = workspace.Settings();
	ListRow row(4);
	row.Words("Open Scripts In", s_Colors.Text, s_NameWidth);
	const std::string name =
		settings.ScriptEditor == TextEditor::Automatic ? "Automatic" : NameOfScriptEditor(settings);
	if (Button(std::format("{}###script editor", name).c_str(), Icon::None,
			{.IsFlat = false, .Opens = true, .Width = row.Left(220)},
			"A double click on a script opens it there, and so does a mistake in the Output Log"))
		ImGui::OpenPopup("script editors");
	if (BeginPopupMenu("script editors", {ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + Pixels(2)}))
	{
		ScriptEditorItems(workspace);
		EndPopupMenu();
	}
}

void ProjectSettingsWindow::DrawPluginSettings(Workspace& workspace, const LoadedPlugin& plugin)
{
	const PluginSettings& settings = plugin.Settings.at(SettingsScope::Project);
	if (!settings.Problem.empty())
	{
		WrappedText(std::format("What the project has set for it cannot be read: {}", settings.Problem).c_str(),
			s_Colors.Bad, 44);
		return; // To change one of them would lose the others.
	}
	const Type& type = settings.Value.GetType();
	const AnyValue standard(type);
	m_Rows.Draw(workspace,
		{.Name = plugin.Id,
			.What = &type,
			.Values = {settings.Value.Data()},
			.Standard = standard.Data(),
			.Set =
				[&workspace, id = plugin.Id](const PropertyChange& change)
			{
				if (!change.Values.AsObject().empty())
					workspace.Run("Plugin.SetForProject", Json::MakeObject({{"Plugin", id}, {"Values", change.Values}}),
						{.MergeKey = workspace.DragKey()});
				if (change.IsDone)
					workspace.EndDrag();
			},
			.Depth = 2},
		{});
}

} // namespace Engine::Editor::Ui
