#pragma once
// The light of an atmosphere at its time: what falls on the scene, and what the graphics card needs to draw the sky.
#include "Engine/Sky/Air.h"
#include "Engine/Sky/Heavens.h"

namespace Engine
{

struct Daylight
{
	Heavens At;
	// What falls on a surface that faces it, in lux as the eye is used to it (Adaptation).
	vec3 Sun{0.0f};
	vec3 Moon{0.0f};
	vec3 FromSky{0.0f}; // On level ground.
	// The one of them that lights the scene and casts shadows. While one takes over from the other there is none.
	vec3 ToLight{0, 1, 0};
	vec3 Light{0.0f};
	// The eye's work: how many times brighter it all is than it would be if noon were always the measure.
	float Gain = 1;
	// The sky's pictures are made as for an Adaptation of 1, because a real night would be too dark for their numbers.
	// They are multiplied with this when they are used.
	float Dimming = 1;
	Shaders::SkyMoment Moment{};
};

// How bright a scene is shown, 1 at noon, that so much light falls on, 1 at noon.
float ShownBrightness(float light);

class DaylightMaker // Keeps the tables of the air, and the last answer.
{
public:
	const Daylight& Of(const Atmosphere& atmosphere);
	const Air& Tables() const { return m_Air; }

private:
	bool m_IsMade = false;
	Atmosphere m_MadeFor;
	Air m_Air;
	Daylight m_Light;
};

} // namespace Engine
