#pragma once
// What can be done with an Atmosphere beyond setting its fields: asking what stands where, and placing the sun.

namespace Engine::Editor
{

class CommandRegistry;
class Session;

void AddAtmosphereCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
