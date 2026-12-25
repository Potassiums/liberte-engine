#pragma once
// An emitter as the graphics card carries it out, and when it makes how many particles. All of it follows from the
// time, so whoever begins to look later sees the same. Needs no card.
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Particles/ParticleSource.h"

namespace Engine
{

// Particles move in steps of this length, however long those of the game and the pictures are.
inline constexpr double s_ParticleTick = 1.0 / 60;
inline constexpr float s_LongestParticleLife = 600; // Seconds.

// The parameters of an effect as one source has them.
class ParticleParameters
{
public:
	ParticleParameters(const ParticleEffect& effect, const std::vector<ParticleParameterValue>& own);
	// Whatever kind it is asked for. Where none is named it is 1 as a number and a colour, and 0 as a vector.
	float Number(const std::string& name) const;
	vec3 Vector(const std::string& name) const;
	vec4 Color(const std::string& name) const;

private:
	std::optional<vec4> Find(const std::string& name) const;
	const ParticleEffect& m_Effect;
	const std::vector<ParticleParameterValue>& m_Own;
};

float LargestOf(const ParticleNumber& value, const ParticleParameters& parameters);
float CurveAt(const std::vector<ParticleNumberKey>& keys, float at);

// When an emitter makes its particles. Times are seconds since its source began.
class EmitterSchedule
{
public:
	EmitterSchedule() = default;
	// `chance`: between 0 and 1, for a Rate that is a random one.
	EmitterSchedule(const ParticleEmitter& emitter, const ParticleParameters& parameters, float chance);

	uint64_t MadeUntil(double seconds) const;
	float PhaseAt(double seconds) const; // How far through its Duration it is, 0 to 1.
	bool MakesAny() const { return m_MostPerSecond > 0 || m_InBursts > 0; }
	// How many can be there at the same time when each lives so long.
	uint64_t MostWithin(double life) const;

private:
	struct Piece // Of the rate, along the Duration.
	{
		double At = 0, Rate = 0, Before = 0; // How many it made until there.
	};
	double FromRate(double within) const;
	uint64_t FromBursts(double within) const;

	double m_Delay = 0, m_Duration = 1;
	bool m_Loops = true;
	std::vector<Piece> m_Pieces;
	std::vector<ParticleBurst> m_Bursts;
	double m_MostPerSecond = 0, m_PerRound = 0;
	uint64_t m_InBursts = 0; // In a round.
};

// How long an effect makes particles, and how long the last of them live. A Life is only looked for where the first is
// not endless.
struct ParticleSpan
{
	double Emission = 0; // Seconds. Infinite if it loops.
	double Life = 0;
};
ParticleSpan SpanOf(const ParticleEffect& effect, const std::vector<ParticleParameterValue>& parameters);

struct PackedParticles // What several emitters share.
{
	std::vector<PackedParticleModule> Modules;
	std::vector<vec4> Curves;
	static constexpr uint32_t s_CurveSteps = 64; // Of each.
};
struct PackedParticleEmitter
{
	uint32_t FirstModule = 0; // Those of the start, then those of each step.
	uint32_t StartCount = 0;
	uint32_t UpdateCount = 0;
	float LongestLife = 1;
	bool Collides = false; // With what the camera sees.
};
PackedParticleEmitter PackEmitter(
	const ParticleEmitter& emitter, const ParticleParameters& parameters, PackedParticles& into);

// The parts of a buffer that are in use.
class RangeAllocator
{
public:
	std::optional<uint32_t> Take(uint32_t count);
	void Free(uint32_t first, uint32_t count);
	void Grow(uint32_t size); // To this many.
	uint32_t Size() const { return m_Size; }
	uint32_t Used() const;

private:
	struct Range
	{
		uint32_t First = 0, Count = 0;
	};
	std::vector<Range> m_Free; // In their order, never two that touch.
	uint32_t m_Size = 0;
};

} // namespace Engine
