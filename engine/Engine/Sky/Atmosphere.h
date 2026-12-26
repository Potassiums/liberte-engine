#pragma once
// A sky from a place, a date and a time: sun, moon, stars, thin clouds and haze, and the light that comes from them.
// docs/ATMOSPHERE.md says how it is made.
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

namespace Engine
{

class World;

struct Atmosphere
{
	// When and where.
	double Time = 10;
	double Speed = 0;
	int Year = 2026;
	int Month = 6;
	int Day = 21;
	float Latitude = 45;
	float North = 0;

	// The air.
	float Air = 1;
	float Haze = 1;
	vec3 HazeColor{1.0f};
	float HazeGlow = 0.8f;
	float Ozone = 1;
	float Distance = 1;
	vec3 GroundColor{0.20f, 0.19f, 0.18f};

	// What stands in the sky.
	float SunIntensity = 4;
	float SunSize = 1;
	float MoonIntensity = 1;
	float MoonSize = 1;
	bool MoonFollowsDate = true;
	float MoonPhase = 0.5f;
	float MoonBehind = 180;
	float Stars = 1;
	float MilkyWay = 1;
	float Clouds = 0.3f;

	// The light on the scene.
	vec3 Color{1.0f};
	float Adaptation = 1;
	bool CastsShadows = true;
	float ShadowSoftness = 0.03f;
	float ShadowDistance = 100;

	bool operator==(const Atmosphere&) const = default;
};
void Describe(StructBuilder<Atmosphere>& type);

// Goes on by so many seconds of the game, at the atmosphere's speed. After midnight comes the next day.
void MoveClock(Atmosphere& atmosphere, double seconds);
void MoveClocks(World& world, double seconds); // Of all there are.

} // namespace Engine
