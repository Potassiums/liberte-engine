#pragma once
// The sun of a scene as something that is seen in the viewport and can be grabbed. Where it stands there says nothing.
// The way it is turned is the way its light falls, and what makes it larger makes the sun larger, not its icon.
#include "Engine/Math/Math.h"
#include "Engine/Sky/Atmosphere.h"
#include "Engine/World/Entity.h"

#include <optional>
#include <string>

namespace Engine
{

class AnimationPlayer;
class World;

} // namespace Engine

namespace Engine::Editor
{

// As WorldMatrix, except that an Atmosphere is turned as its sun shines, along -Z. It need not have a Transform: it
// stands a little above the ground then.
bool HasPlaceInView(const World& world, Entity entity);
Placement PlaceInView(const World& world, Entity entity, AnimationPlayer& animations);

// What makes a sun of the scene what it is, as long as somebody turns it or makes it larger.
struct SunSetting
{
	std::string Component; // Atmosphere or DirectionalLight.
	Json Before;           // The fields that change here, as they were.
	std::optional<Atmosphere> Sky;

	static std::optional<SunSetting> Of(const World& world, Entity entity); // None: it is no sun.
	Json Turned(const quat& rotation) const;                                // Only of an Atmosphere.
	Json Scaled(float times) const;
};

} // namespace Engine::Editor
