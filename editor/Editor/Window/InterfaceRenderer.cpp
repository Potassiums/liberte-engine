#include "Editor/Window/InterfaceRenderer.h"

#include "Engine/Math/Math.h"
#include "Engine/Render/Passes.h"
#include "Shaders/InterfacePixelMain.h"
#include "Shaders/InterfaceVertexMain.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Engine::Editor::Ui
{

namespace
{

struct Push
{
	vec2 Scale;
	vec2 Move;
};

// The lowest bit of a texture's address is never used, so it can say how it is to be looked at.
constexpr ImTextureID s_SharpBit = 1;

} // namespace

ImTextureID IdOf(nvrhi::ITexture* texture, bool isSmooth)
{
	return reinterpret_cast<uintptr_t>(texture) | (isSmooth ? 0 : s_SharpBit);
}

Result<std::unique_ptr<InterfaceRenderer>> InterfaceRenderer::Create(nvrhi::IDevice* device)
{
	std::unique_ptr<InterfaceRenderer> renderer(new InterfaceRenderer(device));
	if (Result<void> made = renderer->Make(); !made)
		return made.GetError();
	return renderer;
}

Result<void> InterfaceRenderer::Make()
{
	m_VertexShader = MakeShader(m_Device, nvrhi::ShaderType::Vertex, {"VertexMain", s_InterfaceVertexMain});
	m_PixelShader = MakeShader(m_Device, nvrhi::ShaderType::Pixel, {"PixelMain", s_InterfacePixelMain});
	const auto attribute = [](const char* name, nvrhi::Format format, uint32_t offset)
	{
		return nvrhi::VertexAttributeDesc().setName(name).setFormat(format).setOffset(offset).setElementStride(
			sizeof(ImDrawVert));
	};
	const nvrhi::VertexAttributeDesc attributes[] = {
		attribute("POSITION", nvrhi::Format::RG32_FLOAT, offsetof(ImDrawVert, pos)),
		attribute("TEXCOORD", nvrhi::Format::RG32_FLOAT, offsetof(ImDrawVert, uv)),
		attribute("COLOR", nvrhi::Format::RGBA8_UNORM, offsetof(ImDrawVert, col)),
	};
	m_Input = m_Device->createInputLayout(attributes, static_cast<uint32_t>(std::size(attributes)));
	m_Layout = m_Device->createBindingLayout(nvrhi::BindingLayoutDesc()
			.setVisibility(nvrhi::ShaderType::AllGraphics)
			.addItem(nvrhi::BindingLayoutItem::PushConstants(0, sizeof(Push)))
			.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0))
			.addItem(nvrhi::BindingLayoutItem::Sampler(0)));
	const nvrhi::SamplerDesc clamped =
		nvrhi::SamplerDesc().setAllAddressModes(nvrhi::SamplerAddressMode::Clamp).setAllFilters(true);
	m_Smooth = m_Device->createSampler(clamped);
	m_Sharp = m_Device->createSampler(nvrhi::SamplerDesc(clamped).setMagFilter(false));
	if (!m_VertexShader || !m_PixelShader || !m_Input || !m_Layout || !m_Smooth || !m_Sharp)
		return Error{"the graphics card refused what the interface is drawn with"};
	return {};
}

void InterfaceRenderer::UpdateTextures(nvrhi::ICommandList* commands, const ImDrawData& data)
{
	if (!data.Textures)
		return;
	for (ImTextureData* texture : *data.Textures)
	{
		if (texture->Status == ImTextureStatus_WantCreate)
		{
			nvrhi::TextureHandle made = m_Device->createTexture(nvrhi::TextureDesc()
					.setDebugName("Interface")
					.setWidth(static_cast<uint32_t>(texture->Width))
					.setHeight(static_cast<uint32_t>(texture->Height))
					.setFormat(nvrhi::Format::RGBA8_UNORM)
					.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
			if (!made)
				continue; // It asks again with the next picture.
			texture->SetTexID(IdOf(made));
			m_Textures[texture->UniqueID] = std::move(made);
		}
		if (texture->Status == ImTextureStatus_WantCreate || texture->Status == ImTextureStatus_WantUpdates)
		{
			// Whole, because a part of one cannot be written. It happens only when letters come that were not there.
			commands->writeTexture(
				m_Textures[texture->UniqueID], 0, 0, texture->GetPixels(), static_cast<size_t>(texture->GetPitch()));
			texture->SetStatus(ImTextureStatus_OK);
		}
		if (texture->Status == ImTextureStatus_WantDestroy && texture->UnusedFrames > 0)
		{
			m_Bindings.erase(texture->GetTexID());
			m_Textures.erase(texture->UniqueID);
			texture->SetTexID(ImTextureID_Invalid);
			texture->SetStatus(ImTextureStatus_Destroyed);
		}
	}
}

void InterfaceRenderer::WriteBuffers(nvrhi::ICommandList* commands, const ImDrawData& data)
{
	const auto grow = [&](nvrhi::BufferHandle& buffer, size_t bytes, bool isIndex)
	{
		if (buffer && buffer->getDesc().byteSize >= bytes)
			return;
		nvrhi::BufferDesc desc;
		desc.setByteSize(std::max<size_t>(bytes + bytes / 2, 1 << 16)).setDebugName("Interface");
		desc.isVertexBuffer = !isIndex;
		desc.isIndexBuffer = isIndex;
		desc.enableAutomaticStateTracking(
			isIndex ? nvrhi::ResourceStates::IndexBuffer : nvrhi::ResourceStates::VertexBuffer);
		buffer = m_Device->createBuffer(desc);
	};
	std::vector<ImDrawVert> corners;
	std::vector<ImDrawIdx> indices;
	corners.reserve(static_cast<size_t>(data.TotalVtxCount));
	indices.reserve(static_cast<size_t>(data.TotalIdxCount) + 1);
	for (const ImDrawList* list : data.CmdLists)
	{
		corners.insert(corners.end(), list->VtxBuffer.begin(), list->VtxBuffer.end());
		indices.insert(indices.end(), list->IdxBuffer.begin(), list->IdxBuffer.end());
	}
	if (indices.size() % 2 == 1) // Vulkan copies four bytes at a time.
		indices.push_back(0);
	grow(m_Corners, corners.size() * sizeof(ImDrawVert), false);
	grow(m_Indices, indices.size() * sizeof(ImDrawIdx), true);
	commands->writeBuffer(m_Corners, corners.data(), corners.size() * sizeof(ImDrawVert));
	commands->writeBuffer(m_Indices, indices.data(), indices.size() * sizeof(ImDrawIdx));
}

nvrhi::IBindingSet* InterfaceRenderer::BindingOf(ImTextureID id)
{
	Binding& binding = m_Bindings[id];
	if (!binding.Set)
	{
		nvrhi::ITexture* texture = reinterpret_cast<nvrhi::ITexture*>(static_cast<uintptr_t>(id & ~s_SharpBit));
		binding.Set = m_Device->createBindingSet(
			nvrhi::BindingSetDesc()
				.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(Push)))
				.addItem(nvrhi::BindingSetItem::Texture_SRV(0, texture))
				.addItem(nvrhi::BindingSetItem::Sampler(0, id & s_SharpBit ? m_Sharp : m_Smooth)),
			m_Layout);
	}
	binding.LastUse = m_Pictures;
	return binding.Set;
}

void InterfaceRenderer::Draw(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, const ImDrawData& data)
{
	m_Pictures++;
	UpdateTextures(commands, data);
	const vec2 scale{data.FramebufferScale.x, data.FramebufferScale.y};
	if (data.TotalIdxCount == 0 || data.DisplaySize.x <= 0 || data.DisplaySize.y <= 0)
		return;
	WriteBuffers(commands, data);

	const nvrhi::FramebufferInfoEx& info = target->getFramebufferInfo();
	if (!m_Pipeline || m_Target != info)
	{
		nvrhi::GraphicsPipelineDesc desc;
		desc.setInputLayout(m_Input).setVertexShader(m_VertexShader).setPixelShader(m_PixelShader);
		desc.addBindingLayout(m_Layout);
		desc.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
		desc.renderState.rasterState.setCullMode(nvrhi::RasterCullMode::None).setScissorEnable(true);
		desc.renderState.blendState.targets[0]
			.enableBlend()
			.setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
			.setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
			.setSrcBlendAlpha(nvrhi::BlendFactor::One)
			.setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha);
		m_Pipeline = m_Device->createGraphicsPipeline(desc, info);
		m_Target = info;
	}

	// Vulkan's -1, -1 is the upper left corner; NVRHI turns the picture so that it is the lower left one.
	const vec2 size{data.DisplaySize.x, data.DisplaySize.y}, at{data.DisplayPos.x, data.DisplayPos.y};
	const Push push{.Scale = vec2(2, -2) / size, .Move = vec2(-1, 1) - at * vec2(2, -2) / size};
	nvrhi::GraphicsState state;
	state.setPipeline(m_Pipeline).setFramebuffer(target);
	state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(m_Corners));
	state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(m_Indices).setFormat(
		sizeof(ImDrawIdx) == 2 ? nvrhi::Format::R16_UINT : nvrhi::Format::R32_UINT));
	state.viewport.addViewport(info.getViewport());
	state.viewport.addScissorRect({});
	state.bindings.resize(1);

	commands->beginMarker("Interface");
	uint32_t firstCorner = 0, firstIndex = 0;
	const vec2 most{info.width, info.height};
	for (const ImDrawList* list : data.CmdLists)
	{
		for (const ImDrawCmd& command : list->CmdBuffer)
		{
			if (command.UserCallback)
			{
				command.UserCallback(list, &command);
				continue;
			}
			const vec2 low = clamp((vec2(command.ClipRect.x, command.ClipRect.y) - at) * scale, vec2(0), most),
					   high = clamp((vec2(command.ClipRect.z, command.ClipRect.w) - at) * scale, vec2(0), most);
			if (high.x <= low.x || high.y <= low.y || command.ElemCount == 0)
				continue;
			state.bindings[0] = BindingOf(command.GetTexID());
			state.viewport.scissorRects[0] = nvrhi::Rect(
				int(std::floor(low.x)), int(std::ceil(high.x)), int(std::floor(low.y)), int(std::ceil(high.y)));
			commands->setGraphicsState(state);
			commands->setPushConstants(&push, sizeof(push));
			commands->drawIndexed(nvrhi::DrawArguments()
					.setVertexCount(command.ElemCount)
					.setStartIndexLocation(firstIndex + command.IdxOffset)
					.setStartVertexLocation(firstCorner + command.VtxOffset));
		}
		firstCorner += static_cast<uint32_t>(list->VtxBuffer.Size);
		firstIndex += static_cast<uint32_t>(list->IdxBuffer.Size);
	}
	commands->endMarker();
	// What was not drawn is let go of: another texture may come to lie at its address.
	std::erase_if(m_Bindings, [&](const auto& entry) { return entry.second.LastUse != m_Pictures; });
}

} // namespace Engine::Editor::Ui
