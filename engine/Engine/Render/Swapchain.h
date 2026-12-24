#pragma once
// The pictures a window shows, one after the other. Each frame: Begin, draw into the framebuffer it gives, Present.
#include "Engine/Core/Result.h"
#include "Engine/Math/Math.h"

#include <nvrhi/nvrhi.h>

#include <memory>

namespace Engine
{

class GraphicsDevice;
class Window;

struct SwapchainDesc
{
	bool VerticalSync = true;
	// True: what is written into it are amounts of light, as a scene's are. False: the screen's own numbers, by which
	// an interface is mixed.
	bool TakesLight = true;
};

class Swapchain
{
public:
	static Result<std::unique_ptr<Swapchain>> Create(
		GraphicsDevice& device, const Window& window, const SwapchainDesc& desc = {});
	~Swapchain();
	Swapchain(const Swapchain&) = delete;
	Swapchain& operator=(const Swapchain&) = delete;

	// Null: there is nothing to draw into just now (the window is minimized). Call it again next frame.
	nvrhi::IFramebuffer* Begin();
	void Present();
	// Waits until the last picture has come to the screen, or the one before it where that is too late for the next one
	// (ScreenPace). To be called before the mouse is asked for: Begin waits as well, but whoever has asked already
	// shows where the mouse was then, and that is several pictures ago. False: the graphics card cannot tell, or the
	// screen shows nothing of the window.
	bool WaitForScreen();

	nvrhi::Format Format() const { return m_Format; }
	uvec2 Size() const { return m_Size; }

private:
	struct Parts;
	Swapchain(GraphicsDevice& device, const Window& window, const SwapchainDesc& desc);
	Result<void> Make();
	void Release();

	GraphicsDevice& m_Device;
	const Window& m_Window;
	SwapchainDesc m_Desc;
	std::unique_ptr<Parts> m_Parts;
	nvrhi::Format m_Format = nvrhi::Format::UNKNOWN;
	uvec2 m_Size{0, 0};
	bool m_OutOfDate = false;
};

} // namespace Engine
