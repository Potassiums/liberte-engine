#pragma once
// The components that say how a scene looks.
//
// Light is counted as glTF does: a sun in lux, lamps in candela. A white surface that a light of 3.14 lux hits straight
// on is as bright as white can be on a screen, at an exposure of 0. Only the proportions matter, so a scene may as well
// be lit by a sun of 3 as by one of 100 000 and an exposure to match.
#include "Engine/Core/Id.h"
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

#include <vector>

namespace Engine
{

class ComponentRegistry;

struct MeshRenderer
{
	AssetId Mesh;
	std::vector<AssetId> Materials; // For each part of the mesh; one that is missing or null: the mesh's own.
	bool CastsShadows = true;
};
void Describe(StructBuilder<MeshRenderer>& type);

enum class Projection : uint8_t
{
	Perspective,
	Orthographic,
};
void Describe(EnumBuilder<Projection>& type);

struct Camera // Looks along -Z.
{
	Projection Kind = Projection::Perspective;
	float FieldOfView = 60;
	float Height = 10;
	float PixelsPerMetre = 0;
	float Near = 0.1f;
	int Priority = 0;
};
void Describe(StructBuilder<Camera>& type);

struct DirectionalLight // Shines along -Z, everywhere.
{
	vec3 Color{1.0f};
	float Intensity = 3;
	bool CastsShadows = true;
	float ShadowSoftness = 0.03f;
	float ShadowDistance = 100;
};
void Describe(StructBuilder<DirectionalLight>& type);

struct PointLight
{
	vec3 Color{1.0f};
	float Intensity = 10;
	float Range = 10;
	bool CastsShadows = false;
	float ShadowSoftness = 0.03f;
};
void Describe(StructBuilder<PointLight>& type);

struct SpotLight // Shines along -Z.
{
	vec3 Color{1.0f};
	float Intensity = 20;
	float Range = 15;
	float InnerAngle = 20;
	float OuterAngle = 30;
	bool CastsShadows = true;
	float ShadowSoftness = 0.03f;
};
void Describe(StructBuilder<SpotLight>& type);

struct Sky // What is behind everything, and the light that comes from there.
{
	AssetId Texture;
	vec3 Color{0.25f, 0.3f, 0.4f};
	float Intensity = 1;
	float Turn = 0;
	bool IsVisible = true;
};
void Describe(StructBuilder<Sky>& type);

enum class Tonemapper : uint8_t
{
	Filmic,
	Neutral,
	None,
};
void Describe(EnumBuilder<Tonemapper>& type);

struct PostEffects
{
	float Exposure = 0;
	bool AutoExposure = false;
	float DarkestExposure = -4;
	float BrightestExposure = 4;
	float AdaptationSpeed = 2;
	Tonemapper Tone = Tonemapper::Filmic;
	float Bloom = 0.04f;
	float Occlusion = 1;
	float OcclusionRadius = 0.6f;
	bool AntiAliasing = true;
};
void Describe(StructBuilder<PostEffects>& type);

void AddRenderComponents(ComponentRegistry& components); // With those of SpriteComponents.h.

} // namespace Engine
