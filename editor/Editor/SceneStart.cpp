#include "Editor/SceneStart.h"

#include "Engine/Physics/PhysicsComponents.h"
#include "Engine/Render/Components.h"
#include "Engine/World/Transform.h"

namespace Engine::Editor
{

void Describe(EnumBuilder<SceneStart>& type)
{
	type.Name("SceneStart");
	type.Value("Empty", SceneStart::Empty);
	type.Value("Flat", SceneStart::Flat,
		"For a 2D game: a Camera without perspective that looks straight at the plane of X and Y and sees 10 m of it "
		"from top to bottom, one colour behind it, no effects, so that pictures keep their exact colours, and "
		"PhysicsRules that are flat");
}

void Begin(World& world, SceneStart start)
{
	if (start == SceneStart::Empty)
		return;
	const Entity camera = world.Create("Camera");
	world.Add<Transform>(camera, {.Position = vec3(0, 0, 10)});
	world.Add<Camera>(camera, {.Kind = Projection::Orthographic, .Height = 10});
	const Entity look = world.Create("Background");
	world.Add<Sky>(look, {.Color = vec3(0.03f, 0.045f, 0.07f)});
	world.Add<PostEffects>(look, {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
	world.Add<PhysicsRules>(world.Create("Physics"), {.IsFlat = true});
}

} // namespace Engine::Editor
