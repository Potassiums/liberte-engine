#pragma once
// The light that comes from the sky, prepared for surfaces of every roughness. Made on the card, and only when the sky
// is another one: from a picture in a few milliseconds, from an atmosphere, which has nothing small in it, in a
// fraction of one, so that it can change with every picture.
#include "Engine/Math/Math.h"
#include "Engine/Render/AtmosphereMaps.h"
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
	void Update(nvrhi::ICommandList* commands, AtmosphereMaps& atmosphere);

	nvrhi::ITexture* Picture() const { return m_Picture; }
	nvrhi::ITexture* Reflection() const { return m_Reflection; }
	nvrhi::ITexture* Diffuse() const { return m_Diffuse; }
	nvrhi::ITexture* Table() const { return m_Table; }
	static constexpr uint32_t ReflectionMips = 6;

private:
	void MakeTable(nvrhi::ICommandList* commands);
	void SetSize(uint32_t size);
	// Everything that is made from the largest mip of the picture.
	void Finish(nvrhi::ICommandList* commands, uint32_t samples);

	nvrhi::IDevice* m_Device = nullptr;
	ComputePass m_MakeCube, m_Shrink, m_Blur, m_MakeTable;
	nvrhi::SamplerHandle m_Smooth;
	nvrhi::TextureHandle m_Black;
	nvrhi::TextureHandle m_Picture, m_Reflection, m_Diffuse, m_Table;
	bool m_HasTable = false;
	enum class SourceKind : uint8_t
	{
		None,
		Picture,
		Color,
		Atmosphere,
	};
	SourceKind m_Source = SourceKind::None; // And which one of them:
	nvrhi::TextureHandle m_MadeFrom;
	vec3 m_MadeOf{0.0f};
	uint64_t m_MadeAt = 0;
};

} // namespace Engine
