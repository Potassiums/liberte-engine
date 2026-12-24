#pragma once
// A window of the desktop, through GLFW. Only the main thread may use it.
#include "Engine/Core/Result.h"
#include "Engine/Input/InputEvent.h"
#include "Engine/Math/Math.h"

#include <array>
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
	bool Resizable = true;               // By the user.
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

	// What was pressed, let go and moved since the last call, in the order it happened. When the window loses the focus
	// everything that was held is let go. Of several gamepads the first is used.
	std::vector<InputEvent> TakeEvents();
	// Takes in what waits by now, but not where the pointer went. For when the program has moved it itself, and what
	// the system has to tell of it may still be from before.
	void DropMotion();

	// What GraphicsDeviceDesc::SurfaceExtensions has to be to draw into windows.
	static Result<std::vector<std::string>> RequiredExtensions();
	GLFWwindow* Native() const { return m_Window; }

private:
	explicit Window(GLFWwindow* window);
	void ButtonChanged(InputControl control, int action);
	void PointerMoved(vec2 pointer);
	void ReadGamepad();

	GLFWwindow* m_Window = nullptr;
	std::vector<InputEvent> m_Events;
	vec2 m_Pointer{0.0f};
	std::array<float, s_InputControlCount> m_Gamepad{}; // What was last said of it.
};

} // namespace Engine
