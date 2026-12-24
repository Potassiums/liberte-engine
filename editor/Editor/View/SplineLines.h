#pragma once
// Splines are nothing that a camera sees: how the editor shows them, and which one the pointer is at.
#include "Editor/View/ViewCamera.h"
#include "Engine/Math/Bounds.h"
#include "Engine/Render/SceneRenderer.h"

#include <functional>
#include <optional>

namespace Engine
{

class World;

}

namespace Engine::Editor
{

// Of one entity; nothing if it has none. `width` in pixels.
void AppendSplineLines(const World& world, Entity entity, vec4 color, float width, std::vector<RenderLine>& lines);
Bounds BoundsOfSplines(const World& world, Entity entity); // In the world.

struct SplineHit
{
	Entity Thing = Entity::None;
	float Distance = 0; // From the eye, in metres.
};
// The one nearest to the pointer that is no farther from it than `within`, in pixels of the picture.
std::optional<SplineHit> FindSpline(const World& world, const ViewPicture& picture, vec2 pointer, float within,
	const std::function<bool(Entity)>& isIn = {});

} // namespace Engine::Editor
