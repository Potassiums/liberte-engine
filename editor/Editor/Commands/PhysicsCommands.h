#pragma once
// The commands around what is solid: fitting colliders to what one sees, and asking what is where and what touches
// what.
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

void AddPhysicsCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
