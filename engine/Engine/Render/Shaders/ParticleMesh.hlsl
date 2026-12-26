// Puts particles that are bodies into the list of the things in the scene. They are drawn like any others then.
#include "Common.hlsli"
#include "ParticleTypes.hlsli"

StructuredBuffer<ParticleEmitterData> g_Emitters : register(t0, space0);
[[vk::push_constant]] ConstantBuffer<ParticleMeshPush> g_Push;
StructuredBuffer<Particle> g_Particles : register(t1, space0);
RWStructuredBuffer<Instance> g_Instances : register(u0, space0);

float3x3 TurnAround(float3 axis, float angle)
{
	const float s = sin(angle), c = cos(angle);
	const float3 d = axis * (1 - c), e = axis * s;
	return float3x3(d.x * axis.x + c, d.x * axis.y - e.z, d.x * axis.z + e.y, d.y * axis.x + e.z, d.y * axis.y + c,
		d.y * axis.z - e.x, d.z * axis.x - e.y, d.z * axis.y + e.x, d.z * axis.z + c);
}

// Seven bits for each colour, three for what they are multiplied with, and the opacity. Never 0, which stands for none.
uint PackTint(uint2 packed)
{
	const float4 color =
		float4(f16tof32(packed.x), f16tof32(packed.x >> 16), f16tof32(packed.y), f16tof32(packed.y >> 16));
	const float most = max(max(color.r, color.g), color.b);
	const uint power = (uint)clamp(ceil(log2(max(most, 1e-6))), 0, 7);
	const uint3 parts = (uint3)round(saturate(color.rgb / (1u << power)) * 127);
	const uint opacity = max((uint)round(saturate(color.a) * 255), 1);
	return parts.r | parts.g << 7 | parts.b << 14 | power << 21 | opacity << 24;
}

[numthreads(ParticleGroup, 1, 1)] void MeshMain(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= g_Push.Count)
		return;
	const ParticleEmitterData emitter = g_Emitters[g_Push.Emitter];
	const Particle particle = g_Particles[SlotOf(emitter, id.x)];
	Instance instance = (Instance)0; // Of one that is gone: all its corners are in the same place.
	instance.Material = g_Push.Material;
	instance.FirstValue = g_Push.FirstValue;
	if (particle.Life > 0)
	{
		const float4 local = float4(particle.Position + particle.Velocity * emitter.Rest, 1);
		const float3 place = float3(dot(emitter.World[0], local), dot(emitter.World[1], local), dot(emitter.World[2], local));
		const float3 velocity = float3(dot(emitter.World[0].xyz, particle.Velocity),
			dot(emitter.World[1].xyz, particle.Velocity), dot(emitter.World[2].xyz, particle.Velocity));
		float3x3 turned;
		if (emitter.Flags & ParticleLooksAhead)
		{
			const float speed = length(velocity);
			const float3 back = speed > 1e-4 ? -velocity / speed : float3(0, 0, 1);
			const float3 right = normalize(cross(abs(back.y) > 0.999 ? float3(0, 0, 1) : float3(0, 1, 0), back));
			turned = mul(TurnAround(back, particle.Turn), transpose(float3x3(right, cross(back, right), back)));
		}
		else
		{
			// An axis of its own.
			const uint number = particle.Number * 2654435761u ^ emitter.Seed;
			const float z = float(number & 0xffff) / 32768 - 1, angle = float(number >> 16) / 65536 * 2 * Pi;
			const float across = sqrt(saturate(1 - z * z));
			turned = TurnAround(float3(cos(angle) * across, z, sin(angle) * across), particle.Turn);
		}
		turned *= particle.Size * emitter.SizeScale;
		instance.WorldRow0 = float4(turned[0], place.x);
		instance.WorldRow1 = float4(turned[1], place.y);
		instance.WorldRow2 = float4(turned[2], place.z);
		instance.Tint = PackTint(particle.Color);
	}
	g_Instances[g_Push.FirstInstance + id.x] = instance;
}
