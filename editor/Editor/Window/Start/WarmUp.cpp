#include "Editor/Window/Start/WarmUp.h"

#include "Editor/SceneStart.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/Components.h"
#include "Engine/Sky/Atmosphere.h"
#include "Engine/World/Transform.h"

#include <array>

namespace Engine::Editor::Ui
{

namespace
{

// Returns the last of them.
Entity PutShapes(World& world)
{
	const Entity camera = world.Create("Camera");
	world.Add<Transform>(camera, {.Position = vec3(0, 1, 6)});
	world.Add<Camera>(camera);
	const Entity sun = world.Create("Sun");
	world.Add<Transform>(sun, {.Rotation = FromEulerDegrees(vec3(-50, 30, 0))});
	world.Add<DirectionalLight>(sun);
	const Entity lamp = world.Create("Lamp");
	world.Add<Transform>(lamp, {.Position = vec3(0, 3, 1)});
	world.Add<PointLight>(lamp, {.CastsShadows = true});
	Entity shape = Entity::None;
	for (const char* name : {"Plane", "Cube", "Sphere"})
	{
		shape = world.Create(name);
		world.Add<Transform>(shape);
		world.Add<MeshRenderer>(shape, {.Mesh = BuiltInMesh(name)});
	}
	return shape;
}

} // namespace

Result<void> WarmUp(Session& session, const std::function<void(const LoadProgress& progress)>& follower)
{
	follower({.Step = LoadStep::Graphics});
	if (const Result<GraphicsDevice*> card = session.Card(); !card)
		return card.GetError();

	// What the editor shows over the picture has shaders as well.
	RenderOverlay marks;
	marks.HasGrid = true;
	marks.Lines.push_back({.From = vec3(-1, 0, 0), .To = vec3(1, 0, 0)});
	const std::array<std::function<RenderOverlay(World&)>, 3> pictures{
		[](World& world)
		{
			PutShapes(world);
			world.Add<Atmosphere>(world.Create("Sky"));
			return RenderOverlay{};
		},
		[&](World& world)
		{
			marks.MainOutlined = {PutShapes(world)};
			world.Add<Sky>(world.Create("Sky"));
			return marks;
		},
		[&](World& world)
		{
			Begin(world, SceneStart::Flat);
			const Entity sprite = world.Create("Sprite");
			world.Add<Transform>(sprite);
			world.Add<SpriteRenderer>(sprite);
			return RenderOverlay{};
		},
	};
	const size_t all = pictures.size() + 1;
	follower({.Step = LoadStep::Shaders, .All = all});
	const Result<SceneRenderer*> renderer = session.Renderer();
	if (!renderer)
		return renderer.GetError();
	for (size_t i = 0; i < pictures.size(); i++)
	{
		follower({.Step = LoadStep::Shaders, .Done = i + 1, .All = all});
		World world(session.Shown().Registry());
		const RenderOverlay overlay = pictures[i](world);
		RenderScene scene;
		GatherScene(world, (*renderer)->Animations(), scene);
		const RenderCamera eye = CameraOf(world, FindCamera(world), (*renderer)->Animations());
		const Result<Image> picture =
			(*renderer)->Picture(scene, RenderView{.Eye = eye, .Overlay = overlay}, uvec2(64, 48));
		if (!picture) // The project's own pictures will say it again, where it matters.
			Log::Warning("Render", "Nothing could be drawn beforehand. {}", picture.GetError().Describe());
	}
	return {};
}

} // namespace Engine::Editor::Ui
