#pragma once
// What the code that is written from a shader's nodes (Engine/ShaderGraph/ShaderWriter.h) is made of: the place that is
// drawn, the numbers that are set in the nodes, and a function for each node that is more than a line.
#include "Scene.hlsli"
#include "Surface.hlsli"

StructuredBuffer<uint4> g_ShaderValues : register(t24, space0);

struct ShaderPoint
{
	float3 World;	 // Where it is, in metres,
	float3 Object;	 // in metres of the mesh, before the thing was placed,
	float3 Origin;	 // and where the thing itself stands in the world.
	float2 Uv;		 // With the material's Tiling, Offset and Turn.
	float2 SecondUv;
	float4 Color;	 // Painted on the mesh. White where nothing is.
	float3 Normal;	 // In the world, on the side that is seen.
	float4 Tangent;	 // The way along which U grows. W: -1 where the texture lies mirrored.
	float3 ToEye;
	float Distance;	 // From the eye.
	float Seconds;	 // Of the game.
	bool IsFront;
	MaterialData Material; // What is set in the material itself.
	uint FirstValue;
};

struct GraphDrawn
{
	precise float4 Position : SV_Position;
	float3 World : WORLD;
	float3 Object : OBJECT;
	float3 Normal : NORMAL;
	float4 Tangent : TANGENT;
	float2 Uv : TEXCOORD0;
	float2 SecondUv : TEXCOORD1;
	float4 Color : COLOR;
	nointerpolation uint Instance : INSTANCE;
};

ShaderPoint PointOf(GraphDrawn input, bool isFront, float3 toEye, float distance, float seconds)
{
	const Instance instance = g_Instances[input.Instance];
	ShaderPoint at;
	at.World = input.World;
	at.Object = input.Object;
	at.Origin = float3(instance.WorldRow0.w, instance.WorldRow1.w, instance.WorldRow2.w);
	at.Uv = input.Uv;
	at.SecondUv = input.SecondUv;
	at.Color = input.Color;
	at.Normal = normalize(isFront ? input.Normal : -input.Normal);
	at.Tangent = input.Tangent;
	at.ToEye = toEye;
	at.Distance = distance;
	at.Seconds = seconds;
	at.IsFront = isFront;
	at.Material = g_Materials[instance.Material];
	at.FirstValue = instance.FirstValue;
	return at;
}

Surface PlainSurface(ShaderPoint at)
{
	Surface surface;
	surface.Color = 0;
	surface.Opacity = 1;
	surface.Normal = at.Normal;
	surface.FlatNormal = at.Normal;
	surface.Metalness = 0;
	surface.Roughness = 0.5;
	surface.Occlusion = 1;
	surface.Emission = 0;
	return surface;
}

float4 ValueAt(ShaderPoint at, uint index)
{
	return asfloat(g_ShaderValues[at.FirstValue + index]);
}

uint ImageAt(ShaderPoint at, uint index)
{
	return g_ShaderValues[at.FirstValue + index].x;
}

// --- from one sort to another, and sums that have an answer for every number ---

float MeanOf(float3 value)
{
	return dot(value, 1.0 / 3);
}

float3 NormalOr(float3 direction, float3 otherwise)
{
	const float squared = dot(direction, direction);
	return squared > 1e-12 ? direction / sqrt(squared) : otherwise;
}

float Divide(float a, float b)
{
	return b == 0 ? 0 : a / b;
}

float3 Divide(float3 a, float3 b)
{
	return float3(Divide(a.x, b.x), Divide(a.y, b.y), Divide(a.z, b.z));
}

float PowerOf(float a, float b)
{
	return b == 0 ? 1 : a <= 0 ? 0 : pow(a, b);
}

float3 PowerOf(float3 a, float b)
{
	return float3(PowerOf(a.x, b), PowerOf(a.y, b), PowerOf(a.z, b));
}

float Modulo(float a, float b) // Has the sign of b, so that it goes on evenly through zero.
{
	return b == 0 ? 0 : a - b * floor(a / b);
}

float Between(float from, float to, float value) // How far from the one to the other it is, 0 to 1.
{
	return to <= from ? (value >= to ? 1 : 0) : saturate((value - from) / (to - from));
}

float SmoothStep(float from, float to, float value)
{
	const float share = from <= to ? Between(from, to, value) : 1 - Between(to, from, value);
	return share * share * (3 - 2 * share);
}

float3 TurnAround(float3 value, float3 degrees) // X, then Y, then Z.
{
	float3 s, c;
	sincos(radians(degrees), s, c);
	value.yz = float2(value.y * c.x - value.z * s.x, value.y * s.x + value.z * c.x);
	value.xz = float2(value.x * c.y + value.z * s.y, value.z * c.y - value.x * s.y);
	value.xy = float2(value.x * c.z - value.y * s.z, value.x * s.z + value.y * c.z);
	return value;
}

// --- textures ---

float3 CellOf(float3 place) // Three numbers from 0 to 1, others for each cell of space (Jarzynski and Olano 2020).
{
	uint3 v = uint3(int3(floor(place)));
	v = v * 1664525u + 1013904223u;
	v.x += v.y * v.z;
	v.y += v.z * v.x;
	v.z += v.x * v.y;
	v ^= v >> 16u;
	v.x += v.y * v.z;
	v.y += v.z * v.x;
	v.z += v.x * v.y;
	return float3(v) / 4294967295.0;
}

// The noises go through their corners, layers and channels in loops, although there are only a few: the compiler puts each
// function where it is called, and with a copy for every corner a shader of ten noises took it seconds.
float GradientNoise(float3 place) // About -1 to 1.
{
	const float3 cell = floor(place), f = place - cell, u = f * f * f * (f * (f * 6 - 15) + 10);
	float sum = 0;
	[loop] for (int i = 0; i < 8; i++)
	{
		const float3 corner = float3(i & 1, (i >> 1) & 1, i >> 2), share = lerp(1 - u, u, corner);
		const float slope = dot(normalize(CellOf(cell + corner) * 2 - 1 + 1e-4), f - corner);
		sum += slope * share.x * share.y * share.z;
	}
	return sum * 1.4;
}

float LayeredNoise(float3 place, float detail, float roughness) // 0 to 1.
{
	float sum = 0, weight = 0, each = 1;
	detail = clamp(detail, 0, 8);
	[loop] for (int i = 0; i <= int(ceil(detail)); i++)
	{
		const float share = each * saturate(detail - i + 1); // The last layer comes in little by little.
		sum += GradientNoise(place) * share;
		weight += share;
		place = place * 2 + 17.3;
		each *= roughness;
	}
	return saturate(sum / max(weight, 1e-4) * 0.5 + 0.5);
}

float3 OnlyAt(int channel)
{
	return float3(channel == 0, channel == 1, channel == 2);
}

// Three noises beside each other, or only the first of them if `count` is 1.
float3 NoiseTexture(float3 place, float scale, float detail, float roughness, float distortion, int count)
{
	place *= scale;
	if (distortion != 0)
	{
		const float3 shifts = float3(13.5, 41.2, 71.7);
		float3 aside = 0;
		[loop] for (int axis = 0; axis < 3; axis++)
			aside += GradientNoise(place + dot(shifts, OnlyAt(axis))) * OnlyAt(axis);
		place += distortion * aside;
	}
	const float3 shifts = float3(0, 37.1, 93.4);
	float3 noise = 0;
	[loop] for (int i = 0; i < count; i++)
		noise += LayeredNoise(place + dot(shifts, OnlyAt(i)), detail, roughness) * OnlyAt(i);
	return noise;
}

float VoronoiTexture(float3 place, float scale, float randomness, bool showsEdges, bool isSolid, out float3 color)
{
	place *= scale;
	if (!isSolid)
		place.z = 0;
	const float3 cell = floor(place), within = place - cell;
	const int deep = isSolid ? 1 : 0;
	float nearest = 8, second = 8;
	color = 0;
	[loop] for (int z = -deep; z <= deep; z++)
		[loop] for (int y = -1; y <= 1; y++)
			[loop] for (int x = -1; x <= 1; x++)
			{
				const float3 other = float3(x, y, z);
				float3 away = other + lerp(0.5, CellOf(cell + other), saturate(randomness)) - within;
				if (!isSolid)
					away.z = 0;
				const float distance = length(away);
				if (distance < nearest)
				{
					second = nearest;
					nearest = distance;
					color = CellOf(cell + other + 101);
				}
				else if (distance < second)
					second = distance;
			}
	return showsEdges ? second - nearest : nearest;
}

float CheckerTexture(float3 place, float scale)
{
	const int3 cell = int3(floor(place * scale + 1e-4)); // A little more, or a face that lies at zero would flicker.
	return float((cell.x + cell.y + cell.z) & 1);
}

float GradientTexture(float3 place, int shape)
{
	const float x = saturate(place.x);
	if (shape == 1)
		return x * x;
	if (shape == 2)
		return x * x * (3 - 2 * x);
	if (shape == 3)
		return saturate((place.x + place.y) / 2);
	if (shape == 4)
		return atan2(place.y, place.x) / (2 * Pi) + 0.5;
	if (shape == 5)
		return saturate(1 - length(place));
	return x;
}

float WaveTexture(float3 place, float scale, float distortion, float phase, bool isRings, int profile)
{
	float along = (isRings ? length(place) : place.x) * scale + phase;
	if (distortion != 0)
		along += distortion * GradientNoise(place * scale);
	if (profile == 1)
		return frac(along);
	if (profile == 2)
		return abs(frac(along) * 2 - 1);
	return sin(along * 2 * Pi) * 0.5 + 0.5;
}

float4 SampleImage(ShaderPoint at, uint texture, float2 uv)
{
	if (texture == NoTexture)
		return 1;
	float4 color = SampleTexture(texture, uv);
	if (at.Material.Flags & MaterialIsCutout) // As CutOut in Scene.hlsli, or leaves would get thinner with distance.
	{
		const uint place = NonUniformResourceIndex(texture & 0xffffff), sampler = NonUniformResourceIndex(texture >> 24);
		const float mip = g_Textures[place].CalculateLevelOfDetail(g_Samplers[sampler], uv);
		color.a = saturate(color.a * (1 + max(mip, 0) * 0.25));
	}
	return color;
}

// --- colours ---

float3 ToScreen(float3 color)
{
	color = max(color, 0);
	return select(color <= 0.0031308, color * 12.92, 1.055 * pow(color, 1 / 2.4) - 0.055);
}

float3 FromScreen(float3 color)
{
	return FromSrgb(max(color, 0));
}

float Dodge(float a, float b)
{
	return a <= 0 ? 0 : b >= 1 ? 1 : min(a / (1 - b), 1);
}

float3 Dodge(float3 a, float3 b)
{
	return float3(Dodge(a.x, b.x), Dodge(a.y, b.y), Dodge(a.z, b.z));
}

float Burn(float a, float b)
{
	return a >= 1 ? 1 : b <= 0 ? 0 : 1 - min((1 - a) / b, 1);
}

float3 Burn(float3 a, float3 b)
{
	return float3(Burn(a.x, b.x), Burn(a.y, b.y), Burn(a.z, b.z));
}

float3 ToHsv(float3 color)
{
	const float4 p = color.g < color.b ? float4(color.bg, -1, 2.0 / 3) : float4(color.gb, 0, -1.0 / 3);
	const float4 q = color.r < p.x ? float4(p.xyw, color.r) : float4(color.r, p.yzx);
	const float range = q.x - min(q.w, q.y);
	return float3(abs(q.z + (q.w - q.y) / (6 * range + 1e-10)), range / (q.x + 1e-10), q.x);
}

float3 FromHsv(float3 color)
{
	const float3 parts = abs(frac(color.xxx + float3(1, 2.0 / 3, 1.0 / 3)) * 6 - 3);
	return color.z * lerp(1, saturate(parts - 1), color.y);
}

float3 HueSaturation(float3 color, float hue, float saturation, float brightness, float factor)
{
	float3 hsv = ToHsv(max(color, 0));
	hsv.x = frac(hsv.x + hue + 0.5);
	hsv.y = saturate(hsv.y * saturation);
	hsv.z *= brightness;
	return lerp(color, FromHsv(hsv), factor);
}

// --- normals ---

float3 NormalMap(ShaderPoint at, uint texture, float2 uv, float strength, bool isGreenFlipped)
{
	if (texture == NoTexture)
		return at.Normal;
	float3 bent;
	bent.xy = (SampleTexture(texture, uv).xy * 2 - 1) * strength;
	if (isGreenFlipped)
		bent.y = -bent.y;
	bent.z = sqrt(saturate(1 - dot(bent.xy, bent.xy)));
	const float3 tangent = at.Tangent.xyz * (at.IsFront ? 1 : -1);
	const float3 bitangent = cross(at.Normal, at.Tangent.xyz) * at.Tangent.w;
	return normalize(tangent * bent.x + bitangent * bent.y + at.Normal * max(bent.z, 0.05));
}

// By how the height changes from pixel to pixel (Mikkelsen 2010).
float3 Bump(ShaderPoint at, float height, float strength, float distance, float3 normal)
{
	const float3 acrossX = ddx(at.World), acrossY = ddy(at.World);
	const float3 alongX = cross(acrossY, normal), alongY = cross(normal, acrossX);
	const float area = dot(acrossX, alongX);
	const float3 slope = sign(area) * (ddx(height) * alongX + ddy(height) * alongY);
	const float3 bent = abs(area) * normal - distance * slope;
	return dot(bent, bent) < 1e-24 ? normal : normalize(lerp(normal, normalize(bent), strength));
}

float FresnelOf(ShaderPoint at, float ior, float3 normal) // Schlick 1994.
{
	const float straight = Square((ior - 1) / (ior + 1));
	const float grazing = pow(1 - saturate(dot(NormalOr(normal, at.Normal), at.ToEye)), 5);
	return straight + (1 - straight) * grazing;
}
