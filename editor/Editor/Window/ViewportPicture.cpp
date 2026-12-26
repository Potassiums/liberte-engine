#include "Editor/Window/ViewportPicture.h"

#include "Editor/Window/InterfaceRenderer.h"
#include "Editor/Window/Modelling/ModelTool.h"

#include <chrono>
#include <format>

namespace Engine::Editor::Ui
{

ImTextureID ViewportPicture::Prepare(Session& session, uvec2 size)
{
	if (!m_Problem.empty())
		return ImTextureID_Invalid; // Asked once: opening a card that is not there takes long.
	const Result<SceneRenderer*> renderer = session.Renderer();
	if (!renderer)
	{
		m_Problem = renderer.GetError().Describe();
		return ImTextureID_Invalid;
	}
	if (!m_Buffers)
		m_Buffers = (*renderer)->MakeBuffers();
	if (!m_Texture || size != m_Size)
	{
		nvrhi::IDevice* device = (*session.Card())->Nvrhi();
		// In the screen's numbers, as the interface that shows it.
		nvrhi::TextureHandle texture = device->createTexture(nvrhi::TextureDesc()
				.setDebugName("Viewport")
				.setWidth(size.x)
				.setHeight(size.y)
				.setFormat(nvrhi::Format::RGBA8_UNORM)
				.setIsRenderTarget(true)
				.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
		if (!texture)
		{
			m_Problem = std::format("the graphics card has no memory left for a picture of {} x {}", size.x, size.y);
			return ImTextureID_Invalid;
		}
		m_Target = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(texture));
		m_Texture = std::move(texture);
		m_Size = size;
	}
	m_IsWanted = true;
	return IdOf(m_Texture);
}

void ViewportPicture::Draw(Session& session, nvrhi::ICommandList* commands, const ToolPreview* preview)
{
	if (!std::exchange(m_IsWanted, false))
		return;
	SceneRenderer* renderer = *session.Renderer();
	const auto began = std::chrono::steady_clock::now();
	session.GatherShown(m_Scene);
	for (const auto& [entity, seconds] : Particles)
		for (RenderParticles& source : m_Scene.Particles)
			if (source.Source == entity)
				source.Shown = seconds;
	if (preview)
	{
		if (const Entity hidden = session.Shown().Find(preview->Hidden); hidden != Entity::None)
			std::erase_if(m_Scene.Things, [&](const RenderThing& thing) { return thing.Source == hidden; });
		for (const ToolPreview::Body& body : preview->Bodies)
			m_Scene.Things.push_back({.WorldFromLocal = body.Place, .Renderer = &body.Look, .Edited = &body.Mesh});
	}
	InterfaceLayout over;
	if (Interface)
	{
		over = session.InterfaceFor(*Interface);
		View.Interface = &over;
	}
	renderer->Render(commands, m_Target, m_Scene, View, *m_Buffers);
	View.Interface = nullptr;
	m_Cost.Processor = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count();
	m_Cost.Statistics = renderer->Statistics();
	m_Cost.Card = 0;
	for (const PassTimer::Pass& pass : m_Cost.Statistics.Passes)
		m_Cost.Card += pass.Milliseconds;
}

} // namespace Engine::Editor::Ui
