#pragma once
// What a surface is made of, with the meaning glTF gives to each value: metallic-roughness.
#include "Engine/Assets/Asset.h"
#include "Engine/Reflect/Type.h"

namespace Engine
{

enum class MaterialMode : uint8_t
{
	Opaque,
	Cutout,      // There where the opacity is high enough, nothing elsewhere: leaves, fences.
	Transparent, // Lets through what is behind it.
};
void Describe(EnumBuilder<MaterialMode>& type);

struct Material
{
	static constexpr const char* s_AssetKind = "Material";

	MaterialMode Mode = MaterialMode::Opaque;
	float CutoutLevel = 0.5f;
	bool IsTwoSided = false;
	bool IsUnlit = false;

	vec4 Color{1.0f};
	AssetId ColorTexture;
	float Metalness = 0;
	float Roughness = 0.5f;
	AssetId MetalRoughTexture;
	AssetId NormalTexture;
	float NormalStrength = 1;
	AssetId OcclusionTexture;
	float OcclusionStrength = 1;
	bool OcclusionOnSecondUv = false;
	vec3 Emission{0.0f};
	float EmissionStrength = 1;
	AssetId EmissionTexture;

	vec2 Tiling{1.0f};
	vec2 Offset{0.0f};
	float Turn = 0;
};
void Describe(StructBuilder<Material>& type);

inline constexpr int s_MaterialFormat = 1;

Result<Material> LoadMaterialFile(const std::filesystem::path& path);
Result<void> SaveMaterialFile(const std::filesystem::path& path, const Material& material);
AssetImporter MakeMaterialImporter(); // .material

} // namespace Engine
