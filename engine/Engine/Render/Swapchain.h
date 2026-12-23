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

class Swapchain
{
public:
	static Result<std::unique_ptr<Swapchain>> Create(GraphicsDevice& device, const Window& window, bool verticalSync);
	~Swapchain();
	Swapchain(const Swapchain&) = delete;
	Swapchain& operator=(const Swapchain&) = delete;

	// Null: there is nothing to draw into just now (the window is minimized). Call it again next frame.
	nvrhi::IFramebuffer* Begin();
	void Present();

	nvrhi::Format Format() const { return m_Format; }
	uvec2 Size() const { return m_Size; }

private:
	struct Parts;
	Swapchain(GraphicsDevice& device, const Window& window, bool verticalSync);
	Result<void> Make();
	void Release();

	GraphicsDevice& m_Device;
	const Window& m_Window;
	bool m_VerticalSync;
	std::unique_ptr<Parts> m_Parts;
	nvrhi::Format m_Format = nvrhi::Format::UNKNOWN;
	uvec2 m_Size{0, 0};
	bool m_OutOfDate = false;
};

} // namespace Engine
