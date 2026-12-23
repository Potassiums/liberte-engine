#pragma once
#include <cstdint>

namespace Engine
{

// Names an entity of one world while it lives. Quick to use and to compare, but good for this run only: what is saved
// is its EntityId. The handle of a destroyed entity stays invalid even after its slot has been used again.
enum class Entity : uint32_t
{
	None = 0xFFFFFFFF,
};

} // namespace Engine
