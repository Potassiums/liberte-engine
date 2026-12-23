#pragma once
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

// Editor.State, Editor.Commands, Editor.Quit, Log.Read. The session has to outlive the registry.
void AddEditorCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
