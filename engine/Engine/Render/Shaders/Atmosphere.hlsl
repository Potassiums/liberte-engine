// Makes the tables of an atmosphere: the air, the sky it makes, that sky as a cube to light things with, and the haze in
// front of a camera.
#include "AirTables.hlsli"
#include "Clouds.hlsli"
#include "CubeSides.hlsli"

ConstantBuffer<SkyMoment> g_Moment : register(b0, space0);
ConstantBuffer<FrameConstants> g_Frame : register(b1, space0);
Texture2D<float4> g_Through : register(t0, space0);
Texture2D<float4> g_Scattered : register(t1, space0);
Texture2D<float4> g_Around : register(t2, space0);
Texture2D<float4> g_Noise : register(t3, space0);
SamplerState g_Clamp : register(s0, space0);
SamplerState g_Turning : register(s1, space0); // Goes on across, but not up.
SamplerState g_Wrap : register(s2, space0);
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_Out : register(u0, space0);
[[vk::image_format("rgba16f")]] RWTexture2DArray<float4> g_SidesOut : register(u1, space0);
[[vk::image_format("rgba8")]] RWTexture2D<float4> g_NoiseOut : register(u2, space0);
[[vk::image_format("rgba16f")]] RWTexture3D<float4> g_LightOut : register(u3, space0);
[[vk::image_format("rgba16f")]] RWTexture3D<float4> g_LeftOut : register(u4, space0);

[numthreads(8, 8, 1)] void ThroughMain(uint3 at : SV_DispatchThreadID)
{
	const float2 uv = at.xy / (ThroughSize - 1);
	const float level = LongestWay * uv.y, radius = sqrt(level * level + GroundRadius * GroundRadius);
	const float way = lerp(AirRadius - radius, level + LongestWay, uv.x);
	const float up =
		way <= 0 ? 1.0 : clamp((LongestWay * LongestWay - level * level - way * way) / (2 * radius * way), -1.0, 1.0);
	const float end = WayToTop(radius, up);
	const uint steps = 48;
	float3 depth = 0;
	float last = 0;
	for (uint i = 1; i <= steps; i++) // Shorter ones close by, where the air is thick.
	{
		const float next = end * Square(float(i) / steps);
		const float height = max(RadiusAfter(radius, up, (last + next) * 0.5) - GroundRadius, 0);
		depth += AirAt(g_Moment.Air, height).Loss * (next - last);
		last = next;
	}
	g_Out[at.xy] = float4(exp(-depth), 1);
}

// Light that was scattered twice, and all that follows as the series it nearly is (Hillaire 2020).
[numthreads(8, 8, 1)] void ScatteredMain(uint3 at : SV_DispatchThreadID)
{
	const float2 uv = at.xy / (ScatteredSize - 1);
	const float share = 2 * uv.x - 1, up = share * abs(share);
	const float radius = GroundRadius + max(0.01, (AirRadius - GroundRadius) * uv.y * uv.y);
	const float3 toLight = float3(sqrt(max(0, 1 - up * up)), up, 0);
	const uint rows = 8, turns = 8, steps = 20;
	float3 second = 0, again = 0;
	for (uint i = 0; i < rows * turns; i++) // Half of all directions: the others mirror them.
	{
		const float rise = 2 * (i / turns + 0.5) / rows - 1, turn = Pi * (i % turns + 0.5) / turns;
		const float across = sqrt(1 - rise * rise);
		const float3 direction = float3(across * cos(turn), rise, across * sin(turn));
		const float ground = WayToGround(radius, rise), cosine = dot(direction, toLight);
		const float end = ground >= 0 ? ground : WayToTop(radius, rise);
		float3 left = 1;
		float last = 0;
		for (uint j = 1; j <= steps; j++)
		{
			const float next = end * Square(float(j) / steps), way = (last + next) * 0.5;
			const float there = RadiusAfter(radius, rise, way), height = max(there - GroundRadius, 0);
			const AirHere air = AirAt(g_Moment.Air, height);
			const float3 kept = exp(-air.Loss * (next - last));
			const float3 scattered = left * (air.Rayleigh + air.Haze) * (1 - kept) / air.Loss;
			second += scattered * LightThrough(g_Through, g_Clamp, height, (radius * up + way * cosine) / there) / (4 * Pi);
			again += scattered;
			left *= kept;
			last = next;
		}
		if (ground >= 0)
		{
			const float there = (radius * up + ground * cosine) / GroundRadius;
			second += left * g_Moment.Air.Ground * LightThrough(g_Through, g_Clamp, 0, there) * max(there, 0) / Pi;
		}
	}
	const float count = rows * turns;
	g_Out[at.xy] = float4(log2(max(second / count / (1 - again / count), 1e-12)), 1);
}

// The light of sun and moon that is scattered along a ray, step by step.
struct AirRay
{
	float Radius; // Where it begins.
	float3 Direction;
	float CosineOfSun;
	float CosineOfMoon;
	float2 RayleighPhases; // Of the sun and of the moon.
	float2 HazePhases;
	float3 Light;
	float3 Left; // How much of what is behind comes through.
	float Way;
};

AirRay BeginRay(float height, float3 direction)
{
	AirRay ray;
	ray.Radius = GroundRadius + height;
	ray.Direction = direction;
	ray.CosineOfSun = dot(direction, g_Moment.ToSun);
	ray.CosineOfMoon = dot(direction, g_Moment.ToMoon);
	ray.RayleighPhases = float2(RayleighPhase(ray.CosineOfSun), RayleighPhase(ray.CosineOfMoon));
	const float glow = g_Moment.Air.HazeGlow;
	ray.HazePhases = float2(HazePhase(ray.CosineOfSun, glow), HazePhase(ray.CosineOfMoon, glow));
	ray.Light = 0;
	ray.Left = 1;
	ray.Way = 0;
	return ray;
}

void GoOn(inout AirRay ray, float next)
{
	const float way = (ray.Way + next) * 0.5, there = RadiusAfter(ray.Radius, ray.Direction.y, way);
	const float height = max(there - GroundRadius, 0);
	const AirHere air = AirAt(g_Moment.Air, height);
	const float3 kept = exp(-air.Loss * (next - ray.Way)), all = air.Rayleigh + air.Haze;
	const float sunUp = (ray.Radius * g_Moment.ToSun.y + way * ray.CosineOfSun) / there;
	const float moonUp = (ray.Radius * g_Moment.ToMoon.y + way * ray.CosineOfMoon) / there;
	const float3 fromSun =
		LightThrough(g_Through, g_Clamp, height, sunUp) *
			(air.Rayleigh * ray.RayleighPhases.x + air.Haze * ray.HazePhases.x) +
		LightScattered(g_Scattered, g_Clamp, height, sunUp) * all;
	const float3 fromMoon =
		LightThrough(g_Through, g_Clamp, height, moonUp) *
			(air.Rayleigh * ray.RayleighPhases.y + air.Haze * ray.HazePhases.y) +
		LightScattered(g_Scattered, g_Clamp, height, moonUp) * all;
	ray.Light += ray.Left * (1 - kept) / air.Loss * (g_Moment.SunLight * fromSun + g_Moment.MoonLight * fromMoon);
	ray.Left *= kept;
	ray.Way = next;
}

[numthreads(8, 8, 1)] void AroundMain(uint3 at : SV_DispatchThreadID)
{
	uint2 size;
	g_Out.GetDimensions(size.x, size.y);
	const float2 uv = (at.xy + 0.5) / size;
	const float turn = (uv.x - 0.5) * 2 * Pi + g_Moment.SunTurn, height = uv.y * uv.y * Pi / 2;
	AirRay ray = BeginRay(EyeHeight, float3(sin(turn) * cos(height), sin(height), cos(turn) * cos(height)));
	const float end = WayToTop(ray.Radius, ray.Direction.y);
	const uint steps = 40;
	for (uint i = 1; i <= steps; i++)
		GoOn(ray, end * Square(float(i) / steps));
	g_Out[at.xy] = float4(ray.Light + g_Moment.NightGlow, 1);
}

// The sky as it lights things: with its clouds, but without the discs of sun and moon, which are lights of their own.
[numthreads(8, 8, 6)] void CubeMain(uint3 at : SV_DispatchThreadID)
{
	uint3 size;
	g_SidesOut.GetDimensions(size.x, size.y, size.z);
	const float3 direction = DirectionOf(at, size.x);
	const float3 level = normalize(float3(direction.x, max(direction.y, 0), direction.z));
	float3 light = g_Around.SampleLevel(g_Turning, PlaceAround(level, g_Moment.SunTurn), 0).rgb;
	const float3 through = LightThrough(g_Through, g_Clamp, EyeHeight, level.y);
	const CloudCover clouds = CloudsIn(g_Moment, g_Noise, g_Wrap, direction, through, 2);
	light = light * (1 - 0.25 * clouds.Veil) + clouds.Light;
	light = lerp(g_Moment.GroundLight, light * g_Moment.SkyOnThings, BlendAtHorizon(direction.y));
	g_SidesOut[at] = float4(min(light, 60000), 1);
}

// What lies between the camera and what it sees: for each distance the light that the haze adds, and how much of what is
// behind it comes through.
[numthreads(8, 8, 1)] void VolumeMain(uint3 at : SV_DispatchThreadID)
{
	float3 direction = g_Frame.CameraForward;
	if (!g_Frame.IsOrthographic)
	{
		const float2 uv = (at.xy + 0.5) / AirVolumeSize;
		const float4 there = mul(g_Frame.WorldFromClip, float4(uv * float2(2, -2) + float2(-1, 1), 1, 1));
		direction = normalize(there.xyz / there.w - g_Frame.CameraPosition);
	}
	// As the sky is seen, so that what is far away fades into just what is drawn behind it.
	direction.y = direction.y < 0 ? min(direction.y + SeenHeight(0), SeenHeight(0)) : SeenHeight(direction.y);
	direction.xz *= sqrt(1 - direction.y * direction.y) / max(length(direction.xz), 1e-6);
	AirRay ray = BeginRay(EyeHeight + clamp(g_Frame.CameraPosition.y * 0.001, 0.0, 20.0), direction);
	const uint steps = 2;
	for (uint slice = 0; slice < AirVolumeSize; slice++)
	{
		for (uint i = 1; i <= steps; i++)
			GoOn(ray, AirVolumeReach * Square((slice + float(i) / steps) / AirVolumeSize));
		// The night's own glow is the same all round, so what is far away fades into just that.
		const float3 light = ray.Light + g_Moment.NightGlow * (1 - ray.Left);
		g_LightOut[uint3(at.xy, slice)] = float4(Soften(light, g_Moment.Brightest), 1);
		g_LeftOut[uint3(at.xy, slice)] = float4(ray.Left, 1);
	}
}

// --- noise that repeats, four kinds beside each other ---

// Each mip is made by itself, without what is too fine for it.

float LatticeValue(uint2 at, uint seed)
{
	uint value = at.x * 374761393u + at.y * 668265263u + seed * 2246822519u;
	value = (value ^ (value >> 13)) * 1274126177u;
	return ((value ^ (value >> 16)) & 0xffff) / 65535.0;
}

[numthreads(8, 8, 1)] void NoiseMain(uint3 at : SV_DispatchThreadID)
{
	uint2 size;
	g_NoiseOut.GetDimensions(size.x, size.y);
	float4 sum = 0;
	for (uint channel = 0; channel < 4; channel++)
	{
		float weight = 0.5;
		for (uint cells = 4; cells <= max(size.x / 2, 4); cells *= 2)
		{
			const float2 place = at.xy * float(cells) / size;
			const uint2 first = uint2(place), next = (first + 1) % cells;
			const float2 inside = place - first, share = inside * inside * (3 - 2 * inside);
			const uint seed = channel * 31 + cells;
			sum[channel] += weight * lerp(lerp(LatticeValue(first, seed), LatticeValue(uint2(next.x, first.y), seed), share.x),
				lerp(LatticeValue(uint2(first.x, next.y), seed), LatticeValue(next, seed), share.x), share.y);
			weight *= 0.55;
		}
	}
	// The sum lies around a half of all weights, 1.08, and hardly ever as far from there as it could.
	g_NoiseOut[at.xy] = saturate((sum - 0.54) * 1.35 + 0.5);
}
