#pragma once
// Folders and files of the project as they lie on the disk: making, moving, copying and deleting them.

namespace Engine::Editor
{

class CommandRegistry;
class Session;

void AddFileCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
