#pragma once
// Lines around everything that is solid in a world, to be drawn over a picture of it. They come from the same sizes as
// the bodies in a game do.
#include "Editor/View/SceneShapes.h"
#include "Engine/Render/SceneRenderer.h"

namespace Engine::Editor
{

inline constexpr vec4 SolidColor{0.43f, 0.82f, 0.48f, 0.9f};
inline constexpr vec4 TriggerColor{0.94f, 0.80f, 0.30f, 0.9f};

// In a flat scene only outlines in the plane. What IsOneWay has an arrow the way it lets things through.
std::vector<RenderLine> LinesOfColliders(const World& world, SceneShapes& shapes, AnimationPlayer& animations);

} // namespace Engine::Editor
