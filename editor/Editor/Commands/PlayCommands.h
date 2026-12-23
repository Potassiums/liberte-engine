#pragma once
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

// Play.Start, Stop, Pause, Resume, Step, Press, MovePointer, Read. The session has to outlive the registry.
void AddPlayCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
