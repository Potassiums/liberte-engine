#pragma once

namespace Engine::Editor
{

class CommandRegistry;
class Session;

void AddScriptCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
