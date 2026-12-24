#pragma once
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

// Shaders made of nodes: which nodes there are, and everything that the Shader Editor does with them.
void AddShaderCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
