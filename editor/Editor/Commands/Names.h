#pragma once
// Names for what is new.
#include "Engine/World/World.h"

#include <string>

namespace Engine::Editor
{

// "Cube", and if there is one already "Cube 2".
std::string FreeName(const World& world, const std::string& name);

} // namespace Engine::Editor
