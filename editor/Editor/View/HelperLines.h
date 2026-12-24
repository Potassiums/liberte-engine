#pragma once
// What cameras and lamps would never show of themselves: how much a camera sees, how far a lamp shines, and
// from where to where a sound gets weaker.
#include "Engine/Render/SceneRenderer.h"

namespace Engine
{

class World;

}

namespace Engine::Editor
{

// Of one entity; nothing if it is none of these. `aspect`: of the picture a camera is for, width by height.
void AppendHelperLines(
	const World& world, Entity entity, AnimationPlayer& animations, float aspect, std::vector<RenderLine>& lines);

} // namespace Engine::Editor
