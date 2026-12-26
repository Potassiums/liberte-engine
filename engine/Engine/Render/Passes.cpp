#include "Engine/Render/Passes.h"

#include <nvrhi/utils.h>

#include <algorithm>
#include <format>

namespace Engine
{

nvrhi::ShaderHandle MakeShader(nvrhi::IDevice* device, nvrhi::ShaderType stage, const ShaderCode& code)
{
	return device->createShader(
		nvrhi::ShaderDesc().setShaderType(stage).setEntryName(code.Entry).setDebugName(code.Entry), code.Bytes.data(),
		code.Bytes.size());
}

Result<void> ComputePass::Create(nvrhi::IDevice* device, const ShaderCode& code)
{
	m_Device = device;
	m_Shader = MakeShader(device, nvrhi::ShaderType::Compute, code);
	if (!m_Shader)
		return Error{std::format("the shader {} was refused", code.Entry)};
	return {};
}

nvrhi::BindingSetHandle ComputePass::Bind(const nvrhi::BindingSetDesc& resources)
{
	if (m_Layout)
		return m_Device->createBindingSet(resources, m_Layout);
	nvrhi::BindingSetHandle set;
	nvrhi::utils::CreateBindingSetAndLayout(m_Device, nvrhi::ShaderType::Compute, 0, resources, m_Layout, set);
	m_Pipeline = m_Device->createComputePipeline(
		nvrhi::ComputePipelineDesc().setComputeShader(m_Shader).addBindingLayout(m_Layout));
	return set;
}

void ComputePass::Run(nvrhi::ICommandList* commands, nvrhi::IBindingSet* resources, const void* push, size_t pushSize,
	uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ) const
{
	commands->setComputeState(nvrhi::ComputeState().setPipeline(m_Pipeline).addBindingSet(resources));
	if (push)
		commands->setPushConstants(push, pushSize);
	commands->dispatch(groupsX, groupsY, groupsZ);
}

Result<void> ScreenPass::Create(nvrhi::IDevice* device, const ShaderCode& vertex, const ShaderCode& pixel, bool isMixed)
{
	m_Device = device;
	m_IsMixed = isMixed;
	m_Vertex = MakeShader(device, nvrhi::ShaderType::Vertex, vertex);
	m_Pixel = MakeShader(device, nvrhi::ShaderType::Pixel, pixel);
	if (!m_Vertex || !m_Pixel)
		return Error{std::format("the shader {} was refused", m_Vertex ? pixel.Entry : vertex.Entry)};
	return {};
}

nvrhi::BindingSetHandle ScreenPass::Bind(const nvrhi::BindingSetDesc& resources)
{
	if (m_Layout)
		return m_Device->createBindingSet(resources, m_Layout);
	nvrhi::BindingSetHandle set;
	nvrhi::utils::CreateBindingSetAndLayout(m_Device, nvrhi::ShaderType::AllGraphics, 0, resources, m_Layout, set);
	return set;
}

void ScreenPass::Run(nvrhi::ICommandList* commands, nvrhi::IBindingSet* resources, nvrhi::IFramebuffer* target,
	const void* push, size_t pushSize, uint32_t corners)
{
	const nvrhi::FramebufferInfoEx& info = target->getFramebufferInfo();
	if (!m_Pipeline || m_Target != info)
	{
		nvrhi::GraphicsPipelineDesc desc;
		desc.setVertexShader(m_Vertex).setPixelShader(m_Pixel).addBindingLayout(m_Layout);
		desc.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
		desc.renderState.rasterState.setCullMode(nvrhi::RasterCullMode::None);
		if (m_IsMixed)
			desc.renderState.blendState.targets[0]
				.enableBlend()
				.setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
				.setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
				.setSrcBlendAlpha(nvrhi::BlendFactor::Zero)
				.setDestBlendAlpha(nvrhi::BlendFactor::One);
		m_Pipeline = m_Device->createGraphicsPipeline(desc, info);
		m_Target = info;
	}
	nvrhi::GraphicsState state;
	state.setPipeline(m_Pipeline).setFramebuffer(target).addBindingSet(resources);
	state.viewport.addViewportAndScissorRect(info.getViewport());
	commands->setGraphicsState(state);
	commands->setPushConstants(push, pushSize);
	commands->draw(nvrhi::DrawArguments().setVertexCount(corners));
}

void PassTimer::BeginPicture(nvrhi::IDevice* device)
{
	m_Device = device;
	m_Current = (m_Current + 1) % m_Pictures.size();
	Picture& picture = m_Pictures[m_Current];
	for (size_t i = 0; i < picture.Names.size(); i++)
		if (!device->pollTimerQuery(picture.Queries[i]))
		{
			m_IsCounting = false; // Still being drawn: this one is not measured.
			return;
		}
	if (!picture.Names.empty())
	{
		m_Passes.clear();
		for (size_t i = 0; i < picture.Names.size(); i++)
			m_Passes.push_back({picture.Names[i], device->getTimerQueryTime(picture.Queries[i]) * 1000});
	}
	for (size_t i = 0; i < picture.Names.size(); i++)
		device->resetTimerQuery(picture.Queries[i]);
	picture.Names.clear();
	m_IsCounting = true;
}

void PassTimer::Begin(nvrhi::ICommandList* commands, const char* name)
{
	commands->beginMarker(name);
	if (!m_IsCounting)
		return;
	Picture& picture = m_Pictures[m_Current];
	if (picture.Names.size() == picture.Queries.size())
		picture.Queries.push_back(m_Device->createTimerQuery());
	commands->beginTimerQuery(picture.Queries[picture.Names.size()]);
	picture.Names.push_back(name);
}

void PassTimer::End(nvrhi::ICommandList* commands)
{
	if (m_IsCounting)
	{
		const Picture& picture = m_Pictures[m_Current];
		commands->endTimerQuery(picture.Queries[picture.Names.size() - 1]);
	}
	commands->endMarker();
}

bool GrowingBuffer::Reserve(nvrhi::IDevice* device, size_t count)
{
	const bool isNew = !m_Buffer || count > m_Capacity;
	if (isNew)
	{
		m_Capacity = std::max<size_t>({count, m_Capacity * 2, 64});
		m_Buffer = device->createBuffer(nvrhi::BufferDesc()
				.setByteSize(m_Capacity * m_ElementSize)
				.setStructStride(m_ElementSize)
				.setDebugName(m_Name)
				.setCanHaveUAVs(m_IsComputed)
				.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	}
	return isNew;
}

bool GrowingBuffer::Write(
	nvrhi::IDevice* device, nvrhi::ICommandList* commands, const void* data, size_t count, size_t more)
{
	const bool isNew = Reserve(device, count + more);
	if (count > 0)
		commands->writeBuffer(m_Buffer, data, count * m_ElementSize);
	return isNew;
}

} // namespace Engine
