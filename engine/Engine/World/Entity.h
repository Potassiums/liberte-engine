#pragma once
#include <cstdint>

namespace Engine
{

// Names an entity of one world while it lives. Quick to use and to compare, but good for this run only: what is saved
// is its EntityId. The handle of a destroyed entity stays invalid even after its slot has been used again: half of it
// is the slot, and the other half counts how often that was used. With fewer bits a game that makes one bullet in every
// step would come back to the same handle after a minute.
enum class Entity : uint64_t
{
	None = 0xFFFFFFFFFFFFFFFF,
};

} // namespace Engine
