#pragma once
// What the program hands to the shaders. Included by both sides, so that they cannot disagree.
#ifdef __cplusplus
#include "Engine/Math/Math.h"

#include <cstdint>

namespace Engine::Shaders
{
using float2 = vec2;
using float3 = vec3;
using float4 = vec4;
using float4x4 = mat4;
using uint = uint32_t;
using uint2 = uvec2;
#endif

static const uint NoTexture = 0xffffffff;
static const uint SamplerCount = 18; // Two filters, and for each three ways to go on along U and three along V.
static const uint MostTextures = 16384;
static const uint MostSuns = 4;
static const uint CascadeCount = 4;
static const uint ClusterColumns = 16;
static const uint ClusterRows = 9;
static const uint ClusterSlices = 24;

static const uint LightIsSun = 0;
static const uint LightIsPoint = 1;
static const uint LightIsSpot = 2;

static const uint MaterialIsCutout = 1;
static const uint MaterialIsTransparent = 2;
static const uint MaterialIsUnlit = 4;
static const uint MaterialUsesSecondUv = 8; // For the occlusion.
static const uint MaterialIsMissing = 16;

static const uint SmoothClampedSampler = 8; // Of the samplers: it goes on at the edges with what is there.
static const uint TilesAcross = 16;			// Of a square of a map.
static const uint NoTile = 0xffffffff;
static const uint MissingTile = 0xfffffffe; // The texture has no such frame.
static const uint TileFrame = 0xffffff;
static const uint TileIsFlippedX = 0x1000000;
static const uint TileIsFlippedY = 0x2000000;
static const uint TileIsTurned = 0x4000000;
static const float LeastSolid = 0.1f; // What is less opaque than this is not part of a sprite's shape.

static const uint FrameLastMip = 0xff;
static const uint FrameIsPixelated = 0x100;
static const uint FrameIsPlain = 0x200; // Without a picture: white.
static const uint FrameIsMissing = 0x400;

static const uint SpriteIsTiles = 1;
static const uint SpriteIsTiled = 2;
static const uint SpriteIsSliced = 4;
static const uint SpriteIsLit = 8;
static const uint SpriteAddsLight = 16;
static const uint SpriteOutlineShift = 8; // Above that: as in Instance.Outline.

static const uint ShowOcclusion = 1;
static const uint ShowNormals = 2;

struct FrameConstants
{
	float4x4 ClipFromWorld;
	float4x4 WorldFromClip;
	float4x4 ViewFromWorld;
	float3 CameraPosition;
	uint IsOrthographic;
	float3 CameraForward;
	float Near;
	float2 ScreenSize;
	float2 PixelSize; // 1 / ScreenSize
	float2 ViewScale; // From clip space to directions in view space, or to metres in an orthographic view.
	float Far;        // Of an orthographic view only.
	float SliceScale;
	float SliceOffset; // slice = log2(depth) * SliceScale + SliceOffset
	uint SunCount;
	int ShadowedSun; // -1: none
	float ShadowDistance;
	float3 SkyTurnX; // The rows of the matrix that turns the world to the sky.
	float SkyLight;  // Its intensity.
	float3 SkyTurnZ;
	float SkyLastMip;
	float Occlusion;
	float SunShadowTexel; // 1 / the maps' size.
	float LampShadowTexel;
	uint Show;
	float AirPerMetre; // How much of the reach of the haze's volume a metre is. 0: there is no haze.
	float Seconds;	   // That this view has been drawn for.
	float Clock;	   // Seconds of the game. Shaders made of nodes move by it.
	uint Unused0;
};

static const uint AirVolumeSize = 32;	  // Pixels across, down and into the distance.
static const float AirVolumeReach = 100; // Kilometres of air.

struct AirMix // What is in the air at sea level, for each kilometre of a ray.
{
	float3 Rayleigh; // Scattered by the air itself.
	float HazeGlow;	 // How far forward haze scatters, 0 to 1.
	float3 Haze;	 // Scattered by haze.
	float Unused0;
	float3 HazeLoss; // Scattered and swallowed by haze.
	float Unused1;
	float3 Ozone; // Swallowed.
	float Unused2;
	float3 Ground; // The colour of the Earth.
	float Unused3;
};

struct SkyMoment // The sky at a time of a day.
{
	AirMix Air;
	float3 ToSun;
	float SunTurn;	   // Where it stands around the vertical, in radians.
	float3 SunLight;   // Above the air.
	float SunRadius;   // Radians.
	float3 ToMoon;
	float MoonRadius;
	float3 MoonLight;
	float Starlight;   // How plainly stars can be seen, 0 to 1.
	float3 NightGlow;  // Of the sky itself, without a moon.
	float Shown;	   // How bright the scene is against noon.
	float3 GroundLight; // What the ground beyond the scene sends back.
	float Clouds;
	float3 CloudLight; // What falls on them, 9 km up.
	float CloudDrift;
	float3 StarsX; // The rows of the matrix that turns the world to the stars.
	float Stars;
	float3 StarsY;
	float MilkyWay;
	float3 StarsZ;
	float SunDisc;	   // How bright the sun itself is drawn.
	float Brightest;   // The sky is drawn no brighter.
	float SkyOnThings; // How much more light falls from it on things than is drawn.
	float Unused0;
	float Unused1;
	float3 MoonLitFrom; // Where the light on the moon's face comes from.
	float Unused2;
};

struct JointMatrix // Leads from a mesh as it was bound to its joints to where the joint takes it.
{
	float4 Row0;
	float4 Row1;
	float4 Row2;
};

struct SkinPush
{
	uint VertexCount;
	uint JointCount;
	uint FirstJoint;  // Of the first character. Those of the next follow.
	uint FirstVertex; // Where to write them.
};

struct Instance
{
	float4 WorldRow0;
	float4 WorldRow1;
	float4 WorldRow2;
	uint Material;
	uint Outline;	 // 0: none. 1: selected. 2: the main one of what is selected.
	uint FirstValue; // Of its shader made of nodes, in the buffer of their values.
	uint Tint;		 // Its colour is multiplied with it. 0: none. TintOf in Scene.hlsli reads it.
};

struct MaterialData
{
	float4 Color;
	float3 Emission;
	float CutoutLevel;
	float Metalness;
	float Roughness;
	float NormalStrength;
	float OcclusionStrength;
	float4 UvTurn; // Two rows.
	float2 UvOffset;
	uint Flags;
	uint ColorTexture; // Its place in the table, and in the upper eight bits its sampler's.
	uint MetalRoughTexture;
	uint NormalTexture;
	uint OcclusionTexture;
	uint EmissionTexture;
};

struct FrameData // A part of a picture. In pixels, two numbers of 16 bits in each: X or left, and above it Y or top.
{
	uint At;
	uint Size;
	uint2 Border; // Left and top, right and bottom.
	uint Texture;
	uint PictureSize;
	uint Flags;
	uint Unused;
};

struct SpriteData // A sprite, or a square of the tiles of a map.
{
	float3 Corner; // Of the picture or the whole map: the lower left one.
	uint Frame;	   // In the buffer of frames. Of tiles: the first one of their texture.
	float3 Right;  // Along its lower side; of tiles along that of one cell.
	uint Flags;
	float3 Up;
	uint FirstTile; // In the buffer of tiles.
	uint2 Color;	// Four numbers of 16 bits.
	uint2 Extent;	// Two floats: how many pixels it is long and high. Of tiles two integers: its first cell.
};

static const uint ItemHasPicture = 1; // Otherwise it is a plain area.
static const uint ItemIsTiled = 2;
static const uint ItemIsSliced = 4;
static const uint ItemIsLetter = 8;
static const uint ItemIsSmooth = 16; // A letter that is not drawn pixel for pixel.
static const uint ItemIsShadow = 32;
static const uint ItemIsInnerShadow = 64; // Of its own edge, into it.
static const uint ItemGradientShift = 8; // As PictureGradient.
static const uint ItemPartShift = 12;	 // As PicturePart.

struct InterfaceItem // Of the interface of a game: a rectangle with round corners, its shadow, or a letter.
{
	float2 At;	 // Where its upper left corner is in the picture,
	float2 X;	 // how far one of its units goes to the right there,
	float2 Y;	 // and one down.
	float2 Size; // In its units. Those of a letter are its pixels.
	uint2 Color; // Four numbers of 16 bits: the screen's and not those of light, as all here. Above 1 for a picture.
	uint2 SecondColor;
	uint2 BorderColor;
	uint Flags;
	uint Frame;	   // In the buffer of frames. Of a letter: where its pixels begin in that of letters.
	float2 Extent; // Of its frame, in the frame's pixels, if it is tiled or sliced. Of a shadow: how far it was moved.
	float Radius;
	float Border;	 // Of a shadow: how much farther it reaches than what throws it.
	float BorderOut; // So much of the border lies around it.
	float Softness;	 // Of a shadow.
	float Part;
	int Clip; // In the buffer of clips. -1: none.
};

struct InterfaceClip // What is outside of it is not seen.
{
	float2 At; // As in InterfaceItem.
	float2 X;
	float2 Y;
	float2 Size;
	float Radius;
	int Next; // What is outside of that is not seen either. -1: that is all.
	uint2 Unused;
};

struct InterfacePush
{
	float2 PixelSize;
	uint IsTargetSrgb;
	uint Dither;
};

struct LightData
{
	float3 Position;
	float InverseRangeSquared;
	float3 Color; // With the intensity.
	uint Kind;
	float3 Direction; // Along which it shines.
	float ShadowSoftness;
	float ConeScale;
	float ConeOffset;
	int FirstShadow; // -1: none. A point light has six.
	uint Unused;
};

struct ShadowView
{
	float4x4 ShadowFromWorld; // To texture coordinates and depth.
	float TexelSize;          // In the world; of a lamp, a metre away from it.
	float Unused0;
	float Unused1;
	float Unused2;
};

struct ClusterRange
{
	uint First;
	uint Count;
};

struct ShadowPush
{
	float4x4 ClipFromWorld;
	float3 Eye; // The camera's, and as FrameConstants.Clock: for shaders made of nodes.
	float Clock;
};

struct NodePicturePush
{
	float2 Corner; // Of its square in the target, in pixels.
	float Size;
	float Clock; // As FrameConstants.Clock.
	uint FirstValue;
	uint Material;
	uint Unused0;
	uint Unused1;
};

struct OcclusionPush
{
	float Radius;
	uint Mip;
	uint Unused0;
	uint Unused1;
};

struct SkyPush
{
	float3 Color; // Of a sky without a picture.
	uint HasPicture;
	uint Size;
	uint SourceSize;
	float Roughness;
	uint IsDiffuse;
	uint Samples;
	uint Unused0;
	uint Unused1;
	uint Unused2;
};

struct BloomPush
{
	float2 SourcePixel; // 1 / size
	uint2 TargetSize;
	uint IsFirst;
	float Spread;
	uint Unused0;
	uint Unused1;
};

struct ExposurePush
{
	float Compensation; // As factors, not in EV.
	float Darkest;
	float Brightest;
	float Adaptation; // How much of the way to the new value is gone, 0 to 1.
	uint IsAutomatic;
	uint2 Size;
	uint Unused;
};

struct FinishPush
{
	float2 PixelSize;
	float Bloom;
	uint Tone;
	uint IsTargetSrgb;
	uint Dither;
	uint Unused0;
	uint Unused1;
};

struct OverlayPush // Colours in the screen's numbers.
{
	float4 Outline;
	float4 MainOutline;
	float4 GridColor;
	float3 AxisX;
	float GridStep; // Metres. 0: no grid.
	float3 AxisZ;
	float OutlineWidth; // Pixels. 0: nothing is outlined.
	uint IsTargetSrgb;
	float OutlineTurn; // How far OutlineRun has gone around, 0 to 1.
	float GlowWidth;   // Pixels beyond the line. 0: it does not glow.
	float Glow;        // How strongly, 0 to 1.
	float3 OutlineRun; // Goes around the main line.
	float Unused0;
	float2 OutlineMiddle; // Around this pixel.
	float Unused1;
	float Unused2;
};

struct OverlayLine
{
	float4 Color;
	float3 From;
	float Width; // Pixels.
	float3 To;
	float Behind; // The share of it that is seen where something hides it.
};

struct OverlayFace
{
	float4 Color;
	float4 Corners[4]; // The last number of the first one: the share that is seen where something hides it.
};

// What the exposure pass keeps from one picture to the next.
struct ExposureState
{
	float Used;    // What this picture's light was multiplied with while it was drawn.
	float Current; // What it should have been.
};

#ifdef __cplusplus
} // namespace Engine::Shaders
#endif
