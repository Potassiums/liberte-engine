#pragma once
// The component that plays an effect of particles. While a game is played it is also how its code reaches it: it sets
// IsPlaying to begin and to end it, and may change everything else at any time. docs/PARTICLES.md tells how it works.
#include "Engine/Core/Id.h"
#include "Engine/Core/Text.h"
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

// What a parameter of the effect is for one source, if not what the effect says.
struct ParticleParameterValue
{
	std::string Name;
	float X = 0; // Of a number this alone; of a colour red.
	float Y = 0;
	float Z = 0;
	float W = 1;
	vec4 AsVec4() const { return {X, Y, Z, W}; }
	bool operator==(const ParticleParameterValue&) const = default;
};
void Describe(StructBuilder<ParticleParameterValue>& type);

struct ParticleSource
{
	AssetId Effect;
	bool IsPlaying = true;
	float Speed = 1;
	float Start = 0;
	int Seed = 0;
	int Layer = 0;
	bool RemovesEntity = false;
	std::vector<ParticleParameterValue> Parameters;

	// --- while a game is played; not saved ---
	double Seconds = -1; // Of its own time, which Speed changes. Below 0: it has not begun.
	double BeganAt = 0;  // In that time: from here on it makes particles,
	double EndedAt = std::numeric_limits<double>::infinity(); // and up to here.
	bool BeginsAgain = false;                                 // With the next step.
	bool WasPlaying = false;
	uint32_t Round = 0; // How often it has begun.

	void Play() // From its beginning. What is still in the air from before is gone.
	{
		IsPlaying = true;
		BeginsAgain = true;
	}
	// A parameter of its effect, for this source alone. What is none there does nothing.
	void Set(std::string_view parameter, vec4 value)
	{
		for (ParticleParameterValue& each : Parameters)
			if (IsSameName(each.Name, parameter))
			{
				each = {std::move(each.Name), value.x, value.y, value.z, value.w};
				return;
			}
		Parameters.push_back({std::string(parameter), value.x, value.y, value.z, value.w});
	}
	void Set(std::string_view parameter, vec3 value)
	{
		Set(parameter, vec4(value, 1));
	} // A colour hides what it covers.
	void Set(std::string_view parameter, float value) { Set(parameter, vec4(value, 0, 0, 1)); }
};
void Describe(StructBuilder<ParticleSource>& type);

class AssetDatabase;
class World;

// One step of all sources: their clocks go on, and those that are over end. The particles themselves are moved when
// they are drawn (Engine/Render/ParticlePainter.h).
void StepParticles(World& world, AssetDatabase& assets, double seconds);

} // namespace Engine
