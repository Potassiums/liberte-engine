#include "Engine/Assets/Material.h"

#include "Engine/Assets/ContentFile.h"

namespace Engine
{

void Describe(EnumBuilder<MaterialMode>& type)
{
	type.Name("MaterialMode");
	type.Value("Opaque", MaterialMode::Opaque);
	type.Value("Cutout", MaterialMode::Cutout);
	type.Value("Transparent", MaterialMode::Transparent);
}

void Describe(StructBuilder<Material>& type)
{
	constexpr FieldOptions share = {.Min = 0, .Max = 1};
	const auto texture = [](std::string_view note) { return FieldOptions{.Note = note, .AssetKind = "Texture"}; };
	const auto noted = [](FieldOptions options, std::string_view note)
	{
		options.Note = note;
		return options;
	};
	type.Name("Material");
	type.Field("Mode", &Material::Mode,
		{.Note = "Opaque; Cutout: nothing is there where the opacity is below CutoutLevel; Transparent: what is behind "
				 "shows through by the opacity"});
	type.Field("CutoutLevel", &Material::CutoutLevel, share);
	type.Field("IsTwoSided", &Material::IsTwoSided, {.Note = "Whether it is seen from behind as well"});
	type.Field("IsUnlit", &Material::IsUnlit, {.Note = "Shows its colour as it is, whatever the light"});
	type.Field("Shader", &Material::Shader,
		{.Note = "Nodes that say what the surface is like, in place of all colours, textures and numbers below. Null: "
				 "none. A MaterialValues node gives them the ones of this material",
			.AssetKind = "Shader"});
	type.Field("Color", &Material::Color,
		{.Note = "Linear, with the opacity last. Multiplied with the texture", .Min = 0, .Max = 1, .IsColor = true});
	type.Field("ColorTexture", &Material::ColorTexture, texture("Colour, and opacity in its alpha"));
	type.Field("Metalness", &Material::Metalness, noted(share, "0: no metal; 1: metal. Multiplied with the texture"));
	type.Field(
		"Roughness", &Material::Roughness, noted(share, "0: like a mirror; 1: matt. Multiplied with the texture"));
	type.Field("MetalRoughTexture", &Material::MetalRoughTexture, texture("Roughness in green, metalness in blue"));
	type.Field("NormalTexture", &Material::NormalTexture, texture("A normal map whose green points up"));
	type.Field("NormalStrength", &Material::NormalStrength, {.Min = 0, .Max = 10});
	type.Field("OcclusionTexture", &Material::OcclusionTexture, texture("Shade in corners, in red"));
	type.Field("OcclusionStrength", &Material::OcclusionStrength, share);
	type.Field("OcclusionOnSecondUv", &Material::OcclusionOnSecondUv,
		{.Note = "Whether the occlusion texture lies on the mesh's second set of texture coordinates"});
	type.Field("Emission", &Material::Emission,
		{.Note = "Light of its own. Multiplied with the texture and the strength", .Min = 0, .IsColor = true});
	type.Field("EmissionStrength", &Material::EmissionStrength, {.Min = 0});
	type.Field("EmissionTexture", &Material::EmissionTexture, texture(""));
	type.Field("Tiling", &Material::Tiling, {.Note = "How often the textures repeat"});
	type.Field("Offset", &Material::Offset);
	type.Field("Turn", &Material::Turn, {.Note = "Of the textures, clockwise", .Unit = "degrees"});
}

Result<Material> LoadMaterialFile(const std::filesystem::path& path)
{
	Material material;
	if (const Result<void> good = LoadContentFile(path, Material::s_AssetKind, TypeOf<Material>(), &material); !good)
		return good.GetError();
	return material;
}

Result<void> SaveMaterialFile(const std::filesystem::path& path, const Material& material)
{
	return SaveContentFile(path, Material::s_AssetKind, TypeOf<Material>(), &material);
}

namespace
{

class MaterialFile : public AssetFile
{
public:
	explicit MaterialFile(std::filesystem::path path)
		: m_Path(std::move(path))
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		Result<Material> material = LoadMaterialFile(m_Path);
		if (!material)
			return material.GetError();
		return std::shared_ptr<const void>(std::make_shared<Material>(material.Take()));
	}

private:
	std::filesystem::path m_Path;
};

} // namespace

AssetImporter MakeMaterialImporter()
{
	return {.Kind = Material::s_AssetKind,
		.Extensions = {".material"},
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<MaterialFile>(source.Path)); },
		.Content = &TypeOf<Material>(),
		.ReadContent = [](const std::filesystem::path& path, void* content) -> Result<void>
		{
			Result<Material> material = LoadMaterialFile(path);
			if (!material)
				return material.GetError();
			*static_cast<Material*>(content) = material.Take();
			return {};
		},
		.WriteContent = [](const std::filesystem::path& path, const void* content)
		{ return SaveMaterialFile(path, *static_cast<const Material*>(content)); }};
}

} // namespace Engine
