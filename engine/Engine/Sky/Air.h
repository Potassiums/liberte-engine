#pragma once
// The light in the air, for the program itself: how much of it falls on the ground from the sun and from the sky. The
// graphics card has finer tables of its own (Engine/Render/AtmosphereMaps.h), made by the same formulas.
#include "Engine/Render/Shaders/Air.hlsli"
#include "Engine/Sky/Atmosphere.h"

#include <vector>

namespace Engine
{

Shaders::AirMix MixOf(const Atmosphere& atmosphere);

class Air
{
public:
	// Makes the tables, in about four milliseconds. Does nothing if they are of this air already.
	void Set(const Shaders::AirMix& mix);
	const Shaders::AirMix& Mix() const { return m_Mix; }

	// All by the sine of the height at which the light stands.
	// How much of it comes through the air to a height of so many kilometres; nothing from below the horizon.
	vec3 Through(float height, float up) const;
	// The light that is scattered there twice and more often, in each direction, of a light of 1.
	vec3 Scattered(float height, float up) const;
	// What falls on level ground from the sky alone, for a light of 1.
	vec3 FromSky(float up) const;

	// How bright the sky is in a direction, for a light of 1.
	vec3 SkyIn(const vec3& direction, const vec3& toLight, int steps, float glow) const;

private:
	vec3 LossAlong(float height, float up) const;
	void MakeThrough();
	void MakeScattered();
	void MakeFromSky();

	bool m_IsMade = false;
	Shaders::AirMix m_Mix{};
	std::vector<vec3> m_Through, m_Scattered, m_FromSky; // The last two as logarithms.
};

} // namespace Engine
