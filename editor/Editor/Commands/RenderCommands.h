#pragma once
// Commands that draw.

namespace Engine::Editor
{

class CommandRegistry;
class Session;

void AddRenderCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
