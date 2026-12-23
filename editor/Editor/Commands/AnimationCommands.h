#pragma once
// What can be done with animations: reading and changing the keys of clips, and looking at what an Animator does.

namespace Engine::Editor
{

class CommandRegistry;
class Session;

void AddAnimationCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
