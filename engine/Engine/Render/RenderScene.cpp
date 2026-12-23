#include "Engine/Render/RenderScene.h"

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
	// Where the entities above the present one are, so that each has only its own place to add.
	struct Above
	{
		Entity At = Entity::None;
		mat4 Place{1.0f};
		int Character = -1;
	};
	std::vector<Above> path{Above()};
	// By the order of the outliner, so that the same scene gives the same picture whatever was done to get there.
	bool hasSky = false, hasEffects = false;
	for (const Entity entity : world.InOrder())
	{
		while (path.back().At != world.ParentOf(entity))
			path.pop_back();
		Above here = path.back();
		here.At = entity;
		const RenderCharacter* above =
			here.Character < 0 ? nullptr : &scene.Characters[static_cast<size_t>(here.Character)];
		const int joint = above ? player.JointOf(world, entity, *above->Joints) : -1;
		if (joint >= 0)
			here.Place = MultiplyPlaces(above->WorldFromModel, above->Places[static_cast<size_t>(joint)]);
		else if (const Transform* transform = world.TryGet<Transform>(entity))
			here.Place = MultiplyPlaces(here.Place, LocalMatrix(*transform));
		if (const Animator* animator = world.TryGet<Animator>(entity))
		{
			RenderCharacter character{.WorldFromModel = here.Place};
			character.Joints = player.PlaceJoints(*animator, character.Places);
			here.Character = character.Joints ? static_cast<int>(scene.Characters.size()) : -1;
			if (character.Joints)
				scene.Characters.push_back(std::move(character));
		}
		path.push_back(here);

		const auto* renderer = world.TryGet<MeshRenderer>(entity);
		const auto* sun = world.TryGet<DirectionalLight>(entity);
		const auto* point = world.TryGet<PointLight>(entity);
		const auto* spot = world.TryGet<SpotLight>(entity);
		if (renderer || sun || point || spot)
		{
			const mat4& place = here.Place;
			const vec3 position(place[3]);
			if (renderer && renderer->Mesh)
				scene.Things.push_back({entity, place, renderer, here.Character});
			if (sun)
			{
				RenderLight light;
				light.Direction = Ahead(place);
				light.Color = sun->Color * sun->Intensity;
				light.CastsShadows = sun->CastsShadows;
				light.ShadowSoftness = sun->ShadowSoftness;
				light.ShadowDistance = sun->ShadowDistance;
				scene.Lights.push_back(light);
			}
			if (point)
			{
				RenderLight light;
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
				RenderLight light;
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
		if (const auto* sky = world.TryGet<Sky>(entity); sky && !hasSky)
		{
			scene.Background = *sky;
			hasSky = true;
		}
		if (const auto* atmosphere = world.TryGet<Atmosphere>(entity); atmosphere && !scene.Air)
			scene.Air = *atmosphere;
		if (const auto* effects = world.TryGet<PostEffects>(entity); effects && !hasEffects)
		{
			scene.Effects = *effects;
			hasEffects = true;
		}
	}
	std::erase_if(scene.Lights, [](const RenderLight& light) { return light.Color == vec3(0); });
	return scene;
}

RenderCamera CameraOf(const World& world, Entity entity, AnimationPlayer& player)
{
	const Placement place = FromMatrix(WorldMatrix(world, entity, player));
	return {place.Position, place.Rotation, *world.TryGet<Camera>(entity)};
}

Entity FindCamera(const World& world)
{
	Entity best = Entity::None;
	for (const Entity entity : world.InOrder())
	{
		const Camera* camera = world.TryGet<Camera>(entity);
		if (camera && (best == Entity::None || camera->Priority > world.TryGet<Camera>(best)->Priority))
			best = entity;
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
