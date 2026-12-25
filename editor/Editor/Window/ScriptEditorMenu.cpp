#include "Editor/Window/ScriptEditorMenu.h"

#include "Editor/Window/Widgets.h"
#include "Engine/Core/File.h"

#include <imgui.h>

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

struct Choice
{
	TextEditor Which;
	const char* Name;
};
constexpr Choice s_Choices[] = {{TextEditor::VisualStudioCode, "Visual Studio Code"},
	{TextEditor::VisualStudio, "Visual Studio"}, {TextEditor::Rider, "Rider"}};

// Looked for when a menu opens and not in each of its pictures.
std::array<bool, std::size(s_Choices)> s_IsThere;

} // namespace

std::string NameOfScriptEditor(const Preferences& settings)
{
	for (const Choice& choice : s_Choices)
		if (choice.Which == settings.ScriptEditor)
			return choice.Name;
	if (settings.ScriptEditor == TextEditor::Other && !settings.ScriptProgram.empty())
		return PathToUtf8(PathFromUtf8(settings.ScriptProgram).stem());
	return "Text Editor";
}

bool ScriptEditorItems(Workspace& workspace)
{
	Preferences& settings = workspace.Settings();
	if (ImGui::IsWindowAppearing())
		for (size_t i = 0; i < std::size(s_Choices); i++)
			s_IsThere[i] = !workspace.Dialogs.HasEditor || workspace.Dialogs.HasEditor(s_Choices[i].Which);
	bool isChosen = false;
	const auto choose = [&](TextEditor which)
	{
		settings.ScriptEditor = which;
		isChosen = true;
	};
	if (MenuItem("Automatic", Icon::None, nullptr, settings.ScriptEditor == TextEditor::Automatic))
		choose(TextEditor::Automatic);
	Hint("What this computer has for .lua files, else a known editor");
	for (size_t i = 0; i < std::size(s_Choices); i++)
		if (MenuItem(s_Choices[i].Name, Icon::None, s_IsThere[i] ? nullptr : "not found",
				settings.ScriptEditor == s_Choices[i].Which, s_IsThere[i]))
			choose(s_Choices[i].Which);
	if (!settings.ScriptProgram.empty())
	{
		const std::string name = PathToUtf8(PathFromUtf8(settings.ScriptProgram).stem());
		if (MenuItem(std::format("{}###own script editor", name).c_str(), Icon::None, nullptr,
				settings.ScriptEditor == TextEditor::Other))
			choose(TextEditor::Other);
		Hint(settings.ScriptProgram);
	}
	if (workspace.Dialogs.AskForFiles && MenuItem("Another Program..."))
	{
		const std::vector<std::filesystem::path> found =
			workspace.Dialogs.AskForFiles("The program that scripts are opened in");
		if (!found.empty())
		{
			settings.ScriptProgram = PathToUtf8(found.front());
			choose(TextEditor::Other);
		}
	}
	return isChosen;
}

void OpenWithItems(Workspace& workspace, AssetId script)
{
	MenuHeading("Always Open Scripts In");
	if (ScriptEditorItems(workspace))
		workspace.OpenScript(script);
	const AssetEntry* entry = workspace.Edited.Assets().Find(script);
	if (!workspace.Dialogs.OpenWith || !entry)
		return;
	ImGui::Separator();
	if (MenuItem("Ask Windows, Only This Once..."))
		workspace.Dialogs.OpenWith(workspace.Edited.ProjectFolder() / PathFromUtf8(entry->Path));
}

} // namespace Engine::Editor::Ui
