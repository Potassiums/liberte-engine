#pragma once
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

// Entity.Find, Entity.Read, Component.Types: what is in the world that is shown, and what can be. The session has to
// outlive the registry.
void AddEntityQueries(CommandRegistry& commands, const Session& session);

} // namespace Engine::Editor
