#pragma once
// A window of the desktop, through GLFW. Only the main thread may use it.
#include "Engine/Core/Result.h"
#include "Engine/Math/Math.h"

#include <memory>
#include <string>
#include <vector>

struct GLFWwindow;

namespace Engine
{

struct WindowDesc
{
	std::string Title;
	uint32_t Width = 1280, Height = 720; // Of the picture in it, in screen units.
	bool Visible = true;                 // False: it exists, but is never shown (tests).
};

class Window
{
public:
	static Result<std::unique_ptr<Window>> Create(const WindowDesc& desc);
	~Window();
	Window(const Window&) = delete;
	Window& operator=(const Window&) = delete;

	// Takes in what the system and the user did since the last call.
	static void PollEvents();
	bool ShouldClose() const;
	uvec2 PixelSize() const; // Zero while it is minimized.

	// What GraphicsDeviceDesc::SurfaceExtensions has to be to draw into windows.
	static Result<std::vector<std::string>> RequiredExtensions();
	GLFWwindow* Native() const { return m_Window; }

private:
	explicit Window(GLFWwindow* window)
		: m_Window(window)
	{
	}
	GLFWwindow* m_Window = nullptr;
};

} // namespace Engine
