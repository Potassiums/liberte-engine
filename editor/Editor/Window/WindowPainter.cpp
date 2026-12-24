#include "Editor/Window/WindowPainter.h"

namespace Engine::Editor::Ui
{

Result<void> AllowWindows(Session& session)
{
	Result<std::vector<std::string>> extensions = Window::RequiredExtensions();
	if (!extensions)
		return extensions.GetError();
	session.UseWindows(extensions.Take());
	return {};
}

Result<std::unique_ptr<WindowPainter>> WindowPainter::Create(GraphicsDevice& card, Window& window)
{
	std::unique_ptr<WindowPainter> painter(new WindowPainter(card));
	Result<std::unique_ptr<Swapchain>> swapchain = Swapchain::Create(card, window, {.TakesLight = false});
	if (!swapchain)
		return swapchain.GetError();
	painter->m_Swapchain = swapchain.Take();
	Result<std::unique_ptr<InterfaceRenderer>> renderer = InterfaceRenderer::Create(card.Nvrhi());
	if (!renderer)
		return renderer.GetError();
	painter->m_Renderer = renderer.Take();
	painter->m_Commands = card.Nvrhi()->createCommandList();
	return painter;
}

bool WindowPainter::Draw(const ImDrawData& interface, const std::function<void(nvrhi::ICommandList*)>& before)
{
	nvrhi::IFramebuffer* target = m_Swapchain->Begin();
	if (!target)
		return false;
	m_Commands->open();
	m_Commands->clearTextureFloat(
		target->getDesc().colorAttachments[0].texture, nvrhi::AllSubresources, nvrhi::Color(0, 0, 0, 1));
	before(m_Commands);
	m_Renderer->Draw(m_Commands, target, interface);
	m_Commands->close();
	m_Card.Nvrhi()->executeCommandList(m_Commands);
	m_Swapchain->Present();
	return true;
}

} // namespace Engine::Editor::Ui
