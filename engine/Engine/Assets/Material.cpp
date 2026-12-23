#include "Engine/Assets/Material.h"

#include "Engine/Core/File.h"
#include "Engine/Reflect/Value.h"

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

static Result<Material> ReadMaterial(const Json& json)
{
	const auto member = [&](const char* name) { return json.Find(name) ? *json.Find(name) : Json(); };
	if (!json.IsObject() || member("kind") != Json("Material"))
		return json.ErrorHere("this is no material file: \"kind\" has to be \"Material\"");
	const Json format = member("format"), version = member("version");
	if (!format.IsInteger() || format.AsInteger() < 1 || format.AsInteger() > s_MaterialFormat)
		return json.ErrorHere("\"format\" has to be 1: this program reads no other");
	if (!version.IsInteger() || version.AsInteger() < 1 || version.AsInteger() > 1'000'000)
		return json.ErrorHere("\"version\" has to be a whole number of at least 1");
	Material material;
	const Result<void> good = FromVersionedJson(
		TypeOf<Material>(), &material, static_cast<int>(version.AsInteger()), member("material"), "material");
	if (!good)
		return good.GetError();
	return material;
}

Result<Material> LoadMaterialFile(const std::filesystem::path& path)
{
	const Result<Json> json = ReadJsonFile(path);
	if (!json)
		return json.GetError();
	Result<Material> material = ReadMaterial(*json);
	if (material)
		return material;
	Error error = material.GetError();
	error.File = PathToUtf8(path);
	return error;
}

Result<void> SaveMaterialFile(const std::filesystem::path& path, const Material& material)
{
	return WriteJsonFile(path, Json::MakeObject({{"format", s_MaterialFormat}, {"kind", "Material"},
								   {"version", TypeOf<Material>().Version}, {"material", ToJson(material)}}));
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
