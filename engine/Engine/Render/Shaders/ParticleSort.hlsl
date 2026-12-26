// Brings particles into the order from far to near.
//
// Those of all emitters at once, by digits of four bits from the lowest on: each round counts how many of each digit every
// block of 256 has, adds that up over all blocks, and puts each particle where that leads. The place of its emitter is the
// upper part of the key, so each emitter finds its own together in the end.
#include "Common.hlsli"
#include "ParticleTypes.hlsli"

ConstantBuffer<FrameConstants> g_Frame : register(b0, space0);
[[vk::push_constant]] ConstantBuffer<ParticleSortPush> g_Push;
StructuredBuffer<ParticleEmitterData> g_Emitters : register(t0, space0);
StructuredBuffer<Particle> g_Particles : register(t1, space0);
StructuredBuffer<uint2> g_Keys : register(t2, space0); // The key, and which particle.
RWStructuredBuffer<uint2> g_KeysOut : register(u0, space0);
RWStructuredBuffer<uint> g_Counts : register(u1, space0); // Digit by digit, of each all blocks.
RWStructuredBuffer<uint> g_Sums : register(u2, space0);

[numthreads(ParticleGroup, 1, 1)] void KeysMain(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= g_Push.Count)
		return;
	const ParticleEmitterData emitter = g_Emitters[g_Push.Emitter];
	const uint slot = SlotOf(emitter, id.x);
	const Particle particle = g_Particles[slot];
	uint key = 0xffff; // The last: it is gone.
	if (particle.Life > 0)
	{
		const float4 local = float4(particle.Position, 1);
		const float3 place = float3(dot(emitter.World[0], local), dot(emitter.World[1], local), dot(emitter.World[2], local));
		const float distance = max(dot(place - g_Frame.CameraPosition, g_Frame.CameraForward), 0.015625);
		// The bits of a number are in the order of its size: two thousand steps from each distance to twice that.
		key = 0xfffe - min((asuint(distance) - asuint(0.015625f)) >> 12, 0xfffe);
	}
	g_KeysOut[emitter.FirstSorted + id.x] = uint2(g_Push.Place << 16 | key, slot);
}

groupshared uint g_Has[ParticleDigits][ParticleSortBlock / 32]; // Which of the block have the digit.
static const uint Words = ParticleSortBlock / 32;

// Finds out for all of a block. Returns the own digit.
uint FindDigits(uint2 key, bool isThere, uint local)
{
	if (local < ParticleDigits * Words)
		g_Has[local / Words][local % Words] = 0;
	GroupMemoryBarrierWithGroupSync();
	const uint digit = key.x >> g_Push.Shift & (ParticleDigits - 1);
	if (isThere)
		InterlockedOr(g_Has[digit][local / 32], 1u << (local % 32));
	GroupMemoryBarrierWithGroupSync();
	return digit;
}

[numthreads(ParticleSortBlock, 1, 1)] void CountMain(
	uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint local : SV_GroupIndex)
{
	const bool isThere = id.x < g_Push.Count;
	FindDigits(isThere ? g_Keys[id.x] : 0, isThere, local);
	if (local >= ParticleDigits)
		return;
	uint count = 0;
	for (uint i = 0; i < Words; i++)
		count += countbits(g_Has[local][i]);
	g_Counts[local * g_Push.Blocks + group.x] = count;
}

[numthreads(ParticleSortBlock, 1, 1)] void ScatterMain(
	uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint local : SV_GroupIndex)
{
	const bool isThere = id.x < g_Push.Count;
	const uint2 key = isThere ? g_Keys[id.x] : 0;
	const uint digit = FindDigits(key, isThere, local);
	if (!isThere)
		return;
	uint before = countbits(g_Has[digit][local / 32] & ((1u << (local % 32)) - 1));
	for (uint i = 0; i < local / 32; i++)
		before += countbits(g_Has[digit][i]);
	g_KeysOut[g_Counts[digit * g_Push.Blocks + group.x] + before] = key;
}

// Makes each count the sum of all before it, in three rounds: the sum of each block of them, the sums of all blocks
// before, and then within each block.
groupshared uint g_Values[2][ParticleSortBlock];

// Afterwards each has the sum of itself and all before it. Returns which side has them.
uint AddUp(uint local)
{
	uint from = 0;
	for (uint step = 1; step < ParticleSortBlock; step *= 2)
	{
		GroupMemoryBarrierWithGroupSync();
		g_Values[1 - from][local] = g_Values[from][local] + (local >= step ? g_Values[from][local - step] : 0);
		from = 1 - from;
	}
	GroupMemoryBarrierWithGroupSync();
	return from;
}

[numthreads(ParticleSortBlock, 1, 1)] void AddUpMain(
	uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint local : SV_GroupIndex)
{
	g_Values[0][local] = id.x < g_Push.Count ? g_Counts[id.x] : 0;
	const uint side = AddUp(local);
	if (local == ParticleSortBlock - 1)
		g_Sums[group.x] = g_Values[side][local];
}

[numthreads(ParticleSortBlock, 1, 1)] void TotalsMain(uint3 id : SV_DispatchThreadID, uint local : SV_GroupIndex)
{
	const uint own = id.x < g_Push.Count ? g_Sums[id.x] : 0;
	g_Values[0][local] = own;
	const uint side = AddUp(local);
	if (id.x < g_Push.Count)
		g_Sums[id.x] = g_Values[side][local] - own;
}

[numthreads(ParticleSortBlock, 1, 1)] void SpreadMain(
	uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint local : SV_GroupIndex)
{
	const uint own = id.x < g_Push.Count ? g_Counts[id.x] : 0;
	g_Values[0][local] = own;
	const uint side = AddUp(local);
	if (id.x < g_Push.Count)
		g_Counts[id.x] = g_Sums[group.x] + g_Values[side][local] - own;
}
