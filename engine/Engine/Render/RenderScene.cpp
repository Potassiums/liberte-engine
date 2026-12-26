#include "Engine/Render/RenderScene.h"

#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <algorithm>
#include <cmath>

namespace Engine
{

static vec3 Ahead(const mat4& matrix)
{
	const vec3 direction = -vec3(matrix[2]);
	const float length = glm::length(direction);
	return length > 0 ? direction / length : vec3(0, 0, -1);
}

RenderScene GatherScene(const World& world, AnimationPlayer& player)
{
	RenderScene scene;
	GatherScene(world, player, scene);
	return scene;
}

void GatherScene(const World& world, AnimationPlayer& player, RenderScene& scene)
{
	scene.Things.clear();
	scene.Flats.clear();
	scene.Particles.clear();
	scene.Characters.clear();
	scene.Lights.clear();
	scene.Background = {};
	scene.Air.reset();
	scene.Effects = {};
	// Where the entities above the present one are, so that each has only its own place to add. The first is the world.
	struct Above
	{
		mat4 Place{1.0f};
		int Character = -1;
	};
	std::vector<Above> path(1);
	const World::Lookup<Transform> transforms(world);
	const World::Lookup<Animator> animators(world);
	const World::Lookup<JointAttachment> attachments(world);
	const World::Lookup<MeshRenderer> renderers(world);
	const World::Lookup<EditableMesh> editedMeshes(world);
	const World::Lookup<DirectionalLight> suns(world);
	const World::Lookup<PointLight> points(world);
	const World::Lookup<SpotLight> spots(world);
	const World::Lookup<TileMap> maps(world);
	const World::Lookup<SpriteRenderer> sprites(world);
	const World::Lookup<ParticleSource> particles(world);
	const World::Lookup<Sky> skies(world);
	const World::Lookup<Atmosphere> atmospheres(world);
	const World::Lookup<PostEffects> allEffects(world);
	// By the order of the outliner, so that the same scene gives the same picture whatever was done to get there.
	bool hasSky = false, hasEffects = false;
	uint32_t order = 0;
	for (const auto& [entity, depth] : world.Outline())
	{
		path.resize(depth + 2);
		Above& here = path[depth + 1];
		here = path[depth];
		const RenderCharacter* above =
			here.Character < 0 ? nullptr : &scene.Characters[static_cast<size_t>(here.Character)];
		const JointAttachment* attached = attachments.TryGet(entity);
		const bool isPlain = attached && !attached->Target && !attached->SkipRotation;
		const int joint = above && isPlain ? player.JointOf(world, entity, *above->Joints) : -1;
		if (attached && !isPlain) // It can be on one that comes later here.
			here.Place = WorldMatrix(world, entity, player);
		else if (joint >= 0)
			here.Place = MultiplyPlaces(above->WorldFromModel, above->Places[static_cast<size_t>(joint)]);
		else if (const Transform* transform = transforms.TryGet(entity))
			here.Place = depth == 0 ? LocalMatrix(*transform) : MultiplyPlaces(here.Place, LocalMatrix(*transform));
		if (const Animator* animator = animators.TryGet(entity))
		{
			RenderCharacter character{.WorldFromModel = here.Place};
			character.Joints = player.PlaceJoints(*animator, character.Places, here.Place);
			here.Character = character.Joints ? static_cast<int>(scene.Characters.size()) : -1;
			if (character.Joints)
				scene.Characters.push_back(std::move(character));
		}

		const auto* renderer = renderers.TryGet(entity);
		const auto* sun = suns.TryGet(entity);
		const auto* point = points.TryGet(entity);
		const auto* spot = spots.TryGet(entity);
		if (renderer || sun || point || spot)
		{
			const mat4& place = here.Place;
			const vec3 position(place[3]);
			const EditableMesh* edited = renderer && !renderer->Mesh ? editedMeshes.TryGet(entity) : nullptr;
			if (renderer && (renderer->Mesh || (edited && !edited->Content->IsEmpty())))
				scene.Things.push_back({entity, place, renderer, edited, here.Character, order++});
			if (sun)
			{
				RenderLight light{.Source = entity};
				light.Direction = Ahead(place);
				light.Color = sun->Color * sun->Intensity;
				light.CastsShadows = sun->CastsShadows;
				light.ShadowSoftness = sun->ShadowSoftness;
				light.ShadowDistance = sun->ShadowDistance;
				scene.Lights.push_back(light);
			}
			if (point)
			{
				RenderLight light{.Source = entity};
				light.Kind = RenderLight::LightKind::Point;
				light.Position = position;
				light.Color = point->Color * point->Intensity;
				light.Range = point->Range;
				light.CastsShadows = point->CastsShadows;
				light.ShadowSoftness = point->ShadowSoftness;
				scene.Lights.push_back(light);
			}
			if (spot)
			{
				RenderLight light{.Source = entity};
				light.Kind = RenderLight::LightKind::Spot;
				light.Position = position;
				light.Direction = Ahead(place);
				light.Color = spot->Color * spot->Intensity;
				light.Range = spot->Range;
				light.InnerAngle = glm::radians(spot->InnerAngle);
				light.OuterAngle = glm::radians(spot->OuterAngle);
				light.CastsShadows = spot->CastsShadows;
				light.ShadowSoftness = spot->ShadowSoftness;
				scene.Lights.push_back(light);
			}
		}
		if (const auto* map = maps.TryGet(entity); map && !map->Chunks.empty())
			scene.Flats.push_back({.Source = entity, .WorldFromLocal = here.Place, .Map = map, .Order = order++});
		if (const auto* sprite = sprites.TryGet(entity))
			scene.Flats.push_back({.Source = entity, .WorldFromLocal = here.Place, .Sprite = sprite, .Order = order++});
		if (const auto* source = particles.TryGet(entity); source && source->Effect)
			scene.Particles.push_back({.Source = entity,
				.Id = world.IdOf(entity),
				.World = world.Number(),
				.WorldFromLocal = here.Place,
				.Component = source,
				.Seed = source->Seed != 0 ? static_cast<uint64_t>(source->Seed) : world.IdOf(entity).Value,
				.Order = order++});
		if (const auto* sky = skies.TryGet(entity); sky && !hasSky)
		{
			scene.Background = *sky;
			hasSky = true;
		}
		if (const auto* atmosphere = atmospheres.TryGet(entity); atmosphere && !scene.Air)
			scene.Air = *atmosphere;
		if (const auto* effects = allEffects.TryGet(entity); effects && !hasEffects)
		{
			scene.Effects = *effects;
			hasEffects = true;
		}
	}
	std::erase_if(scene.Lights, [](const RenderLight& light) { return light.Color == vec3(0); });
}

RenderCamera CameraOf(const World& world, Entity entity, AnimationPlayer& player)
{
	const Placement place = FromMatrix(WorldMatrix(world, entity, player));
	return {place.Position, place.Rotation, *world.TryGet<Camera>(entity)};
}

RenderCamera AlignToPixels(const RenderCamera& camera, uvec2 size)
{
	RenderCamera out = camera;
	if (camera.Lens.Kind != Projection::Orthographic || camera.Lens.PixelsPerMetre <= 0 || size.x == 0 || size.y == 0)
		return out;
	const float whole = static_cast<float>(size.y) / (camera.Lens.Height * camera.Lens.PixelsPerMetre);
	const float step = 1 / (std::max(std::round(whole), 1.0f) * camera.Lens.PixelsPerMetre); // Metres to a pixel.
	out.Lens.Height = static_cast<float>(size.y) * step;
	// An odd number of pixels has the middle of one in its middle, an even one the edge between two.
	const auto align = [&](vec3 axis, uint32_t pixels)
	{
		const float at = glm::dot(camera.Position, axis), odd = pixels % 2 == 1 ? 0.5f : 0.0f;
		out.Position += axis * ((std::round(at / step - odd) + odd) * step - at);
	};
	align(camera.Rotation * vec3(1, 0, 0), size.x);
	align(camera.Rotation * vec3(0, 1, 0), size.y);
	return out;
}

Entity FindCamera(const World& world)
{
	Entity best = Entity::None;
	int priority = 0;
	const World::Lookup<Camera> cameras(world);
	for (const auto& [entity, _] : world.Outline())
	{
		const Camera* camera = cameras.TryGet(entity);
		if (!camera || (best != Entity::None && camera->Priority <= priority))
			continue;
		best = entity;
		priority = camera->Priority;
	}
	return best;
}

RenderCamera CameraAround(const Bounds& bounds, float aspect)
{
	RenderCamera camera;
	camera.Rotation = FromEulerDegrees({-25, 35, 0});
	const float radius = bounds.IsEmpty() ? 1.0f : std::max(glm::length(bounds.HalfSize()), 0.01f);
	const float half = glm::radians(camera.Lens.FieldOfView) * 0.5f;
	const float narrow = std::atan(std::tan(half) * std::min(aspect, 1.0f));
	const float distance = radius / std::sin(narrow);
	camera.Position = (bounds.IsEmpty() ? vec3(0) : bounds.Center()) + camera.Rotation * vec3(0, 0, distance);
	camera.Lens.Near = std::clamp((distance - radius) * 0.5f, 0.001f, 0.1f);
	return camera;
}

RenderCamera CameraBefore(const Bounds& bounds, float aspect)
{
	RenderCamera camera;
	camera.Lens.Kind = Projection::Orthographic;
	if (bounds.IsEmpty())
		return camera;
	const vec3 size = bounds.HalfSize() * 2.0f;
	camera.Lens.Height = std::max({size.y, size.x / aspect, 0.01f}) * 1.05f;
	camera.Position = vec3(vec2(bounds.Center()), bounds.Max.z + 1);
	return camera;
}

mat4 ViewMatrix(const RenderCamera& camera)
{
	return glm::mat4_cast(glm::conjugate(camera.Rotation)) * glm::translate(mat4(1.0f), -camera.Position);
}

mat4 ProjectionMatrix(const Camera& lens, float aspect, float farthest)
{
	if (lens.Kind == Projection::Perspective)
		return PerspectiveReversed(glm::radians(lens.FieldOfView), aspect, lens.Near);
	mat4 matrix(1.0f);
	matrix[0][0] = 2 / (lens.Height * aspect);
	matrix[1][1] = 2 / lens.Height;
	matrix[2][2] = 1 / (farthest - lens.Near);
	matrix[3][2] = farthest / (farthest - lens.Near);
	return matrix;
}

} // namespace Engine
