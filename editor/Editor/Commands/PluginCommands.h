#pragma once
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

// Plugin.List, Use, Reload, Read, SetForProject, SetForUser. The session has to outlive the registry.
void AddPluginCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
