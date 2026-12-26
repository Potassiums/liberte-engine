// Takes the particles of an emitter to another place in their buffer, when it needs more room.
#include "ParticleTypes.hlsli"

[[vk::push_constant]] ConstantBuffer<ParticleMovePush> g_Push;
RWStructuredBuffer<Particle> g_Particles : register(u0, space0);

[numthreads(ParticleGroup, 1, 1)] void MoveMain(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= g_Push.Count)
		return;
	const uint from = (g_Push.FromSlot + id.x) % g_Push.FromCapacity, to = (g_Push.ToSlot + id.x) % g_Push.ToCapacity;
	g_Particles[g_Push.ToFirst + to] = g_Particles[g_Push.FromFirst + from];
}
