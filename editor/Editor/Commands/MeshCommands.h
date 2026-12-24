#pragma once
// The commands behind Modelling Mode: bodies by measures, by outlines and by cubes, cutting them out of each other, and
// lines.
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

void AddMeshCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
