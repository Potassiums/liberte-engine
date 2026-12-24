#pragma once
// The commands for flat games: cutting pictures into frames, and painting maps of tiles.
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

void AddSpriteCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
