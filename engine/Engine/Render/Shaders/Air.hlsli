#pragma once
// How the air scatters and swallows light. Included by the program and by the shaders, so that both have the same sky.
// Lengths are kilometres. After Hillaire 2020, "A Scalable and Production Ready Sky and Atmosphere Rendering Technique".
#ifdef __cplusplus
#include "Engine/Render/Shaders/SharedTypes.hlsli"

namespace Engine::Shaders
{
using glm::abs;
using glm::dot;
using glm::exp;
using glm::max;
using glm::pow;
using glm::sqrt;
#else
#include "SharedTypes.hlsli"
#endif

static const float GroundRadius = 6360.0f;
static const float AirRadius = 6460.0f;
static const float LongestWay = 1132.2544f; // From the ground to the top of the air, level.
static const float EyeHeight = 0.05f;		// Where the sky is seen from.

struct AirHere // Per kilometre.
{
	float3 Rayleigh; // What the air itself scatters,
	float3 Haze;	 // and what haze does.
	float3 Loss;	 // What a ray loses to both and to ozone.
};

inline AirHere AirAt(AirMix mix, float height)
{
	const float haze = exp(-height / 1.2f);
	AirHere here;
	here.Rayleigh = mix.Rayleigh * exp(-height / 8.0f);
	here.Haze = mix.Haze * haze;
	here.Loss = max(here.Rayleigh + mix.HazeLoss * haze + mix.Ozone * max(0.0f, 1.0f - abs(height - 25.0f) / 15.0f),
		float3(1e-9f, 1e-9f, 1e-9f));
	return here;
}

// From so far from the middle of the Earth, in a direction whose sine of height is `up`.
inline float WayToTop(float radius, float up)
{
	return max(0.0f,
		-radius * up + sqrt(max(0.0f, radius * radius * (up * up - 1.0f) + AirRadius * AirRadius)));
}

inline float WayToGround(float radius, float up) // Below 0: it never gets there.
{
	const float inside = radius * radius * (up * up - 1.0f) + GroundRadius * GroundRadius;
	return up < 0.0f && inside >= 0.0f ? max(0.0f, -radius * up - sqrt(inside)) : -1.0f;
}

// After `way` along that ray.
inline float RadiusAfter(float radius, float up, float way)
{
	return sqrt(radius * radius + way * way + 2.0f * radius * up * way);
}

inline float UpOfHorizon(float radius)
{
	return -sqrt(max(0.0f, radius * radius - GroundRadius * GroundRadius)) / radius;
}

// How much of the light that comes from one direction goes on in another, by the cosine between them.
inline float RayleighPhase(float cosine)
{
	return 0.0596831f * (1.0f + cosine * cosine);
}

// Three quarters go on much as before (Cornette and Shanks 1992), by `glow`. The rest goes everywhere: without it a hazy
// horizon would be dark at noon, where a real one is pale.
inline float HazePhase(float cosine, float glow)
{
	const float squared = glow * glow;
	return 0.0198944f + 0.0895247f * (1.0f - squared) / (2.0f + squared) * (1.0f + cosine * cosine) /
							pow(max(1.0f + squared - 2.0f * glow * cosine, 1e-4f), 1.5f);
}

// Near the horizon the last two degrees show what is above them: so close to the ground the air by itself gets a dull
// brown band that no real sky has.
inline float SeenHeight(float up)
{
	const float above = max(up, 0.0f);
	return sqrt(above * above + 0.0016f * (1.0f - above * above));
}

#ifdef __cplusplus
} // namespace Engine::Shaders
#endif
