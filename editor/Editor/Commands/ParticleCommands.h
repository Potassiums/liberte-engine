#pragma once
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

// Particles.Modules, AddEmitter, AddModule, SetModule. Everything else of an effect is changed by Asset.Set.
void AddParticleCommands(CommandRegistry& commands);

} // namespace Engine::Editor
