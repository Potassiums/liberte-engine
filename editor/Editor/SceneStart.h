#pragma once
// What a new scene begins with.
#include "Engine/World/World.h"

namespace Engine::Editor
{

enum class SceneStart : uint8_t
{
	Empty,
	Flat,
};
void Describe(EnumBuilder<SceneStart>& type);

// The world has to be empty and to know the engine's components.
void Begin(World& world, SceneStart start);

} // namespace Engine::Editor
