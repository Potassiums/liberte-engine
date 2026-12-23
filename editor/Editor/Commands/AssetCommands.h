#pragma once
// Commands for what lies in the project's folder: models, materials, pictures.

namespace Engine::Editor
{

class CommandRegistry;
class Session;

void AddAssetCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
