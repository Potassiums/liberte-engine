#include "Engine/Platform/Window.h"

#include <GLFW/glfw3.h>

namespace Engine
{
namespace
{

std::string LastProblem()
{
	const char* text = nullptr;
	glfwGetError(&text);
	return text ? text : "unknown reason";
}

// GLFW runs from the first use to the end of the program: starting it again and again is slow on some systems.
Result<void> StartGlfw()
{
	struct Session
	{
		bool Started = glfwInit() == GLFW_TRUE;
		std::string Problem = Started ? "" : LastProblem();
		~Session()
		{
			if (Started)
				glfwTerminate();
		}
	};
	static Session s_Session;
	if (!s_Session.Started)
		return Error{"the window system could not be started: " + s_Session.Problem};
	return {};
}

} // namespace

Result<std::unique_ptr<Window>> Window::Create(const WindowDesc& desc)
{
	if (Result<void> started = StartGlfw(); !started)
		return started.GetError();
	glfwDefaultWindowHints();
	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
	glfwWindowHint(GLFW_VISIBLE, desc.Visible ? GLFW_TRUE : GLFW_FALSE);
	glfwWindowHint(GLFW_FOCUSED, desc.Visible ? GLFW_TRUE : GLFW_FALSE);
	GLFWwindow* window = glfwCreateWindow(int(desc.Width), int(desc.Height), desc.Title.c_str(), nullptr, nullptr);
	if (!window)
		return Error{"the window could not be opened: " + LastProblem()};
	return std::unique_ptr<Window>(new Window(window));
}

Window::~Window()
{
	glfwDestroyWindow(m_Window);
}

void Window::PollEvents()
{
	glfwPollEvents();
}

bool Window::ShouldClose() const
{
	return glfwWindowShouldClose(m_Window) == GLFW_TRUE;
}

uvec2 Window::PixelSize() const
{
	int width = 0, height = 0;
	glfwGetFramebufferSize(m_Window, &width, &height);
	return {uint32_t(width), uint32_t(height)};
}

Result<std::vector<std::string>> Window::RequiredExtensions()
{
	if (Result<void> started = StartGlfw(); !started)
		return started.GetError();
	uint32_t count = 0;
	const char** names = glfwGetRequiredInstanceExtensions(&count);
	if (!names)
		return Error{"Vulkan cannot draw into windows on this computer: " + LastProblem()};
	return std::vector<std::string>(names, names + count);
}

} // namespace Engine
