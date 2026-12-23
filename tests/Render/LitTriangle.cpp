#include "Render/LitTriangle.h"

#include "Engine/Math/Math.h"

#include <nvrhi/utils.h>

#include <cstddef>
#include <iterator>

#include "Shaders/LitTrianglePixelMain.h"
#include "Shaders/LitTriangleVertexMain.h"

namespace Tests
{
namespace
{

using namespace Engine;

struct Vertex
{
	vec3 Position, Normal, Color;
};

constexpr Vertex Corners[] = {
	{{-0.9f, -0.6f, 0}, {-0.8f, 0, 0.6f}, {0.9f, 0.55f, 0.2f}},
	{{0.9f, -0.6f, 0}, {0.8f, 0, 0.6f}, {0.9f, 0.55f, 0.2f}},
	{{0, 0.95f, 0}, {0, 0.6f, 0.8f}, {0.9f, 0.55f, 0.2f}},
};

struct Constants
{
	mat4 ToClip;
	vec3 TowardLight;
	float Ambient;
	vec3 LightColor;
	float Unused;
};

} // namespace

Result<void> LitTriangle::Create(nvrhi::IDevice* device, const nvrhi::FramebufferInfo& target)
{
	const nvrhi::ShaderHandle vertexShader =
		device->createShader(nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Vertex).setEntryName("VertexMain"),
			s_LitTriangleVertexMain, sizeof(s_LitTriangleVertexMain));
	const nvrhi::ShaderHandle pixelShader =
		device->createShader(nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Pixel).setEntryName("PixelMain"),
			s_LitTrianglePixelMain, sizeof(s_LitTrianglePixelMain));
	if (!vertexShader || !pixelShader)
		return Error{"the triangle's shaders were refused"};

	const nvrhi::VertexAttributeDesc attributes[] = {
		nvrhi::VertexAttributeDesc()
			.setName("POSITION")
			.setFormat(nvrhi::Format::RGB32_FLOAT)
			.setOffset(offsetof(Vertex, Position))
			.setElementStride(sizeof(Vertex)),
		nvrhi::VertexAttributeDesc()
			.setName("NORMAL")
			.setFormat(nvrhi::Format::RGB32_FLOAT)
			.setOffset(offsetof(Vertex, Normal))
			.setElementStride(sizeof(Vertex)),
		nvrhi::VertexAttributeDesc()
			.setName("COLOR")
			.setFormat(nvrhi::Format::RGB32_FLOAT)
			.setOffset(offsetof(Vertex, Color))
			.setElementStride(sizeof(Vertex)),
	};
	m_Input = device->createInputLayout(attributes, uint32_t(std::size(attributes)));
	m_Vertices = device->createBuffer(nvrhi::BufferDesc()
			.setByteSize(sizeof(Corners))
			.setDebugName("Triangle")
			.setIsVertexBuffer(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::VertexBuffer));
	m_Constants = device->createBuffer(
		nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(Constants), "TriangleConstants", 16));

	const nvrhi::BindingSetDesc bindings =
		nvrhi::BindingSetDesc().addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Constants));
	if (!nvrhi::utils::CreateBindingSetAndLayout(
			device, nvrhi::ShaderType::AllGraphics, 0, bindings, m_Layout, m_Bindings))
		return Error{"the triangle's constants could not be bound"};

	nvrhi::GraphicsPipelineDesc pipeline;
	pipeline.setInputLayout(m_Input).setVertexShader(vertexShader).setPixelShader(pixelShader);
	pipeline.addBindingLayout(m_Layout);
	pipeline.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
	pipeline.renderState.rasterState.setCullMode(nvrhi::RasterCullMode::Back).setFrontCounterClockwise(true);
	m_Pipeline = device->createGraphicsPipeline(pipeline, target);
	if (!m_Pipeline)
		return Error{"the triangle's pipeline could not be made"};

	const nvrhi::CommandListHandle commands = device->createCommandList();
	commands->open();
	commands->writeBuffer(m_Vertices, Corners, sizeof(Corners));
	commands->close();
	device->executeCommandList(commands);
	return {};
}

void LitTriangle::Draw(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target) const
{
	const nvrhi::FramebufferInfoEx& info = target->getFramebufferInfo();
	const mat4 view = glm::lookAtRH(vec3(0.5f, 0.35f, 3), vec3(0, 0.1f, 0), vec3(0, 1, 0));
	Constants constants{};
	constants.ToClip = PerspectiveReversed(glm::radians(45.0f), float(info.width) / float(info.height), 0.1f) * view;
	constants.TowardLight = glm::normalize(vec3(-0.7f, 0.5f, 0.5f));
	constants.Ambient = 0.05f;
	constants.LightColor = vec3(1);

	nvrhi::utils::ClearColorAttachment(commands, target, 0, nvrhi::Color(0.01f, 0.012f, 0.015f, 1));
	commands->writeBuffer(m_Constants, &constants, sizeof(constants));
	nvrhi::GraphicsState state;
	state.setPipeline(m_Pipeline).setFramebuffer(target).addBindingSet(m_Bindings);
	state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(m_Vertices));
	state.viewport.addViewportAndScissorRect(info.getViewport());
	commands->setGraphicsState(state);
	commands->draw(nvrhi::DrawArguments().setVertexCount(3));
}

} // namespace Tests
