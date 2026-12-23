#pragma once
#include "Editor/Commands/CommandRegistry.h"

namespace Engine
{
class AnimationPlayer;
}

namespace Engine::Editor
{

// Entity.Create, Delete, Rename, Reparent, Duplicate; Component.Add, Remove, Set.
// `animations` tells where the joints are that entities hang on.
void AddEntityCommands(CommandRegistry& commands, AnimationPlayer& animations);

} // namespace Engine::Editor
