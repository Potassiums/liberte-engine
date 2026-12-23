#pragma once
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

// Edit.Undo, Redo, BeginGroup, EndGroup, CancelGroup, History. The session has to outlive the registry.
void AddSessionCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
