#pragma once
// In which program scripts are opened: the user's own choice, which counts for every double click and every button.
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

std::string NameOfScriptEditor(const Preferences& settings); // "Rider"; "Text Editor" as long as nothing was chosen.
// The programs to choose from, as items of a menu that is open. True: one was chosen just now, and is remembered.
bool ScriptEditorItems(Workspace& workspace);
// The same for one script, which is opened with what is chosen, and the system's own question.
void OpenWithItems(Workspace& workspace, AssetId script);

} // namespace Engine::Editor::Ui
