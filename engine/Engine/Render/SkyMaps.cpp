#include "Engine/Render/SkyMaps.h"

#include <algorithm>
#include <bit>

#include "Shaders/SkyMapsBlurMain.h"
#include "Shaders/SkyMapsCubeMain.h"
#include "Shaders/SkyMapsShrinkMain.h"
#include "Shaders/SkyMapsTableMain.h"

namespace Engine
{

static constexpr uint32_t s_ReflectionSize = 256, s_DiffuseSize = 32, s_TableSize = 128;
static constexpr uint32_t s_AtmosphereSize = 128, s_AtmosphereSamples = 48;

static nvrhi::TextureDesc CubeOf(const char* name, uint32_t size, uint32_t mips)
{
	nvrhi::TextureDesc desc;
	desc.setDebugName(name).setDimension(nvrhi::TextureDimension::TextureCube).setArraySize(6);
	desc.setWidth(size).setHeight(size).setMipLevels(mips).setFormat(nvrhi::Format::RGBA16_FLOAT).setIsUAV(true);
	return desc.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);
}

static nvrhi::BindingSetItem SidesOut(nvrhi::ITexture* cube, uint32_t mip)
{
	return nvrhi::BindingSetItem::Texture_UAV(0, cube, nvrhi::Format::UNKNOWN,
		nvrhi::TextureSubresourceSet(mip, 1, 0, 6), nvrhi::TextureDimension::Texture2DArray);
}

Result<void> SkyMaps::Create(nvrhi::IDevice* device)
{
	m_Device = device;
	for (const Result<void>& created : {m_MakeCube.Create(device, {"CubeMain", s_SkyMapsCubeMain}),
			 m_Shrink.Create(device, {"ShrinkMain", s_SkyMapsShrinkMain}),
			 m_Blur.Create(device, {"BlurMain", s_SkyMapsBlurMain}),
			 m_MakeTable.Create(device, {"TableMain", s_SkyMapsTableMain})})
		if (!created)
			return created;
	m_Smooth = device->createSampler(nvrhi::SamplerDesc()
			.setAddressU(nvrhi::SamplerAddressMode::Repeat)
			.setAddressV(nvrhi::SamplerAddressMode::Clamp));
	m_Black = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("NoSky")
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	m_Reflection = device->createTexture(CubeOf("SkyReflection", s_ReflectionSize, ReflectionMips));
	m_Diffuse = device->createTexture(CubeOf("SkyDiffuse", s_DiffuseSize, 1));
	m_Table = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("ReflectionTable")
			.setWidth(s_TableSize)
			.setHeight(s_TableSize)
			.setFormat(nvrhi::Format::RG16_FLOAT)
			.setIsUAV(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	return {};
}

void SkyMaps::MakeTable(nvrhi::ICommandList* commands)
{
	if (m_HasTable)
		return;
	m_HasTable = true;
	Shaders::SkyPush push{};
	push.Size = s_TableSize;
	m_MakeTable.Run(commands,
		m_MakeTable.Bind(nvrhi::BindingSetDesc()
				.addItem(nvrhi::BindingSetItem::Texture_UAV(1, m_Table))
				.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(push)))),
		push, GroupsOf8(s_TableSize), GroupsOf8(s_TableSize));
	const uint32_t black = 0;
	commands->writeTexture(m_Black, 0, 0, &black, sizeof(black));
}

void SkyMaps::SetSize(uint32_t size)
{
	if (!m_Picture || m_Picture->getDesc().width != size)
		m_Picture = m_Device->createTexture(CubeOf("Sky", size, static_cast<uint32_t>(std::bit_width(size))));
}

void SkyMaps::Update(nvrhi::ICommandList* commands, const SkyPicture& picture, vec3 color)
{
	if (picture.IsMissing)
		color = vec3(1, 0, 1);
	const SourceKind source = picture.Picture ? SourceKind::Picture : SourceKind::Color;
	if (m_Source == source && (picture.Picture ? m_MadeFrom == picture.Picture : m_MadeOf == color))
		return;
	m_Source = source;
	m_MadeFrom = picture.Picture;
	m_MadeOf = color;

	MakeTable(commands);
	// A quarter of the picture goes around each side, so this is as sharp as it is.
	SetSize(picture.Picture ? std::clamp(std::bit_ceil(picture.Picture->getDesc().width / 4), 64u, 2048u) : 16u);
	Shaders::SkyPush push{};
	push.Color = color;
	push.HasPicture = picture.Picture ? 1 : 0;
	push.Size = m_Picture->getDesc().width;
	m_MakeCube.Run(commands,
		m_MakeCube.Bind(nvrhi::BindingSetDesc()
				.addItem(nvrhi::BindingSetItem::Texture_SRV(0, picture.Picture ? picture.Picture.Get() : m_Black.Get()))
				.addItem(nvrhi::BindingSetItem::Sampler(0, m_Smooth))
				.addItem(SidesOut(m_Picture, 0))
				.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(push)))),
		push, GroupsOf8(push.Size), GroupsOf8(push.Size), 6);
	Finish(commands, 256);
}

void SkyMaps::Update(nvrhi::ICommandList* commands, AtmosphereMaps& atmosphere)
{
	if (m_Source == SourceKind::Atmosphere && m_MadeAt == atmosphere.Version())
		return;
	m_Source = SourceKind::Atmosphere;
	m_MadeFrom = nullptr;
	m_MadeAt = atmosphere.Version();

	MakeTable(commands);
	SetSize(s_AtmosphereSize);
	atmosphere.FillCube(commands, m_Picture);
	Finish(commands, s_AtmosphereSamples);
}

void SkyMaps::Finish(nvrhi::ICommandList* commands, uint32_t samples)
{
	Shaders::SkyPush push{};
	const auto run = [&](ComputePass& pass, const nvrhi::BindingSetDesc& resources)
	{ pass.Run(commands, pass.Bind(resources), push, GroupsOf8(push.Size), GroupsOf8(push.Size), 6); };
	const auto pushed = nvrhi::BindingSetItem::PushConstants(0, sizeof(push));
	const uint32_t size = m_Picture->getDesc().width, mips = m_Picture->getDesc().mipLevels;
	for (uint32_t mip = 1; mip < mips; mip++)
	{
		push.Size = size >> mip;
		run(m_Shrink, nvrhi::BindingSetDesc()
						  .addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Picture, nvrhi::Format::UNKNOWN,
							  nvrhi::TextureSubresourceSet(mip - 1, 1, 0, 6), nvrhi::TextureDimension::Texture2DArray))
						  .addItem(SidesOut(m_Picture, mip))
						  .addItem(pushed));
	}

	push.SourceSize = size;
	push.Samples = samples;
	const auto blur = [&](nvrhi::ITexture* out, uint32_t mip)
	{
		push.Size = out->getDesc().width >> mip;
		run(m_Blur, nvrhi::BindingSetDesc()
						.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_Picture))
						.addItem(nvrhi::BindingSetItem::Sampler(0, m_Smooth))
						.addItem(SidesOut(out, mip))
						.addItem(pushed));
	};
	for (uint32_t mip = 0; mip < ReflectionMips; mip++)
	{
		push.Roughness = static_cast<float>(mip) / (ReflectionMips - 1);
		blur(m_Reflection, mip);
	}
	push.IsDiffuse = 1;
	push.Samples = samples * 2;
	blur(m_Diffuse, 0);
}

} // namespace Engine
