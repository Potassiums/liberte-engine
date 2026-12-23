#pragma once
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

// What is selected, and where the editor looks at the scene from.
void AddViewCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
