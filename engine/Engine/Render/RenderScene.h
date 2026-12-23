#pragma once
// What the renderer draws, taken out of a world: no entities, only things, lights and settings with their places. Can
// be looked at without a graphics card.
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Math/Bounds.h"
#include "Engine/Render/Components.h"
#include "Engine/Sky/Atmosphere.h"
#include "Engine/World/Entity.h"

#include <optional>
#include <vector>

namespace Engine
{

class World;

struct RenderThing
{
	Entity Source = Entity::None;
	mat4 WorldFromLocal{1.0f};
	const MeshRenderer* Renderer = nullptr; // In the world, so good only until that changes.
	int Character = -1;                     // The one it belongs to: it follows its joints if it is bound to any.
};

struct RenderCharacter
{
	mat4 WorldFromModel{1.0f};
	std::shared_ptr<const Skeleton> Joints;
	std::vector<mat4> Places; // Where the joints are, in the model.
};

struct RenderLight
{
	enum class LightKind : uint8_t
	{
		Sun,
		Point,
		Spot,
	};
	LightKind Kind = LightKind::Sun;
	vec3 Position{0.0f};
	vec3 Direction{0.0f, 0.0f, -1.0f}; // Along which it shines.
	vec3 Color{0.0f};                  // With the intensity.
	float Range = 0;
	float InnerAngle = 0; // Radians.
	float OuterAngle = 0;
	bool CastsShadows = false;
	float ShadowSoftness = 0;
	float ShadowDistance = 0;
};

struct RenderScene
{
	std::vector<RenderThing> Things;
	std::vector<RenderCharacter> Characters;
	std::vector<RenderLight> Lights;
	Sky Background;
	std::optional<Atmosphere> Air; // In place of the background and of all suns.
	PostEffects Effects;
};

// The world must not change while the scene is used.
RenderScene GatherScene(const World& world, AnimationPlayer& player);

struct RenderCamera
{
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
	Camera Lens;
};
RenderCamera CameraOf(const World& world, Entity entity, AnimationPlayer& player); // It has to have a Camera.
// The one with the highest priority; of several, the first in the outliner.
Entity FindCamera(const World& world);
// Everything in the picture, seen from above to the front right: for a scene that has no camera.
RenderCamera CameraAround(const Bounds& bounds, float aspect);

mat4 ViewMatrix(const RenderCamera& camera);
// `farthest` is only used by an orthographic one: how far it sees.
mat4 ProjectionMatrix(const Camera& lens, float aspect, float farthest);

} // namespace Engine
