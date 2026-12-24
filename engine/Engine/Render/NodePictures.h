#pragma once
// Draws what comes out of single nodes of a shader, for an editor: each into a square of one texture.
#include "Engine/Render/RenderAssets.h"

namespace Engine
{

struct NodePicture
{
	std::span<const std::byte> Code; // PicturePixel in NodePicture.hlsl, compiled with what was written of the node.
	const ShaderGraph* Graph = nullptr;
	const WrittenShader* Written = nullptr;
	uvec2 Corner{0};
	uint32_t Size = 0; // Pixels.
};

class NodePictures
{
public:
	Result<void> Create(nvrhi::IDevice* device);
	// `material` is the one whose own values MaterialValues gives. All that is shown is given each time: what is left
	// out is forgotten.
	void Draw(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, std::span<const NodePicture> pictures,
		AssetId material, float clock, RenderAssets& assets);

private:
	nvrhi::IDevice* m_Device = nullptr;
	nvrhi::ShaderHandle m_Vertex;
	nvrhi::BindingLayoutHandle m_Layout;
	std::unordered_map<uint64_t, nvrhi::GraphicsPipelineHandle> m_Pipelines; // By the keys of what was written.
	GrowingBuffer m_Values{"NodeValues", sizeof(glm::uvec4)};
	CachedBindings m_Set;
};

} // namespace Engine
