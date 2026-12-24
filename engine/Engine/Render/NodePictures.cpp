#include "Engine/Render/NodePictures.h"

#include "Engine/ShaderGraph/ShaderWriter.h"

#include <algorithm>

#include "Shaders/FinishScreenMain.h"

namespace Engine
{

static_assert(sizeof(Shaders::NodePicturePush) == 32);

Result<void> NodePictures::Create(nvrhi::IDevice* device)
{
	m_Device = device;
	m_Vertex = MakeShader(device, nvrhi::ShaderType::Vertex, {"ScreenMain", s_FinishScreenMain});
	using Item = nvrhi::BindingLayoutItem;
	m_Layout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
			.setVisibility(nvrhi::ShaderType::AllGraphics)
			.addItem(Item::PushConstants(0, sizeof(Shaders::NodePicturePush)))
			.addItem(Item::StructuredBuffer_SRV(2))
			.addItem(Item::StructuredBuffer_SRV(24))
			.addItem(Item::Sampler(0).setSize(Shaders::SamplerCount)));
	if (!m_Vertex || !m_Layout)
		return Error{"the pictures of nodes could not be prepared"};
	return {};
}

void NodePictures::Draw(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target,
	std::span<const NodePicture> pictures, AssetId material, float clock, RenderAssets& assets)
{
	std::vector<glm::uvec4> values(1); // Never empty: such a buffer cannot be bound.
	std::vector<uint32_t> first;
	for (const NodePicture& picture : pictures)
	{
		first.push_back(static_cast<uint32_t>(values.size()));
		const std::vector<glm::uvec4> own = ValuesOf(*picture.Graph, *picture.Written,
			[&](AssetId image, TextureUse use)
			{
				bool hasFailed = false; // Then it is white, and the material itself shows that one is missing.
				return assets.GetTexture(image, use, hasFailed);
			});
		values.insert(values.end(), own.begin(), own.end());
	}
	const uint32_t materialIndex = assets.GetMaterial(material).Index;
	assets.End();
	m_Values.Write(m_Device, commands, values.data(), values.size());

	std::erase_if(m_Pipelines,
		[&](const auto& pipeline)
		{
			return std::ranges::none_of(
				pictures, [&](const NodePicture& picture) { return picture.Written->Key == pipeline.first; });
		});
	nvrhi::BindingSetDesc resources;
	resources.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(Shaders::NodePicturePush)))
		.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(2, assets.Materials()))
		.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(24, m_Values.Get()));
	for (uint32_t i = 0; i < Shaders::SamplerCount; i++)
		resources.addItem(nvrhi::BindingSetItem::Sampler(0, assets.Samplers()[i]).setArrayElement(i));
	nvrhi::IBindingSet* set = m_Set.Get(m_Device, m_Layout, resources);

	for (size_t i = 0; i < pictures.size(); i++)
	{
		const NodePicture& picture = pictures[i];
		nvrhi::GraphicsPipelineHandle& pipeline = m_Pipelines[picture.Written->Key];
		if (!pipeline)
		{
			const nvrhi::ShaderHandle pixel = m_Device->createShader(
				nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Pixel).setEntryName("PicturePixel"),
				picture.Code.data(), picture.Code.size());
			nvrhi::GraphicsPipelineDesc desc;
			desc.setVertexShader(m_Vertex).setPixelShader(pixel);
			desc.addBindingLayout(m_Layout).addBindingLayout(assets.TextureLayout());
			desc.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
			desc.renderState.rasterState.setCullMode(nvrhi::RasterCullMode::None);
			pipeline = m_Device->createGraphicsPipeline(desc, target->getFramebufferInfo());
		}
		const vec2 corner(picture.Corner);
		const float size = static_cast<float>(picture.Size);
		nvrhi::GraphicsState state;
		state.setPipeline(pipeline).setFramebuffer(target).addBindingSet(set).addBindingSet(assets.Textures());
		state.viewport.addViewportAndScissorRect(
			nvrhi::Viewport(corner.x, corner.x + size, corner.y, corner.y + size, 0, 1));
		commands->setGraphicsState(state);
		const Shaders::NodePicturePush push{corner, size, clock, first[i], materialIndex, 0, 0};
		commands->setPushConstants(&push, sizeof(push));
		commands->draw(nvrhi::DrawArguments().setVertexCount(3));
	}
}

} // namespace Engine
