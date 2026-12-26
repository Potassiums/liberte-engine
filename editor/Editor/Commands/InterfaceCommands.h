#pragma once
// Commands that make the interface of a game and say where its parts lie. How they look are fields of components like
// any others.
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

void AddInterfaceCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
