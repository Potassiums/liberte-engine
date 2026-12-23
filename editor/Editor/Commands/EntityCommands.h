#pragma once
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

// Entity.Create, Delete, Rename, Reparent, Duplicate; Component.Add, Remove, Set.
void AddEntityCommands(CommandRegistry& commands);

} // namespace Engine::Editor
