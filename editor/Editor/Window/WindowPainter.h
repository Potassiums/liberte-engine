#pragma once
// Puts an interface into a window of the desktop, with the graphics card.
#include "Editor/Session.h"
#include "Editor/Window/InterfaceRenderer.h"
#include "Engine/Platform/Window.h"
#include "Engine/Render/GraphicsDevice.h"
#include "Engine/Render/Swapchain.h"

#include <functional>

namespace Engine::Editor::Ui
{

// To be called before the session opens its graphics card, which can draw into windows then.
Result<void> AllowWindows(Session& session);

class WindowPainter
{
public:
	// Both have to outlive it.
	static Result<std::unique_ptr<WindowPainter>> Create(GraphicsDevice& card, Window& window);

	// `before` draws what the interface has in it as textures. Waits for the screen. False: there was nothing to draw
	// into.
	bool Draw(const ImDrawData& interface, const std::function<void(nvrhi::ICommandList*)>& before);
	// After a picture, before the mouse is asked for the next one.
	void WaitForScreen() { m_Swapchain->WaitForScreen(); }

private:
	explicit WindowPainter(GraphicsDevice& card)
		: m_Card(card)
	{
	}

	GraphicsDevice& m_Card;
	std::unique_ptr<Swapchain> m_Swapchain;
	std::unique_ptr<InterfaceRenderer> m_Renderer;
	nvrhi::CommandListHandle m_Commands;
};

} // namespace Engine::Editor::Ui
