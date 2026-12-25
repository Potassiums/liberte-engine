#pragma once
// Emitters that work, to begin with and to change.
#include "Engine/Particles/ParticleEffect.h"

namespace Engine
{

enum class EmitterStart : uint8_t
{
	Fountain,
	Fire,
	Smoke,
	Sparks,
	Explosion,
	Dust,
	Shards,
	Empty,
	Count
};
void Describe(EnumBuilder<EmitterStart>& type);

ParticleEmitter MakeEmitter(EmitterStart start); // Its Name is that of the start.

} // namespace Engine
