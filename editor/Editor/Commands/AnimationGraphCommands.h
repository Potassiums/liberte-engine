#pragma once
// Building what characters do: the nodes, states, transitions and parameters of Animation Graphs.

namespace Engine::Editor
{

class CommandRegistry;
class Session;

void AddAnimationGraphCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
