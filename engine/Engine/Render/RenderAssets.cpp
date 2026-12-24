#include "Engine/Render/RenderAssets.h"

#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Log.h"

#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <iterator>

namespace Engine
{
namespace
{

// All of a vertex but its position, which stands by itself: shadows need no more than that.
struct VertexAttributes
{
	int16_t Normal[4];
	int16_t Tangent[4];
	vec2 Uv;
	vec2 SecondUv;
	uint32_t Color;
};
static_assert(sizeof(VertexAttributes) == s_VertexAttributesSize);

// Of the frames; Sprite.hlsl knows it too. The first one is plain.
constexpr uint32_t s_MissingFrame = 1;

uint32_t PackPixels(vec2 pixels)
{
	return static_cast<uint32_t>(pixels.x) | static_cast<uint32_t>(pixels.y) << 16;
}

int16_t PackUnit(float value)
{
	return static_cast<int16_t>(std::lround(std::clamp(value, -1.0f, 1.0f) * 32767));
}

} // namespace

RenderAssets::RenderAssets(nvrhi::IDevice* device, AssetDatabase& assets)
	: m_Device(device),
	  m_Assets(assets),
	  m_Shaders(device, assets)
{
	m_TextureLayout = device->createBindlessLayout(nvrhi::BindlessLayoutDesc()
			.setVisibility(nvrhi::ShaderType::AllGraphics)
			.setMaxCapacity(Shaders::MostTextures)
			.addRegisterSpace(nvrhi::BindingLayoutItem::Texture_SRV(1)));
	m_Table = device->createDescriptorTable(m_TextureLayout);
	for (uint32_t i = 0; i < Shaders::SamplerCount; i++)
	{
		const auto way = [](uint32_t wrap)
		{
			return wrap == 0   ? nvrhi::SamplerAddressMode::Repeat
				   : wrap == 1 ? nvrhi::SamplerAddressMode::MirroredRepeat
							   : nvrhi::SamplerAddressMode::ClampToEdge;
		};
		nvrhi::SamplerDesc desc;
		desc.setAddressU(way(i / 3 % 3)).setAddressV(way(i % 3)).setAddressW(nvrhi::SamplerAddressMode::Repeat);
		const bool isPixelated = i / 9 == 1;
		desc.setAllFilters(true).setMagFilter(!isPixelated).setMaxAnisotropy(isPixelated ? 1.0f : 8.0f);
		m_Samplers.push_back(device->createSampler(desc));
	}
}

void RenderAssets::Complain(AssetId id, const Error& error)
{
	if (!IsQuiet && m_Complained.insert(id).second)
		Log::Error("Render", "{}", error.Describe());
}

bool RenderAssets::Begin(nvrhi::ICommandList* commands)
{
	m_Commands = commands;
	std::erase_if(m_EditedMeshes, [](const auto& mesh) { return mesh.second.Source.expired(); });
	if (m_Revision == m_Assets.Revision() && !m_Shaders.HasNews())
		return false;
	DropWhatChanged();
	m_Revision = m_Assets.Revision();
	return true;
}

void RenderAssets::DropWhatChanged()
{
	const auto isStale = [&](AssetId id, uint32_t version)
	{
		const AssetEntry* entry = m_Assets.Find(id);
		return !entry || entry->Version != version;
	};
	m_Complained.clear();
	std::erase_if(m_Meshes, [&](const auto& mesh) { return isStale(mesh.first, mesh.second.Version); });
	std::erase_if(m_SkyPictures, [&](const auto& sky) { return isStale(sky.first, sky.second.second); });
	std::vector<uint32_t> places;
	std::erase_if(m_TexturesOnCard,
		[&](const auto& texture)
		{
			if (!isStale(texture.first.Id, texture.second.Version))
				return false;
			if (texture.second.Texture)
				places.push_back(texture.second.Place);
			return true;
		});
	// A place in the table may only be given to another texture when no picture that is still being drawn uses it.
	if (!places.empty())
		m_Device->waitForIdle();
	m_FreePlaces.insert(m_FreePlaces.end(), places.begin(), places.end());
	// Materials are small: they are all made anew, with the places their textures have now.
	m_MaterialsOnCard.clear();
	m_MaterialData.clear();
	m_Shaders.Begin();
	m_MaterialsChanged = true;
	m_Sheets.clear();
	m_FrameData.clear();
	m_FrameData.push_back({0, 1 | 1 << 16, uvec2(0), 0, 1 | 1 << 16, Shaders::FrameIsPlain, 0});
	m_FrameData.push_back(m_FrameData[0]);
	m_FrameData[s_MissingFrame].Flags |= Shaders::FrameIsMissing;
	m_FramesChanged = true;
}

void RenderAssets::End()
{
	if (m_FramesChanged)
		m_Frames.Write(m_Device, m_Commands, m_FrameData.data(), m_FrameData.size());
	m_FramesChanged = false;
	if (m_MaterialsChanged)
		m_Materials.Write(m_Device, m_Commands, m_MaterialData.data(), m_MaterialData.size());
	m_MaterialsChanged = false;
	m_Shaders.Write(m_Commands);
	m_Assets.CloseFiles();
	m_Commands = nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------

MeshOnCard RenderAssets::Upload(const Mesh& mesh)
{
	MeshOnCard out;
	out.Number = m_MeshCount++;
	out.Parts = mesh.Parts;
	out.Box = mesh.Box;
	if (mesh.Indices.empty())
	{
		out.Parts.clear();
		return out;
	}
	std::vector<VertexAttributes> attributes(mesh.Positions.size());
	for (size_t i = 0; i < attributes.size(); i++)
	{
		const vec3 normal = mesh.Normals[i];
		const vec4 tangent = mesh.Tangents[i];
		attributes[i] = {{PackUnit(normal.x), PackUnit(normal.y), PackUnit(normal.z), 0},
			{PackUnit(tangent.x), PackUnit(tangent.y), PackUnit(tangent.z), PackUnit(tangent.w)}, mesh.Uvs[i],
			mesh.SecondUvs[i], mesh.Colors[i]};
	}
	const auto fill =
		[&](nvrhi::BufferHandle& buffer, const auto& data, nvrhi::BufferDesc desc, nvrhi::ResourceStates state)
	{
		const size_t bytes = data.size() * sizeof(data[0]);
		buffer = m_Device->createBuffer(desc.setByteSize(bytes).enableAutomaticStateTracking(state));
		m_Commands->writeBuffer(buffer, data.data(), bytes);
	};
	nvrhi::BufferDesc vertices = nvrhi::BufferDesc().setIsVertexBuffer(true).setDebugName("Vertices");
	out.VertexCount = static_cast<uint32_t>(mesh.Positions.size());
	if (!mesh.Skin.empty())
	{
		static_assert(sizeof(VertexSkin) == 16); // Skin.hlsl reads them.
		vertices.setCanHaveRawViews(true);
		out.SkinJoints = mesh.SkinJoints;
		fill(out.Weights, mesh.Skin, nvrhi::BufferDesc().setCanHaveRawViews(true).setDebugName("Weights"),
			nvrhi::ResourceStates::ShaderResource);
	}
	fill(out.Positions, mesh.Positions, vertices, nvrhi::ResourceStates::VertexBuffer);
	fill(out.Attributes, attributes, vertices, nvrhi::ResourceStates::VertexBuffer);
	fill(out.Indices, mesh.Indices, nvrhi::BufferDesc().setIsIndexBuffer(true).setDebugName("Indices"),
		nvrhi::ResourceStates::IndexBuffer);
	return out;
}

const MeshOnCard& RenderAssets::GetMesh(AssetId id)
{
	if (const auto found = m_Meshes.find(id); found != m_Meshes.end())
		return found->second;
	Result<std::shared_ptr<const Mesh>> mesh = m_Assets.Load<Mesh>(id);
	MeshOnCard out;
	if (mesh)
		out = Upload(**mesh);
	else
	{
		Complain(id, mesh.GetError());
		out = Upload(**m_Assets.Load<Mesh>(BuiltInMesh("Cube")));
		out.Parts[0].Material = id; // Which is no material: so it gets the one that nobody overlooks.
	}
	const AssetEntry* entry = m_Assets.Find(id);
	out.Version = entry ? entry->Version : 0;
	return m_Meshes[id] = std::move(out);
}

const MeshOnCard& RenderAssets::GetMesh(const Shared<EditMesh>& mesh)
{
	EditedOnCard& found = m_EditedMeshes[mesh.Pointer().get()];
	if (found.Source.lock() != mesh.Pointer()) // Another one may have come to lie where an old one was.
		found = {mesh.Pointer(), Upload(ToMesh(*mesh))};
	return found.Mesh;
}

// ---------------------------------------------------------------------------------------------------------------------

nvrhi::TextureHandle RenderAssets::Upload(const Texture& texture, TextureUse use, const std::string& name)
{
	nvrhi::TextureDesc desc;
	desc.setDebugName(name).enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);
	if (texture.IsHdr())
	{
		const HdrImage& light = texture.Light;
		std::vector<uint64_t> pixels(size_t(light.Width) * light.Height);
		for (size_t i = 0; i < pixels.size(); i++)
			pixels[i] = glm::packHalf4x16(vec4(
				glm::min(vec3(light.Pixels[i * 3], light.Pixels[i * 3 + 1], light.Pixels[i * 3 + 2]), vec3(65000)), 1));
		desc.setWidth(light.Width).setHeight(light.Height).setFormat(nvrhi::Format::RGBA16_FLOAT);
		const nvrhi::TextureHandle out = m_Device->createTexture(desc);
		m_Commands->writeTexture(out, 0, 0, pixels.data(), size_t(light.Width) * sizeof(uint64_t));
		return out;
	}
	Image multiplied;
	if (use == TextureUse::Sprite)
		MultiplyOpacity(multiplied = texture.Picture);
	const Image& picture = use == TextureUse::Sprite ? multiplied : texture.Picture;
	const std::vector<Image> mips = MakeMips(picture, use);
	desc.setWidth(texture.Picture.Width).setHeight(texture.Picture.Height);
	desc.setMipLevels(static_cast<uint32_t>(mips.size()) + 1);
	const bool isColor = use == TextureUse::Color || use == TextureUse::Sprite;
	desc.setFormat(isColor ? nvrhi::Format::SRGBA8_UNORM : nvrhi::Format::RGBA8_UNORM);
	const nvrhi::TextureHandle out = m_Device->createTexture(desc);
	for (uint32_t mip = 0; mip <= mips.size(); mip++)
	{
		const Image& image = mip == 0 ? picture : mips[mip - 1];
		m_Commands->writeTexture(out, 0, mip, image.Pixels.data(), size_t(image.Width) * 4);
	}
	return out;
}

uint32_t RenderAssets::GetTexture(AssetId id, TextureUse use, bool& hasFailed)
{
	if (!id)
		return Shaders::NoTexture;
	const TextureKey key{id, use};
	auto found = m_TexturesOnCard.find(key);
	if (found == m_TexturesOnCard.end())
	{
		TextureOnCard out;
		const Result<std::shared_ptr<const Texture>> texture = m_Assets.Load<Texture>(id);
		const AssetEntry* entry = m_Assets.Find(id);
		out.Version = entry ? entry->Version : 0;
		if (!texture)
			Complain(id, texture.GetError());
		else if (m_FreePlaces.empty() && m_NextPlace >= Shaders::MostTextures)
			Complain(id, {std::format("there are more than {} textures at once", Shaders::MostTextures)});
		else
		{
			const TextureSettings& settings = (*texture)->Settings;
			out.Texture = Upload(**texture, use, entry->Name);
			out.Sampler = static_cast<uint32_t>(settings.Filter) * 9 + static_cast<uint32_t>(settings.WrapU) * 3 +
						  static_cast<uint32_t>(settings.WrapV);
			if (m_FreePlaces.empty())
				out.Place = m_NextPlace++;
			else
			{
				out.Place = m_FreePlaces.back();
				m_FreePlaces.pop_back();
			}
			m_Device->writeDescriptorTable(m_Table, nvrhi::BindingSetItem::Texture_SRV(out.Place, out.Texture));
		}
		found = m_TexturesOnCard.emplace(key, std::move(out)).first;
	}
	if (!found->second.Texture)
	{
		hasFailed = true;
		return Shaders::NoTexture;
	}
	return found->second.Place | found->second.Sampler << 24;
}

uint32_t RenderAssets::AddMaterial(const Material& material)
{
	Shaders::MaterialData data{};
	data.Color = material.Color;
	data.Emission = material.Emission * material.EmissionStrength;
	data.CutoutLevel = material.CutoutLevel;
	data.Metalness = material.Metalness;
	data.Roughness = material.Roughness;
	data.NormalStrength = material.NormalStrength;
	data.OcclusionStrength = material.OcclusionStrength;
	const float turn = glm::radians(material.Turn);
	data.UvTurn = vec4(std::cos(turn) * material.Tiling.x, std::sin(turn) * material.Tiling.y,
		-std::sin(turn) * material.Tiling.x, std::cos(turn) * material.Tiling.y);
	data.UvOffset = material.Offset;
	bool hasFailed = false;
	data.ColorTexture = GetTexture(material.ColorTexture, TextureUse::Color, hasFailed);
	data.MetalRoughTexture = GetTexture(material.MetalRoughTexture, TextureUse::Data, hasFailed);
	data.NormalTexture = GetTexture(material.NormalTexture, TextureUse::Normal, hasFailed);
	data.OcclusionTexture = GetTexture(material.OcclusionTexture, TextureUse::Data, hasFailed);
	data.EmissionTexture = GetTexture(material.EmissionTexture, TextureUse::Color, hasFailed);
	data.Flags = (material.Mode == MaterialMode::Cutout ? Shaders::MaterialIsCutout : 0u) |
				 (material.Mode == MaterialMode::Transparent ? Shaders::MaterialIsTransparent : 0u) |
				 (material.IsUnlit ? Shaders::MaterialIsUnlit : 0u) |
				 (material.OcclusionOnSecondUv ? Shaders::MaterialUsesSecondUv : 0u) |
				 (hasFailed ? Shaders::MaterialIsMissing : 0u);
	m_MaterialData.push_back(data);
	m_MaterialsChanged = true;
	return static_cast<uint32_t>(m_MaterialData.size()) - 1;
}

MaterialOnCard RenderAssets::AddWithShader(const Material& material)
{
	const GraphShaders::Answer shader = m_Shaders.Get(material.Shader,
		[this](AssetId image, TextureUse use, bool& hasFailed) { return GetTexture(image, use, hasFailed); });
	Material used = material;
	if (shader.Shader) // What it says in place of these would load them for nothing.
		used.ColorTexture = used.MetalRoughTexture = used.NormalTexture = used.OcclusionTexture = used.EmissionTexture =
			AssetId();
	const MaterialOnCard out{AddMaterial(used), material.Mode, material.IsTwoSided, shader.Shader};
	if (!shader.Problem.empty())
		Complain(material.Shader, {shader.Problem});
	if (!shader.Problem.empty() || shader.HasFailedImage)
		m_MaterialData.back().Flags |= Shaders::MaterialIsMissing;
	return out;
}

MaterialOnCard RenderAssets::GetMaterial(AssetId id)
{
	static const AssetId defaultId = PartId(s_BuiltInFile, Material::s_AssetKind, "Default");
	if (!id)
		id = defaultId;
	if (const auto found = m_MaterialsOnCard.find(id); found != m_MaterialsOnCard.end())
		return found->second;
	const AssetEntry* entry = m_Assets.Find(id);
	if (entry && entry->Kind == ShaderGraph::s_AssetKind)
	{
		Material plain;
		plain.Shader = id;
		return m_MaterialsOnCard[id] = AddWithShader(plain);
	}
	const Result<std::shared_ptr<const Material>> material = m_Assets.Load<Material>(id);
	MaterialOnCard out;
	if (material && (*material)->Shader)
		out = AddWithShader(**material);
	else if (material)
		out = {AddMaterial(**material), (*material)->Mode, (*material)->IsTwoSided};
	else
	{
		Complain(id, material.GetError());
		out.Index = AddMaterial(Material());
		m_MaterialData.back().Flags = Shaders::MaterialIsMissing;
	}
	m_MaterialsOnCard[id] = out;
	return out;
}

const SheetOnCard& RenderAssets::GetSheet(AssetId id)
{
	if (const auto found = m_Sheets.find(id); found != m_Sheets.end())
		return found->second;
	SheetOnCard& out = m_Sheets[id];
	// Held on to while GetTexture asks for it as well, so that the file is read only once.
	const Result<std::shared_ptr<const Texture>> loaded = id ? m_Assets.Load<Texture>(id) : Error{};
	bool hasFailed = false;
	const uint32_t place = GetTexture(id, TextureUse::Sprite, hasFailed);
	if (!id || hasFailed || !loaded)
	{
		out.IsPlain = true;
		out.FirstFrame = id ? s_MissingFrame : 0;
		out.Frames.emplace_back();
		return out;
	}
	const Texture& texture = **loaded;
	const SpriteSheet& sheet = texture.Settings.Sheet;
	const uvec2 size = texture.Size();
	out.FirstFrame = static_cast<uint32_t>(m_FrameData.size());
	out.Frames = ShapesOf(texture);
	out.PixelsPerMetre = sheet.PixelsPerMetre;
	std::ranges::copy_if(sheet.Clips, std::back_inserter(out.MovingTiles), &SpriteClip::MovesTiles);
	const uint32_t flags =
		(texture.IsHdr() ? 0u : static_cast<uint32_t>(std::bit_width(std::max(size.x, size.y))) - 1) |
		(texture.Settings.Filter == TextureFilter::Pixelated ? Shaders::FrameIsPixelated : 0u);
	for (size_t i = 0; i < out.Frames.size(); i++)
	{
		const std::optional<SpriteFrame> frame = sheet.FrameAt(static_cast<int>(i), size);
		if (!frame)
		{
			m_FrameData.push_back(m_FrameData[s_MissingFrame]);
			continue;
		}
		m_FrameData.push_back({PackPixels(frame->At), PackPixels(frame->Size),
			uvec2(
				PackPixels(vec2(frame->Border.x, frame->Border.y)), PackPixels(vec2(frame->Border.z, frame->Border.w))),
			place & 0xffffff, PackPixels(vec2(size)), flags, 0});
	}
	m_FramesChanged = true;
	return out;
}

RenderAssets::FrameOnCard RenderAssets::GetFrame(AssetId id, const SheetOnCard& sheet, int number)
{
	if (sheet.IsPlain)
		return {sheet.FirstFrame, sheet.Frames[0]};
	const Result<void> good = CheckFrame(sheet.Frames, number, m_Assets.Find(id)->Name);
	if (!good)
		Complain(id, good.GetError());
	return {good ? sheet.FirstFrame + static_cast<uint32_t>(number) : s_MissingFrame, ShownShape(sheet.Frames, number)};
}

SkyPicture RenderAssets::GetSkyPicture(AssetId id)
{
	if (!id)
		return {};
	if (const auto found = m_SkyPictures.find(id); found != m_SkyPictures.end())
		return found->second.first;
	SkyPicture out;
	const Result<std::shared_ptr<const Texture>> texture = m_Assets.Load<Texture>(id);
	const AssetEntry* entry = m_Assets.Find(id);
	if (texture)
		out.Picture = Upload(**texture, TextureUse::Color, entry->Name);
	else
	{
		Complain(id, texture.GetError());
		out.IsMissing = true;
	}
	m_SkyPictures[id] = {out, entry ? entry->Version : 0};
	return out;
}

SkyPicture RenderAssets::GetSkyPicture(const std::shared_ptr<const Texture>& own)
{
	if (m_OwnSky.first != own)
		m_OwnSky = {own, {Upload(*own, TextureUse::Color, "Surroundings"), false}};
	return m_OwnSky.second;
}

} // namespace Engine
