#include "Engine/Game/EngineTypes.h"

#include "Engine/Render/Components.h"
#include "Engine/World/Transform.h"

namespace Engine
{

template <class T>
static void Add(ComponentRegistry& components)
{
	[[maybe_unused]] const bool isAdded = components.Add<T>().IsOk();
	assert(isAdded);
}

void AddEngineComponents(ComponentRegistry& components)
{
	Add<Transform>(components);
	AddRenderComponents(components);
}

std::vector<System> MakeEngineSystems()
{
	return {}; // Scripts and physics come with milestone 5.
}

} // namespace Engine
