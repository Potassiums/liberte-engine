#pragma once
// The sky of an atmosphere on the graphics card: tables of its air, made anew when that changes, and of the sky all
// round, made anew when sun or moon have moved. And the haze between a camera and what it sees, for each picture.
#include "Engine/Render/Passes.h"
#include "Engine/Render/Shaders/SharedTypes.hlsli"

namespace Engine
{

// The haze in front of one camera.
struct AirVolume
{
	nvrhi::TextureHandle Light; // That it adds, by the distance.
	nvrhi::TextureHandle Left;  // How much comes through it.
	CachedBindings Bindings;
};

class AtmosphereMaps
{
public:
	Result<void> Create(nvrhi::IDevice* device);
	void Update(nvrhi::ICommandList* commands, const Shaders::SkyMoment& moment);
	// `frame`: a buffer with Shaders::FrameConstants.
	void FillVolume(nvrhi::ICommandList* commands, nvrhi::IBuffer* frame, AirVolume& volume);
	// The sky as light, into the first mip of a cube.
	void FillCube(nvrhi::ICommandList* commands, nvrhi::ITexture* cube);

	uint64_t Version() const { return m_Version; }          // Another number whenever the sky is another one.
	const AirVolume& NoHaze(nvrhi::ICommandList* commands); // To bind where there is no atmosphere.

	// For drawing the sky: Shaders/AtmosphereSky.hlsl.
	nvrhi::IBindingLayout* SkyLayout() const { return m_SkyLayout; }
	nvrhi::BindingSetDesc SkyResources(nvrhi::IBuffer* exposure) const;

private:
	nvrhi::IDevice* m_Device = nullptr;
	ComputePass m_MakeThrough, m_MakeScattered, m_MakeAround, m_MakeCube, m_MakeVolume, m_MakeNoise;
	nvrhi::BindingLayoutHandle m_SkyLayout;
	nvrhi::SamplerHandle m_Clamp, m_Turning, m_Wrap;
	nvrhi::BufferHandle m_MomentBuffer;
	nvrhi::TextureHandle m_Through, m_Scattered, m_Around, m_Noise;
	CachedBindings m_ThroughSet, m_ScatteredSet, m_AroundSet, m_CubeSet;
	Shaders::SkyMoment m_Moment{};
	uint64_t m_Version = 0;
	AirVolume m_NoHaze;
};

} // namespace Engine
