// Makes particles and moves them: carries out the modules of an emitter for each of its particles. One group after the
// other catches up with all ticks that have passed, so nothing has to be waited for in between.
#include "Common.hlsli"
#include "ParticleTypes.hlsli"

ConstantBuffer<FrameConstants> g_Frame : register(b0, space0);
[[vk::push_constant]] ConstantBuffer<ParticleMotionPush> g_Push;
StructuredBuffer<ParticleEmitterData> g_Emitters : register(t0, space0);
StructuredBuffer<ParticleModuleData> g_Modules : register(t1, space0);
StructuredBuffer<float4> g_Curves : register(t2, space0);
StructuredBuffer<ParticleTick> g_Ticks : register(t3, space0);
Texture2D<float> g_Depth : register(t4, space0);
Texture2D<float2> g_Normals : register(t5, space0);
RWStructuredBuffer<Particle> g_Particles : register(u0, space0);

// In the order of ParticleModuleKind.
static const uint IsLife = 0, IsShape = 1, IsVelocity = 2, IsCone = 3, IsOutward = 4, IsInherit = 5, IsSize = 6,
				  IsColor = 7, IsTurn = 8, IsSpin = 9, IsFrame = 10, IsForce = 11, IsDrag = 12, IsNoise = 13,
				  IsVortex = 14, IsAttract = 15, IsSpeedLimit = 16, IsSizeBySpeed = 17, IsFrames = 18, IsCollide = 19;
static const uint ValueIsRandom = 1, ValueIsCurve = 2;

// --- chance ---

uint3 Scramble(uint3 v) // PCG3D (Jarzynski and Olano 2020).
{
	v = v * 1664525u + 1013904223u;
	v.x += v.y * v.z;
	v.y += v.z * v.x;
	v.z += v.x * v.y;
	v ^= v >> 16;
	v.x += v.y * v.z;
	v.y += v.z * v.x;
	v.z += v.x * v.y;
	return v;
}

float3 Chances(uint3 of) // Each from 0 to below 1.
{
	return float3(Scramble(of) >> 8) / 16777216.0;
}

float4 PickBetween(float4 least, float4 most, uint isOne, uint3 of)
{
	const float3 chance = Chances(of);
	return lerp(least, most, isOne ? chance.xxxx : float4(chance, 0));
}

struct Chooser // The numbers of one particle.
{
	uint Seed;
	uint Number;
	uint FirstCurve;

	float3 Get(uint channel) { return Chances(uint3(Number, channel, Seed)); }
	float4 Value(ParticleInput input, uint channel, float along)
	{
		if (input.Kind == ValueIsRandom)
			return PickBetween(input.A, input.B, input.IsOneChance, uint3(Number, channel, Seed));
		if (input.Kind != ValueIsCurve)
			return input.A;
		const float at = saturate(along) * (ParticleCurveSteps - 1);
		const uint first = FirstCurve + input.Curve, step = min((uint)at, ParticleCurveSteps - 2);
		return lerp(g_Curves[first + step], g_Curves[first + step + 1], at - step) * input.A;
	}
};

float3 DirectionOf(float2 chance)
{
	const float z = chance.x * 2 - 1, across = sqrt(saturate(1 - z * z)), angle = chance.y * 2 * Pi;
	return float3(cos(angle) * across, sin(angle) * across, z);
}

// --- places ---

float3 Move(float4 rows[3], float3 at)
{
	return float3(dot(rows[0], float4(at, 1)), dot(rows[1], float4(at, 1)), dot(rows[2], float4(at, 1)));
}

float3 Turn(float4 rows[3], float3 direction)
{
	return float3(dot(rows[0].xyz, direction), dot(rows[1].xyz, direction), dot(rows[2].xyz, direction));
}

float3 Direct(float3 v, float3 otherwise)
{
	const float squared = dot(v, v);
	return squared > 1e-12 ? v / sqrt(squared) : otherwise;
}

float3 PlaceInShape(ParticleModuleData module, float3 chance, float3 more)
{
	const uint shape = (uint)module.P0.w;
	const float3 size = module.P0.xyz;
	const bool isHollow = module.P1.x > 0;
	switch (shape)
	{
	case 1: // A ball.
		return DirectionOf(chance.xy) * size.x * (isHollow ? 1 : pow(chance.z, 1 / 3.0));
	case 2: // A box.
	{
		float3 at = (chance * 2 - 1) * size;
		if (isHollow)
		{
			// Sides are chosen by how large they are.
			const float3 areas = size.yzx * size.zxy;
			const float which = more.x * max(areas.x + areas.y + areas.z, 1e-12), side = more.y < 0.5 ? -1 : 1;
			if (which < areas.x)
				at.x = size.x * side;
			else if (which < areas.x + areas.y)
				at.y = size.y * side;
			else
				at.z = size.z * side;
		}
		return at;
	}
	case 3: // An upright cylinder.
	{
		const float angle = chance.x * 2 * Pi, far = size.x * (isHollow ? 1 : sqrt(chance.y));
		return float3(cos(angle) * far, (chance.z * 2 - 1) * size.y, sin(angle) * far);
	}
	case 4: // A ring that lies level.
	{
		const float angle = chance.x * 2 * Pi;
		return float3(cos(angle), 0, sin(angle)) * size.x +
			   DirectionOf(more.xy) * size.y * pow(more.z, 1 / 3.0);
	}
	}
	return 0;
}

// --- swirls ---

// The curl of something that has no meaning of its own: what follows such a flow never bunches up (Bridson et al. 2007).
// Each corner of a grid has three numbers that rise and fall by a clock of their own.
float3 Swirl(float3 at, float clock, uint seed)
{
	const int3 cell = int3(floor(at));
	const float3 part = at - cell;
	const float3 smooth = part * part * part * (part * (part * 6 - 15) + 10);
	const float3 slope = 30 * part * part * (part * (part - 2) + 1);
	float3 alongX = 0, alongY = 0, alongZ = 0;
	for (uint i = 0; i < 8; i++)
	{
		const uint3 corner = uint3(i & 1, i >> 1 & 1, i >> 2);
		const uint3 number = Scramble(uint3(cell + int3(corner)) ^ uint3(seed, 0, 0));
		const float3 begin = float3(number & 0xffff) / 65536, pace = 0.5 + float3(number >> 16) / 65536;
		const float3 value = sin((begin + clock * pace) * 2 * Pi);
		const float3 side = select(corner == 1, 1.0, -1.0);
		const float3 weight = select(corner == 1, smooth, 1 - smooth), change = slope * side;
		alongX += value * (change.x * weight.y * weight.z);
		alongY += value * (weight.x * change.y * weight.z);
		alongZ += value * (weight.x * weight.y * change.z);
	}
	return float3(alongY.z - alongZ.y, alongZ.x - alongX.z, alongX.y - alongY.x);
}

// --- colours ---

uint2 PackColor(float4 color)
{
	const float4 inside = clamp(color, 0, 65000);
	return uint2(f32tof16(inside.r) | f32tof16(inside.g) << 16, f32tof16(inside.b) | f32tof16(inside.a) << 16);
}

float4 UnpackColor(uint2 color)
{
	return float4(f16tof32(color.x), f16tof32(color.x >> 16), f16tof32(color.y), f16tof32(color.y >> 16));
}

// --- what is done to them ---

void GetSource(ParticleEmitterData emitter, float blend, out float4 rows[3])
{
	for (uint i = 0; i < 3; i++)
		rows[i] = lerp(emitter.SourceBefore[i], emitter.SourceNow[i], blend);
}

Particle Begin(ParticleEmitterData emitter, Chooser chooser, float blend, float phase)
{
	Particle particle = (Particle)0;
	particle.Number = chooser.Number;
	particle.Life = 1;
	particle.StartSize = 0.1;
	float4 color = 1;
	float3 place = 0, velocity = 0;
	float inherited = 0;
	for (uint i = 0; i < emitter.StartCount; i++)
	{
		const ParticleModuleData module = g_Modules[emitter.FirstModule + i];
		const float4 value = chooser.Value(module.Inputs[0], module.Channel, phase);
		const float3 chance = chooser.Get(module.Channel + 2), more = chooser.Get(module.Channel + 3);
		switch (module.Kind)
		{
		case IsLife:
			particle.Life = value.x;
			break;
		case IsShape:
			place += PlaceInShape(module, chance, more) + value.xyz;
			break;
		case IsVelocity:
			velocity += value.xyz;
			break;
		case IsCone:
		{
			const float along = lerp(module.P0.w, 1, chance.x), across = sqrt(saturate(1 - along * along));
			const float angle = chance.y * 2 * Pi;
			float3 right, up;
			MakeBasis(module.P0.xyz, right, up);
			velocity += (module.P0.xyz * along + (right * cos(angle) + up * sin(angle)) * across) * value.x;
			break;
		}
		case IsOutward:
			velocity += Direct(place, DirectionOf(chance.xy)) * value.x;
			break;
		case IsInherit:
			inherited += value.x;
			break;
		case IsSize:
			particle.StartSize = value.x;
			break;
		case IsColor:
			color = value;
			break;
		case IsTurn:
			particle.Turn = value.x;
			break;
		case IsSpin:
			particle.Spin = value.x;
			break;
		case IsFrame:
			particle.StartFrame = value.x;
			break;
		}
	}
	float4 source[3];
	GetSource(emitter, blend, source);
	particle.Position = Move(source, place);
	particle.Velocity = Turn(source, velocity) + emitter.SourceVelocity * inherited;
	particle.StartColor = PackColor(color);
	return particle;
}

void Collide(inout Particle particle, ParticleEmitterData emitter, Chooser chooser, ParticleModuleData module, float along)
{
	const float radius = particle.Size * emitter.SizeScale * module.P0.w;
	const float3 at = Move(emitter.World, particle.Position), velocity = Turn(emitter.World, particle.Velocity);
	float3 normal = float3(0, 1, 0);
	float above;
	if (module.P0.x > 0.5) // With the ground.
		above = at.y - module.P0.y;
	else
	{
		const float4 clip = mul(g_Frame.ClipFromWorld, float4(at, 1));
		if (clip.w <= 0 || any(abs(clip.xy) >= clip.w))
			return;
		const float2 uv = float2(clip.x, -clip.y) / clip.w * 0.5 + 0.5;
		const uint2 pixel = min(uint2(uv * g_Frame.ScreenSize), uint2(g_Frame.ScreenSize) - 1);
		const float depth = g_Depth.Load(int3(pixel, 0));
		if (depth <= 0) // The sky.
			return;
		const float2 middle = (pixel + 0.5) * g_Frame.PixelSize * 2 - 1;
		const float4 world = mul(g_Frame.WorldFromClip, float4(middle.x, -middle.y, depth, 1));
		normal = UnpackNormal(g_Normals.Load(int3(pixel, 0)));
		above = dot(at - world.xyz / world.w, normal);
		if (above < -module.P0.y)
			return;
	}
	const float into = dot(velocity, normal);
	if (above >= radius || into >= 0)
		return;
	const uint then = (uint)module.P0.z;
	if (then == 2)
	{
		particle.Life = 0;
		return;
	}
	const float3 placed = at + normal * (radius - above);
	float3 left = 0;
	if (then == 0)
	{
		const float bounce = chooser.Value(module.Inputs[0], module.Channel, along).x;
		const float friction = saturate(chooser.Value(module.Inputs[1], module.Channel + 1, along).x);
		const float back = -into * bounce;
		left = (velocity - normal * into) * (1 - friction) + normal * (back < 0.1 ? 0 : back); // It must come to rest.
	}
	else
		particle.IsResting = 1;
	particle.Position = Move(emitter.FromWorld, placed);
	particle.Velocity = Turn(emitter.FromWorld, left);
}

void Step(inout Particle particle, ParticleEmitterData emitter, Chooser chooser, float4 source[3], float seconds, float now)
{
	particle.Age += seconds;
	if (particle.Age >= particle.Life)
	{
		particle.Life = 0;
		return;
	}
	const float along = particle.Age / particle.Life;
	float4 color = UnpackColor(particle.StartColor);
	float size = particle.StartSize, spin = particle.Spin;
	particle.Frame = particle.StartFrame;
	int obstacle = -1;
	for (uint i = 0; i < emitter.UpdateCount; i++)
	{
		const uint index = emitter.FirstModule + emitter.StartCount + i;
		const ParticleModuleData module = g_Modules[index];
		const float4 value = chooser.Value(module.Inputs[0], module.Channel, along);
		if (particle.IsResting && module.Kind >= IsForce && module.Kind <= IsSpeedLimit)
			continue;
		switch (module.Kind)
		{
		case IsForce:
			particle.Velocity += Turn(emitter.FromWorld, value.xyz) * seconds;
			break;
		case IsDrag:
		{
			const float3 wind = Turn(emitter.FromWorld, chooser.Value(module.Inputs[1], module.Channel + 1, along).xyz);
			particle.Velocity = wind + (particle.Velocity - wind) * exp(-value.x * seconds);
			break;
		}
		case IsNoise:
			particle.Velocity +=
				Swirl(particle.Position * module.P0.x, now * module.P0.y, emitter.Seed + module.Channel) * value.x * seconds;
			break;
		case IsVortex:
		{
			const float3 axis = Direct(Turn(source, module.P0.xyz), float3(0, 1, 0));
			const float3 away = particle.Position - Move(source, module.P1.xyz), across = away - axis * dot(away, axis);
			const float3 outward = Direct(across, 0);
			const float pull = chooser.Value(module.Inputs[1], module.Channel + 1, along).x;
			particle.Velocity += (cross(axis, outward) * value.x - outward * pull) * seconds;
			break;
		}
		case IsAttract:
		{
			const float3 toward = Move(source, module.P1.xyz) - particle.Position;
			const float far = length(toward);
			if (far < module.P0.y)
			{
				particle.Life = 0;
				return;
			}
			const float felt = module.P0.x > 0 ? saturate(1 - far / module.P0.x) : 1;
			particle.Velocity += Direct(toward, 0) * value.x * felt * seconds;
			break;
		}
		case IsSpeedLimit:
		{
			const float speed = length(particle.Velocity);
			if (speed > value.x)
				particle.Velocity *= value.x / speed;
			break;
		}
		case IsSize:
			size *= value.x;
			break;
		case IsColor:
			color *= value;
			break;
		case IsSpin:
			spin += value.x;
			break;
		case IsSizeBySpeed:
			size *= lerp(1, value.x, saturate(length(particle.Velocity) * module.P0.x));
			break;
		case IsFrames:
		{
			const float first = module.P0.x;
			const float count = max(module.P0.y > 0 ? module.P0.y : emitter.FrameCount - first, 1);
			const float gone = module.P0.w > 0 ? along * module.P0.z * count : particle.Age * module.P0.z;
			particle.Frame = first + fmod(particle.StartFrame + gone, count);
			break;
		}
		case IsCollide:
			obstacle = index;
			break;
		}
	}
	if (particle.IsResting)
		spin = 0;
	particle.Color = PackColor(color);
	particle.Size = size;
	particle.Turn += spin * seconds;
	particle.Position += particle.Velocity * seconds;
	if (obstacle >= 0 && !particle.IsResting)
		Collide(particle, emitter, chooser, g_Modules[obstacle], along);
}

[numthreads(ParticleGroup, 1, 1)] void MotionMain(uint3 id : SV_DispatchThreadID)
{
	const uint index = id.x;
	if (index >= g_Push.Count)
		return;
	const ParticleEmitterData emitter = g_Emitters[g_Push.Emitter];
	const uint ahead = g_Push.FirstSlot + index;
	const uint slot = emitter.PoolFirst + (ahead >= emitter.Capacity ? ahead - emitter.Capacity : ahead);
	Chooser chooser;
	chooser.Seed = emitter.Seed;
	chooser.Number = g_Push.FirstNumber + index;
	chooser.FirstCurve = emitter.FirstCurve;

	Particle particle;
	uint tick = 0;
	if (index < g_Push.Loaded)
	{
		particle = g_Particles[slot];
		if (particle.Life <= 0)
			return;
	}
	else
	{
		uint before = g_Push.Loaded;
		while (tick + 1 < g_Push.Ticks && index >= g_Ticks[g_Push.FirstTick + tick].MadeUntil)
			before = g_Ticks[g_Push.FirstTick + tick++].MadeUntil;
		const ParticleTick now = g_Ticks[g_Push.FirstTick + tick];
		// Those of one tick come one after the other in it, so that a source that moves leaves no clumps.
		const float part = (index - before + 0.5) / max(now.MadeUntil - before, 1);
		const float blend = g_Push.FirstBlend + (tick + part) * g_Push.BlendStep;
		particle = Begin(emitter, chooser, blend, now.Phase);
		float4 source[3];
		GetSource(emitter, blend, source);
		Step(particle, emitter, chooser, source, (1 - part) * g_Push.TickLength,
			g_Push.Seconds + (tick + 1) * g_Push.TickLength);
		tick++;
	}
	for (; tick < g_Push.Ticks && particle.Life > 0; tick++)
	{
		float4 source[3];
		GetSource(emitter, g_Push.FirstBlend + (tick + 1) * g_Push.BlendStep, source);
		Step(particle, emitter, chooser, source, g_Push.TickLength, g_Push.Seconds + (tick + 1) * g_Push.TickLength);
	}
	g_Particles[slot] = particle;
}
