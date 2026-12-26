// Draws particles that are flat pictures. An emitter is one draw call: the first of its corners says which emitter it is,
// and each instance is a particle.
#include "Lighting.hlsli"
#include "Frames.hlsli"
#include "ParticleTypes.hlsli"

StructuredBuffer<ParticleEmitterData> g_Emitters : register(t25, space3);
StructuredBuffer<Particle> g_Particles : register(t26, space3);
StructuredBuffer<uint2> g_Sorted : register(t27, space3);
StructuredBuffer<FrameData> g_Frames : register(t22, space3);
Texture2D<float> g_Distances : register(t28, space3); // How far away along the view what is solid is.

struct ParticleDrawn
{
	float4 Position : SV_Position;
	float3 World : WORLD;
	float2 At : AT; // From 0 to 1, from the lower left corner.
	float4 Color : COLOR;
	nointerpolation float3 Right : RIGHT;
	nointerpolation float3 Up : UP;
	nointerpolation float Frame : FRAME;
	nointerpolation uint Emitter : EMITTER;
};

float3 TurnToWorld(ParticleEmitterData emitter, float3 direction)
{
	return float3(dot(emitter.World[0].xyz, direction), dot(emitter.World[1].xyz, direction),
		dot(emitter.World[2].xyz, direction));
}

ParticleDrawn ParticleVertex(uint vertex : SV_VertexID, uint index : SV_InstanceID)
{
	const uint number = vertex / 6, corner = vertex % 6;
	const ParticleEmitterData emitter = g_Emitters[number];
	const uint slot =
		emitter.Flags & ParticleIsSorted ? g_Sorted[emitter.FirstSorted + index].y : SlotOf(emitter, index);
	const Particle particle = g_Particles[slot];
	ParticleDrawn output = (ParticleDrawn)0;
	output.Emitter = number;
	if (particle.Life <= 0) // All its corners are in the same place.
		return output;

	const float4 local = float4(particle.Position + particle.Velocity * emitter.Rest, 1);
	float3 place = float3(dot(emitter.World[0], local), dot(emitter.World[1], local), dot(emitter.World[2], local));
	const float2 size = particle.Size * emitter.SizeScale * emitter.Proportions;
	float3 right = g_Frame.ViewFromWorld[0].xyz, up = g_Frame.ViewFromWorld[1].xyz;
	float longer = 0, turn = particle.Turn;
	if (emitter.Flags & ParticleLiesLevel)
	{
		right = float3(1, 0, 0);
		up = float3(0, 0, -1);
	}
	else if (emitter.Flags & ParticleFacesVelocity)
	{
		const float3 velocity = TurnToWorld(emitter, particle.Velocity);
		const float speed = length(velocity);
		turn = 0;
		if (speed > 1e-4)
		{
			up = velocity / speed;
			const float3 toEye = g_Frame.IsOrthographic ? -g_Frame.CameraForward : g_Frame.CameraPosition - place;
			const float3 side = cross(up, toEye);
			const float wide = length(side);
			right = wide > 1e-6 ? side / wide : right; // It flies right at the camera.
			longer = speed * emitter.Stretch;
			place -= up * longer * 0.5; // Its tip stays where it is.
		}
	}
	const float s = sin(turn), c = cos(turn);
	output.Right = right * c + up * s;
	output.Up = up * c - right * s;
	output.At = float2(0x32u >> corner & 1, 0x2cu >> corner & 1); // Two triangles.
	const float2 from = (output.At - 0.5) * float2(size.x, size.y + longer);
	output.World = place + output.Right * from.x + output.Up * from.y;
	output.Position = mul(g_Frame.ClipFromWorld, float4(output.World, 1));
	output.Color = float4(f16tof32(particle.Color.x), f16tof32(particle.Color.x >> 16), f16tof32(particle.Color.y),
		f16tof32(particle.Color.y >> 16));
	output.Frame = particle.Frame;
	return output;
}

float4 SampleFrameOf(ParticleEmitterData emitter, uint number, float2 at, float2 acrossX, float2 acrossY)
{
	const FrameData frame = g_Frames[emitter.FirstFrame + min(number, emitter.FrameCount - 1)];
	const float2 size = Unpack(frame.Size);
	return SampleFrame(frame, at * size, acrossX * size, acrossY * size);
}

float4 ParticlePixel(ParticleDrawn input) : SV_Target
{
	const ParticleEmitterData emitter = g_Emitters[input.Emitter];
	const float2 at = float2(input.At.x, 1 - input.At.y), acrossX = ddx(at), acrossY = ddy(at);
	const float2 fromMiddle = input.At * 2 - 1;
	const float outward = dot(fromMiddle, fromMiddle);
	float4 color; // Multiplied with the opacity, as in SampleFrame.
	if (emitter.Flags & ParticleIsDot)
		color = Square(saturate(1 - outward));
	else
	{
		const uint first = (uint)max(input.Frame, 0);
		color = SampleFrameOf(emitter, first, at, acrossX, acrossY);
		if (emitter.Flags & ParticleBlendsFrames)
			color = lerp(color, SampleFrameOf(emitter, first + 1, at, acrossX, acrossY), saturate(input.Frame - first));
	}
	float opacity = saturate(color.a * input.Color.a);
	if (opacity <= 0)
		discard;
	const float exposure = g_Exposure[0].Used;
	float3 light = color.rgb / color.a * input.Color.rgb;
	const bool isMissing = g_Frames[emitter.FirstFrame].Flags & FrameIsMissing;
	if (isMissing)
		light = select((uint(input.Position.x) / 8 + uint(input.Position.y) / 8) % 2 == 0, float3(1, 0, 1),
			float3(0.02, 0, 0.02));
	else if (emitter.Flags & ParticleIsLit)
	{
		const float3 toEye = normalize(
			g_Frame.IsOrthographic ? -g_Frame.CameraForward : g_Frame.CameraPosition - input.World);
		Surface surface;
		surface.Color = saturate(light);
		surface.Opacity = opacity;
		// As if it was a ball, or all of a cloud would have the same light.
		surface.Normal = normalize(input.Right * fromMiddle.x + input.Up * fromMiddle.y + toEye * sqrt(saturate(1.2 - outward)));
		surface.FlatNormal = surface.Normal;
		surface.Metalness = 0;
		surface.Roughness = 1;
		surface.Occlusion = 1;
		surface.Emission = 0;
		light = Shade(surface, input.World, input.Position.xy, 1) * exposure;
	}
	if (emitter.SoftDistance > 0)
	{
		const float distance = dot(input.World - g_Frame.CameraPosition, g_Frame.CameraForward);
		opacity *= saturate((g_Distances.Load(int3(input.Position.xy, 0)) - distance) / emitter.SoftDistance);
	}
	const bool addsLight = emitter.Flags & ParticleAddsLight;
	light = SeeThroughAir(light, input.World, input.Position.xy, exposure);
	if (addsLight) // The haze before it is there already.
		light -= SeeThroughAir(0, input.World, input.Position.xy, exposure);
	light = clamp(light, 0, 60000);
	return float4(light * opacity, addsLight ? 0 : opacity);
}
