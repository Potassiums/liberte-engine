#pragma once
// The light that comes from the sky, prepared for surfaces of every roughness. Made on the card in a few milliseconds,
// and only when the sky is another one.
#include "Engine/Math/Math.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/RenderAssets.h"

namespace Engine
{

class SkyMaps
{
public:
	Result<void> Create(nvrhi::IDevice* device);
	void Update(
		nvrhi::ICommandList* commands, const SkyPicture& picture, vec3 color); // The colour of one without a picture.

	nvrhi::ITexture* Picture() const { return m_Picture; }
	nvrhi::ITexture* Reflection() const { return m_Reflection; }
	nvrhi::ITexture* Diffuse() const { return m_Diffuse; }
	nvrhi::ITexture* Table() const { return m_Table; }
	static constexpr uint32_t ReflectionMips = 6;

private:
	nvrhi::IDevice* m_Device = nullptr;
	ComputePass m_MakeCube, m_Shrink, m_Blur, m_MakeTable;
	nvrhi::SamplerHandle m_Smooth;
	nvrhi::TextureHandle m_Black;
	nvrhi::TextureHandle m_Picture, m_Reflection, m_Diffuse, m_Table;
	bool m_IsMade = false;
	nvrhi::TextureHandle m_MadeFrom;
	vec3 m_MadeOf{0.0f};
};

} // namespace Engine
