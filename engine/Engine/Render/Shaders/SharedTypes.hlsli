// What the program hands to the shaders. Included by both sides, so that they cannot disagree.
#ifdef __cplusplus
#pragma once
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
	uint Unused0;
	uint Unused1;
	uint Unused2;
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

// What the exposure pass keeps from one picture to the next.
struct ExposureState
{
	float Used;    // What this picture's light was multiplied with while it was drawn.
	float Current; // What it should have been.
};

#ifdef __cplusplus
} // namespace Engine::Shaders
#endif
