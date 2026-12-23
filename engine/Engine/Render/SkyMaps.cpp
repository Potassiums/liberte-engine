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

void SkyMaps::Update(nvrhi::ICommandList* commands, const SkyPicture& picture, vec3 color)
{
	if (picture.IsMissing)
		color = vec3(1, 0, 1);
	if (m_IsMade && m_MadeFrom == picture.Picture && (picture.Picture || m_MadeOf == color))
		return;

	Shaders::SkyPush push{};
	const auto run = [&](ComputePass& pass, const nvrhi::BindingSetDesc& resources, uint32_t depth)
	{ pass.Run(commands, pass.Bind(resources), push, GroupsOf8(push.Size), GroupsOf8(push.Size), depth); };
	const auto pushed = nvrhi::BindingSetItem::PushConstants(0, sizeof(push));

	if (!m_IsMade)
	{
		const uint32_t black = 0;
		commands->writeTexture(m_Black, 0, 0, &black, sizeof(black));
		push.Size = s_TableSize;
		run(m_MakeTable,
			nvrhi::BindingSetDesc().addItem(nvrhi::BindingSetItem::Texture_UAV(1, m_Table)).addItem(pushed), 1);
	}

	// A quarter of the picture goes around each side, so this is as sharp as it is.
	const uint32_t size =
		picture.Picture ? std::clamp(std::bit_ceil(picture.Picture->getDesc().width / 4), 64u, 2048u) : 16u;
	const auto mips = static_cast<uint32_t>(std::bit_width(size));
	if (!m_Picture || m_Picture->getDesc().width != size)
		m_Picture = m_Device->createTexture(CubeOf("Sky", size, mips));

	push.Color = color;
	push.HasPicture = picture.Picture ? 1 : 0;
	push.Size = size;
	run(m_MakeCube,
		nvrhi::BindingSetDesc()
			.addItem(nvrhi::BindingSetItem::Texture_SRV(0, picture.Picture ? picture.Picture.Get() : m_Black.Get()))
			.addItem(nvrhi::BindingSetItem::Sampler(0, m_Smooth))
			.addItem(SidesOut(m_Picture, 0))
			.addItem(pushed),
		6);
	for (uint32_t mip = 1; mip < mips; mip++)
	{
		push.Size = size >> mip;
		run(m_Shrink,
			nvrhi::BindingSetDesc()
				.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Picture, nvrhi::Format::UNKNOWN,
					nvrhi::TextureSubresourceSet(mip - 1, 1, 0, 6), nvrhi::TextureDimension::Texture2DArray))
				.addItem(SidesOut(m_Picture, mip))
				.addItem(pushed),
			6);
	}

	push.SourceSize = size;
	const auto blur = [&](nvrhi::ITexture* out, uint32_t mip)
	{
		push.Size = out->getDesc().width >> mip;
		run(m_Blur,
			nvrhi::BindingSetDesc()
				.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_Picture))
				.addItem(nvrhi::BindingSetItem::Sampler(0, m_Smooth))
				.addItem(SidesOut(out, mip))
				.addItem(pushed),
			6);
	};
	for (uint32_t mip = 0; mip < ReflectionMips; mip++)
	{
		push.Roughness = static_cast<float>(mip) / (ReflectionMips - 1);
		blur(m_Reflection, mip);
	}
	push.IsDiffuse = 1;
	blur(m_Diffuse, 0);

	m_IsMade = true;
	m_MadeFrom = picture.Picture;
	m_MadeOf = color;
}

} // namespace Engine
