#pragma once
// What the engine itself brings, the same for the editor and for an exported game.
#include "Engine/Game/Simulation.h"

namespace Engine
{

void AddEngineComponents(ComponentRegistry& components);
std::vector<System> MakeEngineSystems();

} // namespace Engine
