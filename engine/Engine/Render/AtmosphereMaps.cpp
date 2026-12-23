#include "Engine/Render/AtmosphereMaps.h"

#include <cstring>

#include "Shaders/AtmosphereAroundMain.h"
#include "Shaders/AtmosphereCubeMain.h"
#include "Shaders/AtmosphereNoiseMain.h"
#include "Shaders/AtmosphereScatteredMain.h"
#include "Shaders/AtmosphereThroughMain.h"
#include "Shaders/AtmosphereVolumeMain.h"

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::Format;
using nvrhi::ResourceStates;

// The first two as in AirTables.hlsli.
static constexpr uvec2 s_ThroughSize{256, 64}, s_ScatteredSize{32, 32}, s_AroundSize{256, 128};
static constexpr uint32_t s_NoiseSize = 256, s_NoiseMips = 6;

static nvrhi::TextureDesc Table(const char* name, uvec2 size, Format format = Format::RGBA16_FLOAT)
{
	nvrhi::TextureDesc desc;
	desc.setDebugName(name).setWidth(size.x).setHeight(size.y).setFormat(format).setIsUAV(true);
	return desc.enableAutomaticStateTracking(ResourceStates::ShaderResource);
}

static AirVolume MakeVolume(nvrhi::IDevice* device, uint32_t size)
{
	const auto make = [&](const char* name)
	{
		return device->createTexture(
			Table(name, uvec2(size)).setDepth(size).setDimension(nvrhi::TextureDimension::Texture3D));
	};
	AirVolume volume;
	volume.Light = make("AirLight");
	volume.Left = make("AirLeft");
	return volume;
}

Result<void> AtmosphereMaps::Create(nvrhi::IDevice* device)
{
	m_Device = device;
	for (const Result<void>& created : {
			 m_MakeThrough.Create(device, {"ThroughMain", s_AtmosphereThroughMain}),
			 m_MakeScattered.Create(device, {"ScatteredMain", s_AtmosphereScatteredMain}),
			 m_MakeAround.Create(device, {"AroundMain", s_AtmosphereAroundMain}),
			 m_MakeCube.Create(device, {"CubeMain", s_AtmosphereCubeMain}),
			 m_MakeVolume.Create(device, {"VolumeMain", s_AtmosphereVolumeMain}),
			 m_MakeNoise.Create(device, {"NoiseMain", s_AtmosphereNoiseMain}),
		 })
		if (!created)
			return created;

	const auto sampler = [&](nvrhi::SamplerAddressMode across, nvrhi::SamplerAddressMode up)
	{ return device->createSampler(nvrhi::SamplerDesc().setAllAddressModes(up).setAddressU(across)); };
	m_Clamp = sampler(nvrhi::SamplerAddressMode::Clamp, nvrhi::SamplerAddressMode::Clamp);
	m_Turning = sampler(nvrhi::SamplerAddressMode::Repeat, nvrhi::SamplerAddressMode::Clamp);
	m_Wrap = sampler(nvrhi::SamplerAddressMode::Repeat, nvrhi::SamplerAddressMode::Repeat);
	m_MomentBuffer = device->createBuffer(nvrhi::BufferDesc()
			.setDebugName("SkyMoment")
			.setByteSize(sizeof(Shaders::SkyMoment))
			.setIsConstantBuffer(true)
			.enableAutomaticStateTracking(ResourceStates::ConstantBuffer));

	using Item = nvrhi::BindingLayoutItem;
	nvrhi::BindingLayoutDesc layout;
	layout.setVisibility(nvrhi::ShaderType::AllGraphics);
	for (const Item& item : {Item::ConstantBuffer(1), Item::Texture_SRV(3), Item::Texture_SRV(4), Item::Texture_SRV(5),
			 Item::StructuredBuffer_SRV(6), Item::Sampler(18), Item::Sampler(19), Item::Sampler(20)})
		layout.addItem(item);
	m_SkyLayout = device->createBindingLayout(layout);
	if (!m_SkyLayout)
		return Error{"the resources of the sky could not be laid out"};
	return {};
}

void AtmosphereMaps::Update(nvrhi::ICommandList* commands, const Shaders::SkyMoment& moment)
{
	const bool isNew = !m_Through;
	if (!isNew && std::memcmp(&moment, &m_Moment, sizeof(moment)) == 0)
		return;
	const bool isOtherAir = isNew || std::memcmp(&moment.Air, &m_Moment.Air, sizeof(moment.Air)) != 0;
	m_Moment = moment;
	m_Version++;
	commands->writeBuffer(m_MomentBuffer, &moment, sizeof(moment));
	if (isNew)
	{
		m_Through = m_Device->createTexture(Table("AirThrough", s_ThroughSize));
		m_Scattered = m_Device->createTexture(Table("AirScattered", s_ScatteredSize));
		m_Around = m_Device->createTexture(Table("SkyAround", s_AroundSize));
		m_Noise = m_Device->createTexture(
			Table("CloudNoise", uvec2(s_NoiseSize), Format::RGBA8_UNORM).setMipLevels(s_NoiseMips));
		for (uint32_t mip = 0; mip < s_NoiseMips; mip++)
			m_MakeNoise.Run(commands,
				m_MakeNoise.Bind(nvrhi::BindingSetDesc().addItem(BindingSetItem::Texture_UAV(
					2, m_Noise, Format::UNKNOWN, nvrhi::TextureSubresourceSet(mip, 1, 0, 1)))),
				GroupsOf8(s_NoiseSize >> mip), GroupsOf8(s_NoiseSize >> mip));
	}

	const auto constants = BindingSetItem::ConstantBuffer(0, m_MomentBuffer);
	const auto clamp = BindingSetItem::Sampler(0, m_Clamp);
	const auto through = BindingSetItem::Texture_SRV(0, m_Through);
	if (isOtherAir)
	{
		m_MakeThrough.Run(commands,
			m_ThroughSet.Get(m_MakeThrough,
				nvrhi::BindingSetDesc().addItem(constants).addItem(BindingSetItem::Texture_UAV(0, m_Through))),
			GroupsOf8(s_ThroughSize.x), GroupsOf8(s_ThroughSize.y));
		m_MakeScattered.Run(commands,
			m_ScatteredSet.Get(
				m_MakeScattered, nvrhi::BindingSetDesc().addItem(constants).addItem(through).addItem(clamp).addItem(
									 BindingSetItem::Texture_UAV(0, m_Scattered))),
			GroupsOf8(s_ScatteredSize.x), GroupsOf8(s_ScatteredSize.y));
	}
	m_MakeAround.Run(commands,
		m_AroundSet.Get(m_MakeAround, nvrhi::BindingSetDesc()
										  .addItem(constants)
										  .addItem(through)
										  .addItem(BindingSetItem::Texture_SRV(1, m_Scattered))
										  .addItem(clamp)
										  .addItem(BindingSetItem::Texture_UAV(0, m_Around))),
		GroupsOf8(s_AroundSize.x), GroupsOf8(s_AroundSize.y));
}

void AtmosphereMaps::FillCube(nvrhi::ICommandList* commands, nvrhi::ITexture* cube)
{
	const uint32_t size = cube->getDesc().width;
	m_MakeCube.Run(commands,
		m_CubeSet.Get(
			m_MakeCube, nvrhi::BindingSetDesc()
							.addItem(BindingSetItem::ConstantBuffer(0, m_MomentBuffer))
							.addItem(BindingSetItem::Texture_SRV(0, m_Through))
							.addItem(BindingSetItem::Texture_SRV(2, m_Around))
							.addItem(BindingSetItem::Texture_SRV(3, m_Noise))
							.addItem(BindingSetItem::Sampler(0, m_Clamp))
							.addItem(BindingSetItem::Sampler(1, m_Turning))
							.addItem(BindingSetItem::Sampler(2, m_Wrap))
							.addItem(BindingSetItem::Texture_UAV(1, cube, Format::UNKNOWN,
								nvrhi::TextureSubresourceSet(0, 1, 0, 6), nvrhi::TextureDimension::Texture2DArray))),
		GroupsOf8(size), GroupsOf8(size));
}

void AtmosphereMaps::FillVolume(nvrhi::ICommandList* commands, nvrhi::IBuffer* frame, AirVolume& volume)
{
	if (!volume.Light)
		volume = MakeVolume(m_Device, Shaders::AirVolumeSize);
	if (!volume.Light || !volume.Left)
		return;
	m_MakeVolume.Run(commands,
		volume.Bindings.Get(m_MakeVolume, nvrhi::BindingSetDesc()
											  .addItem(BindingSetItem::ConstantBuffer(0, m_MomentBuffer))
											  .addItem(BindingSetItem::ConstantBuffer(1, frame))
											  .addItem(BindingSetItem::Texture_SRV(0, m_Through))
											  .addItem(BindingSetItem::Texture_SRV(1, m_Scattered))
											  .addItem(BindingSetItem::Sampler(0, m_Clamp))
											  .addItem(BindingSetItem::Texture_UAV(3, volume.Light))
											  .addItem(BindingSetItem::Texture_UAV(4, volume.Left))),
		GroupsOf8(Shaders::AirVolumeSize), GroupsOf8(Shaders::AirVolumeSize));
}

const AirVolume& AtmosphereMaps::NoHaze(nvrhi::ICommandList* commands)
{
	if (!m_NoHaze.Light)
	{
		m_NoHaze = MakeVolume(m_Device, 1);
		commands->clearTextureFloat(m_NoHaze.Light, nvrhi::AllSubresources, nvrhi::Color(0));
		commands->clearTextureFloat(m_NoHaze.Left, nvrhi::AllSubresources, nvrhi::Color(1));
	}
	return m_NoHaze;
}

nvrhi::BindingSetDesc AtmosphereMaps::SkyResources(nvrhi::IBuffer* exposure) const
{
	return nvrhi::BindingSetDesc()
		.addItem(BindingSetItem::ConstantBuffer(1, m_MomentBuffer))
		.addItem(BindingSetItem::Texture_SRV(3, m_Through))
		.addItem(BindingSetItem::Texture_SRV(4, m_Around))
		.addItem(BindingSetItem::Texture_SRV(5, m_Noise))
		.addItem(BindingSetItem::StructuredBuffer_SRV(6, exposure))
		.addItem(BindingSetItem::Sampler(18, m_Clamp))
		.addItem(BindingSetItem::Sampler(19, m_Turning))
		.addItem(BindingSetItem::Sampler(20, m_Wrap));
}

} // namespace Engine
