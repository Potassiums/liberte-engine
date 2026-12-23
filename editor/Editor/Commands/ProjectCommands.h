#pragma once
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

// Project.Create, Open, Save, Set, Read, Describe; Scene.New, Open, Save. The session has to outlive the registry.
void AddProjectCommands(CommandRegistry& commands, Session& session);

// An error if the project's settings or the scene have unsaved changes and the command may not discard them.
Result<void> CheckNothingIsLost(const Session& session, bool mayDiscard, std::string_view command);

} // namespace Engine::Editor
