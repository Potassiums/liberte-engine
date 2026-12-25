#pragma once
// What the program hands to the shaders of particles, and what those keep. Included by both sides, as SharedTypes.
#include "SharedTypes.hlsli"

#ifdef __cplusplus
namespace Engine::Shaders
{
#endif

static const uint ParticleCurveSteps = 64;
static const uint ParticleGroup = 64;	   // So many are moved by one group,
static const uint ParticleSortBlock = 256; // and so many are sorted by one.
static const uint ParticleDigits = 16;

static const uint ParticleIsLit = 1;
static const uint ParticleAddsLight = 2;
static const uint ParticleFacesVelocity = 4;
static const uint ParticleLiesLevel = 8;
static const uint ParticleBlendsFrames = 16;
static const uint ParticleIsDot = 32; // It has no texture.
static const uint ParticleIsSorted = 64;
static const uint ParticleLooksAhead = 128;

struct Particle // 80 bytes.
{
	float3 Position; // In the space of its emitter: that of the world, or of the source if it moves along.
	float Age;
	float3 Velocity;
	float Life; // Seconds. 0: it is gone.
	uint2 StartColor; // Four numbers of 16 bits each.
	uint2 Color;
	float StartSize;
	float Size;
	float Turn;
	float Spin;
	float StartFrame;
	float Frame;
	uint Number;
	uint IsResting; // It lies where it hit something.
};

struct ParticleInput // As PackedParticleInput.
{
	float4 A;
	float4 B;
	uint Kind;
	uint Curve;
	uint IsOneChance;
	uint Unused;
};

struct ParticleModuleData // As PackedParticleModule.
{
	uint Kind;
	uint Channel; // Of its random numbers.
	uint Unused0;
	uint Unused1;
	float4 P0;
	float4 P1;
	ParticleInput Inputs[3];
};

struct ParticleEmitterData
{
	float4 SourceBefore[3]; // From the source to the space of the emitter: at the first of the ticks,
	float4 SourceNow[3];	// and after the last.
	float4 World[3];		// From the space of the emitter to the world, and back.
	float4 FromWorld[3];
	float3 SourceVelocity;
	float SizeScale;
	uint PoolFirst;
	uint Capacity;
	uint FirstModule;
	uint StartCount;
	uint UpdateCount;
	uint Seed;
	uint FirstCurve;
	uint FrameCount;
	uint FirstFrame;
	uint Flags;
	uint FirstSlot; // Of those that can be alive now, the oldest.
	uint FirstSorted;
	float2 Proportions;
	float Stretch;
	float SoftDistance;
	float Rest; // Seconds since the last tick.
	uint Unused0;
	uint Unused1;
	uint Unused2;
};

struct ParticleTick
{
	uint MadeUntil; // How many of those that are looked at were made when it was over.
	float Phase;	// How far through its Duration the emitter was.
};

struct ParticleMotionPush
{
	uint Emitter;
	uint FirstSlot; // Of the oldest one that is looked at.
	uint Count;
	uint Loaded; // So many of them were there before.
	uint FirstNumber;
	uint FirstTick;
	uint Ticks;
	float FirstBlend; // Between SourceBefore and SourceNow.
	float BlendStep;
	float Seconds; // Of the source, at the first tick.
	float TickLength;
	uint Unused;
};

struct ParticleMovePush // To another place in the pool.
{
	uint FromFirst;
	uint FromCapacity;
	uint FromSlot; // Of the oldest.
	uint ToFirst;
	uint ToCapacity;
	uint ToSlot;
	uint Count;
	uint Unused;
};

struct ParticleMeshPush
{
	uint Emitter;
	uint Count;
	uint FirstInstance;
	uint Material;
	uint FirstValue;
	uint Unused0;
	uint Unused1;
	uint Unused2;
};

struct ParticleSortPush
{
	uint Emitter; // Its keys are made, or
	uint Count;	  // so many are sorted
	uint Shift;	  // by the digit that begins at this bit.
	uint Blocks;
	uint Place; // Of the emitter, among those that are sorted.
	uint Unused0;
	uint Unused1;
	uint Unused2;
};

#ifdef __cplusplus
} // namespace Engine::Shaders
#else

// Where one is in the pool, counted from the oldest that can be alive.
uint SlotOf(ParticleEmitterData emitter, uint index)
{
	const uint ahead = emitter.FirstSlot + index;
	return emitter.PoolFirst + (ahead >= emitter.Capacity ? ahead - emitter.Capacity : ahead);
}

#endif
