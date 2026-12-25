#pragma once
// Making prefabs, putting copies of them into the scene, and what becomes of that which is different about a copy.
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

void AddPrefabCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
