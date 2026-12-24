// Draws sprites and squares of tiles: pictures, or parts of them, that lie flat.
#include "Lighting.hlsli"

StructuredBuffer<SpriteData> g_Sprites : register(t21, space3);
StructuredBuffer<FrameData> g_Frames : register(t22, space3);
StructuredBuffer<uint> g_Tiles : register(t23, space3);
Texture2D<float> g_SceneDepth : register(t20, space2); // Only for the mask.

struct SpriteDrawn
{
	precise float4 Position : SV_Position;
	float3 World : WORLD;
	float2 At : AT; // Of a sprite from 0 to 1, of tiles in cells; from the lower left corner.
	nointerpolation uint Index : SPRITE;
};

SpriteDrawn SpriteVertex(uint vertex : SV_VertexID)
{
	const uint index = vertex / 6, corner = vertex % 6;
	const SpriteData sprite = g_Sprites[index];
	SpriteDrawn output;
	output.At = float2(0x32u >> corner & 1, 0x2cu >> corner & 1); // Two triangles.
	float2 along = output.At;
	if (sprite.Flags & SpriteIsTiles)
	{
		output.At *= TilesAcross;
		// From the map's own corner, so that squares beside each other end exactly where the next one begins.
		along = output.At + (int2)sprite.Extent;
	}
	precise float3 world = sprite.Corner + sprite.Right * along.x + sprite.Up * along.y;
	output.World = world;
	output.Position = mul(g_Frame.ClipFromWorld, float4(world, 1));
	output.Index = index;
	return output;
}

uint2 Unpack(uint two)
{
	return uint2(two & 0xffff, two >> 16);
}

// One of the smaller and smaller pictures. `at` and the frame's corners are in pixels of the largest. What is asked for
// stays inside the frame: only those pixels count that lie in it as a whole, so that nothing of its neighbours is seen.
float4 SampleMip(FrameData frame, float2 at, uint mip)
{
	const float scale = 1u << mip;
	const float2 first = Unpack(frame.At), end = first + Unpack(frame.Size);
	const float2 inside = clamp(at / scale, ceil(first / scale) + 0.5, floor(end / scale) - 0.5);
	const float2 size = max(Unpack(frame.PictureSize) >> mip, 1);
	const uint place = NonUniformResourceIndex(frame.Texture);
	return g_Textures[place].SampleLevel(g_Samplers[SmoothClampedSampler], inside / size, mip);
}

// `at`: pixels to the right and down from the frame's upper left corner. `acrossX` and `acrossY`: how far that moves from
// one pixel of the screen to the next. The colour is multiplied with the opacity already.
float4 SampleFrame(FrameData frame, float2 at, float2 acrossX, float2 acrossY)
{
	if (frame.Flags & FrameIsPlain)
		return 1;
	const float2 size = Unpack(frame.Size);
	const float most = min(frame.Flags & FrameLastMip, floor(log2(min(size.x, size.y) + 1)) - 1);
	const float level = clamp(0.5 * log2(max(dot(acrossX, acrossX), dot(acrossY, acrossY))), 0, max(most, 0));
	at += Unpack(frame.At);
	if (level == 0 && (frame.Flags & FrameIsPixelated))
	{
		// Squares whose edges are as soft as a pixel of the screen is wide. If they lie exactly on its pixels, they are as
		// sharp as can be; if not, they are at least all of the same size.
		const float2 wide = max(abs(acrossX) + abs(acrossY), 1e-6);
		const float2 edge = floor(at + 0.5);
		at = edge + clamp((at - edge) / wide, -0.5, 0.5);
	}
	const uint mip = (uint)level;
	const float4 color = SampleMip(frame, at, mip);
	return level > mip ? lerp(color, SampleMip(frame, at, mip + 1), level - mip) : color;
}

// Along one side of a window that is `extent` pixels long, for a frame of `size`: the borders keep their size, or get
// smaller together where there is no room for them. Returns the place in the frame, and how fast it goes there.
float2 Slice(float at, float extent, float size, float first, float last)
{
	const float both = first + last, room = min(extent / max(both, 1e-3), 1);
	if (at < first * room)
		return float2(at / room, 1 / room);
	if (at > extent - last * room)
		return float2(size - (extent - at) / room, 1 / room);
	const float speed = (size - both) / max(extent - both * room, 1e-3);
	return float2(first + (at - first * room) * speed, speed);
}

// False: nothing is there.
bool GetColor(SpriteDrawn input, SpriteData sprite, out float4 color, out bool isMissing)
{
	const float2 acrossX = ddx(input.At), acrossY = ddy(input.At);
	color = 0;
	isMissing = false;
	if (sprite.Flags & SpriteIsTiles)
	{
		const float2 cell = clamp(floor(input.At), 0, TilesAcross - 1);
		const uint tile = g_Tiles[sprite.FirstTile + (uint)cell.y * TilesAcross + (uint)cell.x];
		if (tile == NoTile)
			return false;
		const FrameData frame = g_Frames[tile == MissingTile ? 1 : sprite.Frame + (tile & TileFrame)];
		const float2 size = Unpack(frame.Size);
		float2 at = input.At - cell, moveX = acrossX, moveY = acrossY;
		if (tile & TileIsTurned)
		{
			at = float2(at.y, 1 - at.x);
			moveX = moveX.yx;
			moveY = moveY.yx;
		}
		if (tile & TileIsFlippedX)
			at.x = 1 - at.x;
		if (tile & TileIsFlippedY)
			at.y = 1 - at.y;
		isMissing = frame.Flags & FrameIsMissing;
		color = SampleFrame(frame, float2(at.x, 1 - at.y) * size, moveX * size, moveY * size);
		return color.a > 0;
	}

	const FrameData frame = g_Frames[sprite.Frame];
	const float2 size = Unpack(frame.Size);
	isMissing = frame.Flags & FrameIsMissing;
	float2 at = float2(input.At.x, 1 - input.At.y), speed = size;
	if (sprite.Flags & SpriteIsTiled)
	{
		const float2 extent = asfloat(sprite.Extent);
		at = fmod(at * extent, size);
		speed = extent;
	}
	else if (sprite.Flags & SpriteIsSliced)
	{
		const float2 extent = asfloat(sprite.Extent);
		const float2 first = Unpack(frame.Border.x), last = Unpack(frame.Border.y);
		const float2 x = Slice(at.x * extent.x, extent.x, size.x, first.x, last.x);
		const float2 y = Slice(at.y * extent.y, extent.y, size.y, first.y, last.y);
		at = float2(x.x, y.x);
		speed = float2(x.y, y.y) * extent;
	}
	else
		at *= size;
	color = SampleFrame(frame, at, acrossX * speed, acrossY * speed);
	return color.a > 0;
}

float4 Tint(SpriteData sprite)
{
	return float4(f16tof32(sprite.Color.x), f16tof32(sprite.Color.x >> 16), f16tof32(sprite.Color.y),
		f16tof32(sprite.Color.y >> 16));
}

float4 SpritePixel(SpriteDrawn input) : SV_Target
{
	const SpriteData sprite = g_Sprites[input.Index];
	float4 color;
	bool isMissing;
	if (!GetColor(input, sprite, color, isMissing))
		discard;
	const float exposure = g_Exposure[0].Used;
	const float4 tint = Tint(sprite);
	const float opacity = saturate(color.a * tint.a);
	float3 light = color.rgb / color.a * tint.rgb;
	if (isMissing)
		light = select((uint(input.Position.x) / 8 + uint(input.Position.y) / 8) % 2 == 0, float3(1, 0, 1),
			float3(0.02, 0, 0.02));
	else if (sprite.Flags & SpriteIsLit)
	{
		Surface surface;
		surface.Color = light;
		surface.Opacity = opacity;
		surface.FlatNormal = normalize(cross(sprite.Right, sprite.Up));
		const float3 toEye =
			g_Frame.IsOrthographic ? -g_Frame.CameraForward : g_Frame.CameraPosition - input.World;
		if (dot(surface.FlatNormal, toEye) < 0) // Both of its sides are its front.
			surface.FlatNormal = -surface.FlatNormal;
		surface.Normal = surface.FlatNormal;
		surface.Metalness = 0;
		surface.Roughness = 1;
		surface.Occlusion = 1;
		surface.Emission = 0;
		light = Shade(surface, input.World, input.Position.xy, 1) * exposure;
	}
	const bool addsLight = sprite.Flags & SpriteAddsLight;
	light = SeeThroughAir(light, input.World, input.Position.xy, exposure);
	if (addsLight) // The haze before it is there already.
		light -= SeeThroughAir(0, input.World, input.Position.xy, exposure);
	light = clamp(light, 0, 60000);
	return float4(light * opacity, addsLight ? 0 : opacity);
}

// As MaskPixel, for what is outlined.
float2 SpriteMaskPixel(SpriteDrawn input) : SV_Target
{
	const SpriteData sprite = g_Sprites[input.Index];
	float4 color;
	bool isMissing;
	if (!GetColor(input, sprite, color, isMissing) || color.a < LeastSolid)
		discard;
	const bool isSeen = input.Position.z >= g_SceneDepth.Load(int3(input.Position.xy, 0)) * 0.999;
	return float2((sprite.Flags >> SpriteOutlineShift) * 0.5, isSeen ? 1 : 0);
}
