// Draws the sky of an atmosphere behind everything: the light in the air, thin clouds, and beyond them sun, moon and
// stars.
#include "AirTables.hlsli"
#include "Clouds.hlsli"

// The numbers go on where those of the scene end (Scene.hlsli), whose frame this shares.
ConstantBuffer<FrameConstants> g_Frame : register(b0, space0);
ConstantBuffer<SkyMoment> g_Moment : register(b1, space1);
Texture2D<float4> g_Through : register(t3, space1);
Texture2D<float4> g_Around : register(t4, space1);
Texture2D<float4> g_Noise : register(t5, space1);
StructuredBuffer<ExposureState> g_Exposure : register(t6, space1);
SamplerState g_Clamp : register(s18, space1);
SamplerState g_Turning : register(s19, space1); // Goes on across, but not up.
SamplerState g_Wrap : register(s20, space1);

// Three numbers from 0 to 1, always the same for a cell, that seem to have nothing to do with it.
float3 NumbersOf(int3 cell, uint seed)
{
	uint value = uint(cell.x) * 374761393u + uint(cell.y) * 668265263u + uint(cell.z) * 2246822519u + seed * 3266489917u;
	float3 numbers;
	for (uint i = 0; i < 3; i++)
	{
		value = (value ^ (value >> 13)) * 1274126177u;
		value ^= value >> 16;
		numbers[i] = (value & 0xffff) / 65535.0;
		value += 2654435769u;
	}
	return numbers;
}

float AngleBetween(float3 a, float3 b) // Also right for very small ones.
{
	return 2 * asin(saturate(0.5 * length(a - b)));
}

float GlowAround(float angle, float radius) // Of haze close to a light, and of the eye itself.
{
	const float degrees = max(angle - radius, 0) * 57.3;
	return 0.16 * exp(-degrees / 0.5) + 0.035 * exp(-degrees / 2.4) + 0.006 * exp(-degrees / 9);
}

float Risen(float up)
{
	return smoothstep(-0.0047, 0.0047, up);
}

// One star in some of the cells of a grid around the sky: few are bright, many faint, some blue and some red.
float3 StarsIn(float3 direction, float cells, float share, float strength, uint seed, float pixel)
{
	const float3 size = abs(direction);
	const uint axis = size.x > size.y && size.x > size.z ? 0 : size.y > size.z ? 1 : 2;
	const float3 side = axis == 0 ? direction.yzx : axis == 1 ? direction.zxy : direction.xyz;
	const float2 at = (atan(side.xy / abs(side.z)) * (4 / Pi) * 0.5 + 0.5) * cells, cell = floor(at);
	const int3 key = int3(cell, axis * 2 + (side.z < 0 ? 1 : 0));
	const float3 place = NumbersOf(key, seed), kind = NumbersOf(key, seed + 1);
	if (place.z > share)
		return 0;
	const float2 star = tan(((cell + 0.2 + 0.6 * place.xy) / cells * 2 - 1) * (Pi / 4));
	const float angle = AngleBetween(float3(side.xy, abs(side.z)), normalize(float3(star, 1)));
	const float bright = pow(kind.x, 9), radius = max(pixel * 0.5, 0.00042), width = radius * (1 + 0.7 * bright);
	const float light = strength * (0.05 + 0.6 * kind.y * kind.y * kind.y + 11 * bright);
	const float3 color = lerp(float3(1, 0.80, 0.62), float3(0.74, 0.86, 1.25), smoothstep(0.0, 0.45, kind.z));
	const float twinkle = 1 + 0.18 * sin(g_Frame.Seconds * (3 + 5 * place.x) + 40 * place.y);
	// In a small picture a star is a whole pixel, which it is not bright enough for.
	return color * (light * twinkle * exp(-angle * angle / (width * width)) *
					   min(1, 4.8e-7 / (radius * radius) + 0.35));
}

float3 MilkyWay(float3 direction) // Brighter toward its middle, and split by dust.
{
	const float3 pole = float3(-0.8677, -0.1981, 0.4560), center = float3(-0.0549, -0.8734, -0.4839);
	const float high = dot(direction, pole), toCenter = dot(direction, center);
	const float along = atan2(dot(direction, cross(pole, center)), toCenter) / (2 * Pi);
	const float2 at = float2(along * 6, high * 1.6); // All round the noise is repeated whole times: there is no seam.
	const float2 wide = g_Noise.SampleLevel(g_Wrap, at / 3, 0).xy;
	const float fine = g_Noise.SampleLevel(g_Wrap, at + wide * 0.12, 0).x;
	const float width = 0.13 + 0.10 * saturate(toCenter), band = exp(-high * high / (width * width));
	const float dust = smoothstep(0.42, 0.72, wide.y * 0.6 + fine * 0.4) *
					   exp(-Square((high + 0.02 - 0.05 * (wide.x - 0.5)) / (0.45 * width)));
	const float light = band * (0.35 + 1.3 * fine * wide.x) * (0.45 + 0.9 * saturate(toCenter * 0.7 + 0.3));
	return light * (1 - 0.8 * dust) *
		   lerp(float3(0.58, 0.74, 1.15), float3(1.0, 0.86, 0.86), saturate(toCenter) * band);
}

float MoonFace(float2 at) // Its dark seas where they are, and the bright rays of a crater.
{
	static const float4 seas[11] = {
		{-0.28, 0.48, 0.30, 1}, {0.26, 0.44, 0.19, 1}, {0.44, 0.14, 0.23, 1}, {0.80, 0.28, 0.10, 1},
		{0.70, -0.06, 0.17, 0.8}, {0.52, -0.26, 0.12, 0.8}, {-0.24, -0.34, 0.22, 0.8}, {-0.60, -0.40, 0.13, 1},
		{-0.64, 0.12, 0.33, 0.9}, {-0.42, -0.14, 0.22, 0.7}, {0.05, 0.02, 0.12, 0.5},
	};
	const float2 wide = g_Noise.SampleLevel(g_Wrap, at * 0.23 + 0.37, 0).xy;
	const float2 fine = g_Noise.SampleLevel(g_Wrap, at * 0.8, 0).xy;
	const float2 bent = at + (wide - 0.5) * 0.30 + (fine - 0.5) * 0.16;
	float dark = 0;
	for (uint i = 0; i < 11; i++)
		dark = max(dark, seas[i].w * (1 - smoothstep(0.72, 1.12, length(bent - seas[i].xy) / seas[i].z)));
	const float2 from = at - float2(-0.13, -0.70); // Tycho.
	const float away = length(from);
	const float ray = g_Noise.SampleLevel(g_Wrap, float2(atan2(from.y, from.x) / Pi, 0.11), 0).x;
	const float bright = ray * ray * ray * exp(-away * 2.4) * 1.1 + exp(-away * away / 0.0016);
	return (0.95 - 0.52 * dark) * (0.82 + 0.36 * fine.y) + 0.35 * bright;
}

float4 AtmospherePixel(ScreenVertex input) : SV_Target
{
	float3 direction = g_Frame.CameraForward;
	if (!g_Frame.IsOrthographic)
	{
		const float4 at = mul(g_Frame.WorldFromClip, float4(input.Uv * float2(2, -2) + float2(-1, 1), 1, 1));
		direction = normalize(at.xyz / at.w - g_Frame.CameraPosition);
	}
	const float pixel = max(2 * g_Frame.ViewScale.y * g_Frame.PixelSize.y, 1e-5); // The angle it spans.
	const float3 level = normalize(float3(direction.x, max(direction.y, 0), direction.z));
	const float3 toSun = g_Moment.ToSun, toMoon = g_Moment.ToMoon;
	const float3 through = LightThrough(g_Through, g_Clamp, EyeHeight, level.y);

	// --- in the air ---

	float3 light = g_Around.SampleLevel(g_Turning, PlaceAround(level, g_Moment.SunTurn), 0).rgb;
	float3 fromSun = direction - toSun;
	fromSun.y *= 1 + 0.12 * exp(-max(toSun.y, 0) * 30); // Air flattens it a little as it touches the horizon.
	const float sunAngle = 2 * asin(saturate(0.5 * length(fromSun))), moonAngle = AngleBetween(direction, toMoon);
	const float3 sunLight = through * g_Moment.SunLight, moonLight = through * g_Moment.MoonLight;
	light += sunLight * (GlowAround(sunAngle, g_Moment.SunRadius) * (0.5 + 1.5 * g_Moment.Air.HazeGlow) * Risen(toSun.y));
	light += moonLight * (GlowAround(moonAngle, g_Moment.MoonRadius) * 1.4 * Risen(toMoon.y));
	const CloudCover clouds = CloudsIn(g_Moment, g_Noise, g_Wrap, direction, through, 0);
	light = Soften(light * (1 - 0.25 * clouds.Veil) + clouds.Light, g_Moment.Brightest);

	// --- beyond it ---

	const float shown = g_Moment.Shown;
	float hidden = 0; // What the moon stands before.
	if (moonAngle < g_Moment.MoonRadius + pixel && toMoon.y > -0.05)
	{
		const float3 side = normalize(cross(g_Moment.StarsZ, toMoon)), top = cross(toMoon, side);
		const float2 at = float2(dot(direction, side), dot(direction, top)) / sin(g_Moment.MoonRadius);
		const float3 normal = side * at.x + top * at.y - toMoon * sqrt(saturate(1 - dot(at, at)));
		const float lit = dot(normal, g_Moment.MoonLitFrom);
		const float day = smoothstep(-0.04, 0.10, lit) * lerp(1, saturate(lit) * 1.2, 0.35);
		const float3 earthshine = float3(0.012, 0.015, 0.022);
		// As bright as looks right at night, and by day no brighter than it is.
		const float nightly = 2.6 * shown + 0.7, real = 0.012 * Luminance(g_Moment.SunLight);
		const float3 face = MoonFace(at) * (day * float3(1, 0.97, 0.90) + earthshine) * through * nightly *
							(1 - exp(-real / nightly - g_Moment.Starlight * 6));
		hidden = saturate((g_Moment.MoonRadius - moonAngle) / pixel + 0.5);
		light += face * hidden * (1 - 0.6 * clouds.Veil);
	}
	if (g_Moment.Starlight > 0.002 && direction.y > 0)
	{
		const float3 at =
			float3(dot(direction, g_Moment.StarsX), dot(direction, g_Moment.StarsY), dot(direction, g_Moment.StarsZ));
		const float3 stars = StarsIn(at, 26, 0.55, 1.0, 0, pixel) + StarsIn(at, 74, 0.6, 0.14, 11, pixel) +
							 StarsIn(at, 150, 0.45, 0.05, 23, pixel);
		light += (stars * g_Moment.Stars + MilkyWay(at) * (0.070 * g_Moment.MilkyWay)) * through *
				 (Square(g_Moment.Starlight) * (1 - hidden) * (1 - 0.8 * clouds.Veil) * (0.2 + 2 * shown));
	}
	if (sunAngle < g_Moment.SunRadius + pixel && direction.y > -0.01)
	{
		const float fromMiddle = sunAngle / g_Moment.SunRadius;
		const float3 limb = pow(max(sqrt(saturate(1 - fromMiddle * fromMiddle)), 0.02), float3(0.40, 0.55, 0.80));
		const float3 color = sunLight / max(Luminance(sunLight), 1e-6);
		const float covered = saturate((g_Moment.SunRadius - sunAngle) / pixel + 0.5) *
							  saturate(Luminance(sunLight) * 40) * smoothstep(0, 0.012, direction.y);
		light += max(color * limb * g_Moment.SunDisc - 0.75 * light, 0) * (covered * (1 - 0.5 * clouds.Veil));
	}

	light = lerp(g_Moment.GroundLight, light, BlendAtHorizon(direction.y));
	return float4(clamp(light * g_Frame.SkyLight * g_Exposure[0].Used, 0, 60000), 1);
}
