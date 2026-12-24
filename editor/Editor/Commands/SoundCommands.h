#pragma once
#include "Editor/Commands/CommandRegistry.h"
#include "Engine/Audio/Sound.h"

namespace Engine::Editor
{

class Session;

// Sound.Play, Stop, Read, SetGroup, Levels, Check. The session has to outlive the registry.
void AddSoundCommands(CommandRegistry& commands, Session& session);

Json DescribeSound(const Sound& sound); // Its length, and how loud it is if it is held.

} // namespace Engine::Editor
