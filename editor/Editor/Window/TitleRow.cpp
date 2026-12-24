#include "Editor/Window/TitleRow.h"

#include "Editor/Window/Workspace.h"

#include <GLFW/glfw3.h>

#include <algorithm>

#ifdef _WIN32
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
// clang-format off
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
// clang-format on
#endif

namespace Engine::Editor::Ui
{

namespace
{

constexpr int s_FirstWidth = 1600, s_FirstHeight = 900; // Before the user has said otherwise.

} // namespace

#ifdef _WIN32

namespace
{

constexpr const wchar_t* s_Property = L"EditorTitleRow";
constexpr UINT_PTR s_Timer = 0x71713;

// How far from its edge a window can be taken to resize it.
int EdgeOf(HWND window)
{
	const UINT dpi = GetDpiForWindow(window);
	return GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

bool IsIn(const ImVec4& place, POINT at)
{
	return float(at.x) >= place.x && float(at.x) < place.z && float(at.y) >= place.y && float(at.y) < place.w;
}

// The window keeps the system's frame, and with it the shadow, the round corners and snapping. Only the title is given
// to the interface.
class SystemTitleRow final : public TitleRow
{
public:
	SystemTitleRow(HWND window, const WindowFrame& frame, std::function<void()> goOn)
		: m_Window(window),
		  m_Frame(frame),
		  m_GoOn(std::move(goOn))
	{
		SetPropW(window, s_Property, this);
		m_Below = reinterpret_cast<WNDPROC>(
			SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&SystemTitleRow::Receive)));
		const BOOL isDark = TRUE;
		DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &isDark, sizeof(isDark));
		Refresh();
	}
	~SystemTitleRow() override
	{
		SetWindowLongPtrW(m_Window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(m_Below));
		RemovePropW(m_Window, s_Property);
		Refresh();
	}

private:
	void Refresh() const // The frame is measured anew.
	{
		SetWindowPos(m_Window, nullptr, 0, 0, 0, 0,
			SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
	}

	static LRESULT CALLBACK Receive(HWND window, UINT message, WPARAM wide, LPARAM longer)
	{
		return static_cast<SystemTitleRow*>(GetPropW(window, s_Property))->Answer(message, wide, longer);
	}
	LRESULT AnswerBelow(UINT message, WPARAM wide, LPARAM longer) const
	{
		return CallWindowProcW(m_Below, m_Window, message, wide, longer);
	}

	bool CanBeResized() const { return (GetWindowLongPtrW(m_Window, GWL_STYLE) & WS_THICKFRAME) != 0; }

	LRESULT Answer(UINT message, WPARAM wide, LPARAM longer)
	{
		switch (message)
		{
		case WM_NCCALCSIZE:
			if (wide && !CanBeResized())
				return 0; // It has no edges to take it by, so all of it is the interface's.
			if (wide)
			{
				RECT& room = reinterpret_cast<NCCALCSIZE_PARAMS*>(longer)->rgrc[0];
				const LONG top = room.top;
				const LRESULT result = AnswerBelow(message, wide, longer);
				// What is maximized reaches past the screen by the width of its edge.
				room.top = top + (IsZoomed(m_Window) ? EdgeOf(m_Window) : 0);
				return result;
			}
			break;
		case WM_NCHITTEST:
			return WhatIsAt(wide, longer);
		case WM_NCLBUTTONDOWN:
		case WM_NCLBUTTONDBLCLK:
			if (wide == HTMAXBUTTON) // Windows would draw a button of its own.
				return 0;
			break;
		case WM_NCLBUTTONUP:
			if (wide == HTMAXBUTTON)
			{
				ShowWindow(m_Window, IsZoomed(m_Window) ? SW_RESTORE : SW_MAXIMIZE);
				return 0;
			}
			break;
		case WM_ENTERSIZEMOVE:
		case WM_ENTERMENULOOP:
			SetTimer(m_Window, s_Timer, USER_TIMER_MINIMUM, nullptr);
			break;
		case WM_EXITSIZEMOVE:
		case WM_EXITMENULOOP:
			KillTimer(m_Window, s_Timer);
			break;
		case WM_TIMER:
			if (wide == s_Timer)
			{
				m_GoOn();
				return 0;
			}
			break;
		case WM_DPICHANGED: // It was moved to a screen with finer or coarser dots.
		{
			const LRESULT result = AnswerBelow(message, wide, longer);
			const RECT& to = *reinterpret_cast<const RECT*>(longer);
			SetWindowPos(m_Window, nullptr, to.left, to.top, to.right - to.left, to.bottom - to.top,
				SWP_NOZORDER | SWP_NOACTIVATE);
			return result;
		}
		default:
			break;
		}
		return AnswerBelow(message, wide, longer);
	}

	LRESULT WhatIsAt(WPARAM wide, LPARAM longer) const
	{
		const LRESULT known = AnswerBelow(WM_NCHITTEST, wide, longer);
		if (known != HTCLIENT)
			return known;
		POINT at{GET_X_LPARAM(longer), GET_Y_LPARAM(longer)};
		ScreenToClient(m_Window, &at);
		RECT room{};
		GetClientRect(m_Window, &room);
		const bool isHole = std::ranges::any_of(m_Frame.TitleHoles, [&](const ImVec4& hole) { return IsIn(hole, at); });
		const bool isMaximize = !isHole && IsIn(m_Frame.MaximizeButton, at);
		// The upper edge lies within the title now. Of a button it takes less.
		const int edge = EdgeOf(m_Window), corner = 2 * edge;
		if (CanBeResized() && !IsZoomed(m_Window) && at.y < (isHole || isMaximize ? edge / 2 : edge))
			return at.x < corner ? HTTOPLEFT : at.x >= room.right - corner ? HTTOPRIGHT : HTTOP;
		const bool isPlace =
			std::ranges::any_of(m_Frame.TitlePlaces, [&](const ImVec4& place) { return IsIn(place, at); });
		if ((float(at.y) >= m_Frame.TitleHeight && !isPlace) || isHole)
			return HTCLIENT;
		return isMaximize ? HTMAXBUTTON : HTCAPTION; // Over the former Windows 11 offers its layouts.
	}

	HWND m_Window;
	const WindowFrame& m_Frame;
	std::function<void()> m_GoOn;
	WNDPROC m_Below = nullptr;
};

} // namespace

std::unique_ptr<TitleRow> TitleRow::Put(GLFWwindow* window, const WindowFrame& frame, std::function<void()> goOn)
{
	return std::make_unique<SystemTitleRow>(glfwGetWin32Window(window), frame, std::move(goOn));
}

// With the system's own functions, because GLFW counts a title that is not there any more.
WindowPlace PlaceOf(GLFWwindow* window)
{
	WINDOWPLACEMENT placement{.length = sizeof(WINDOWPLACEMENT)};
	GetWindowPlacement(glfwGetWin32Window(window), &placement);
	const RECT& place = placement.rcNormalPosition;
	const bool wasMaximized = placement.showCmd == SW_SHOWMINIMIZED && (placement.flags & WPF_RESTORETOMAXIMIZED) != 0;
	return {.X = place.left,
		.Y = place.top,
		.Width = place.right - place.left,
		.Height = place.bottom - place.top,
		.IsMaximized = placement.showCmd == SW_SHOWMAXIMIZED || wasMaximized};
}

void ShowAt(GLFWwindow* window, const WindowPlace& place)
{
	const HWND native = glfwGetWin32Window(window);
	WINDOWPLACEMENT placement{.length = sizeof(WINDOWPLACEMENT)};
	GetWindowPlacement(native, &placement);
	RECT& to = placement.rcNormalPosition;
	if (place.Width > 0 && place.Height > 0)
		to = {place.X, place.Y, place.X + place.Width, place.Y + place.Height};
	else
	{
		RECT room{};
		SystemParametersInfoW(SPI_GETWORKAREA, 0, &room, 0);
		const LONG width =
					   std::min<LONG>(MulDiv(s_FirstWidth, int(GetDpiForWindow(native)), 96), room.right - room.left),
				   height =
					   std::min<LONG>(MulDiv(s_FirstHeight, int(GetDpiForWindow(native)), 96), room.bottom - room.top);
		to.left = (room.right - room.left - width) / 2; // From the corner of the room that the taskbar leaves.
		to.top = (room.bottom - room.top - height) / 2;
		to.right = to.left + width;
		to.bottom = to.top + height;
	}
	placement.showCmd = place.IsMaximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
	SetWindowPlacement(native, &placement);
	SetForegroundWindow(native);
	SetFocus(native);
}

void PlaceInMiddle(GLFWwindow* window, vec2 points, const WindowPlace& editor)
{
	const HWND native = glfwGetWin32Window(window);
	const POINT middle{editor.X + editor.Width / 2, editor.Y + editor.Height / 2};
	MONITORINFO screen{.cbSize = sizeof(screen)};
	GetMonitorInfoW(MonitorFromPoint(editor.Width > 0 ? middle : POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &screen);
	const RECT& room = screen.rcWork;
	// First onto that screen, whose dots count.
	SetWindowPos(native, nullptr, room.left, room.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	const float width = float(room.right - room.left), height = float(room.bottom - room.top);
	const float scale = std::min({float(GetDpiForWindow(native)) / 96, width / points.x, height / points.y});
	const ivec2 size(points * scale + 0.5f);
	SetWindowPos(native, nullptr, room.left + (int(width) - size.x) / 2, room.top + (int(height) - size.y) / 2, size.x,
		size.y, SWP_NOZORDER | SWP_NOACTIVATE);
	const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
	DwmSetWindowAttribute(native, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
}

void ShowInFront(GLFWwindow* window)
{
	const HWND native = glfwGetWin32Window(window);
	// Not ShowWindow, which would do as the shortcut says that started the editor: maximized, for instance.
	SetWindowPos(native, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
	SetForegroundWindow(native);
	SetFocus(native);
}

#else

std::unique_ptr<TitleRow> TitleRow::Put(GLFWwindow*, const WindowFrame&, std::function<void()>)
{
	return nullptr;
}

WindowPlace PlaceOf(GLFWwindow* window)
{
	WindowPlace place;
	glfwGetWindowPos(window, &place.X, &place.Y);
	glfwGetWindowSize(window, &place.Width, &place.Height);
	place.IsMaximized = glfwGetWindowAttrib(window, GLFW_MAXIMIZED) == GLFW_TRUE;
	return place;
}

void ShowAt(GLFWwindow* window, const WindowPlace& place)
{
	int x = 0, y = 0, width = 0, height = 0;
	if (GLFWmonitor* screen = glfwGetPrimaryMonitor())
		glfwGetMonitorWorkarea(screen, &x, &y, &width, &height);
	if (place.Width > 0 && place.Height > 0)
	{
		glfwSetWindowSize(window, place.Width, place.Height);
		glfwSetWindowPos(window, place.X, place.Y);
	}
	else if (width > 0 && height > 0)
	{
		const int firstWidth = std::min(s_FirstWidth, width), firstHeight = std::min(s_FirstHeight, height);
		glfwSetWindowSize(window, firstWidth, firstHeight);
		glfwSetWindowPos(window, x + (width - firstWidth) / 2, y + (height - firstHeight) / 2);
	}
	if (place.IsMaximized)
		glfwMaximizeWindow(window);
	glfwShowWindow(window);
}

void PlaceInMiddle(GLFWwindow* window, vec2 points, const WindowPlace&)
{
	int x = 0, y = 0, width = 0, height = 0;
	if (GLFWmonitor* screen = glfwGetPrimaryMonitor())
		glfwGetMonitorWorkarea(screen, &x, &y, &width, &height);
	if (width <= 0 || height <= 0)
		return;
	const ivec2 size(points * std::min({1.0f, float(width) / points.x, float(height) / points.y}));
	glfwSetWindowSize(window, size.x, size.y);
	glfwSetWindowPos(window, x + (width - size.x) / 2, y + (height - size.y) / 2);
}

void ShowInFront(GLFWwindow* window)
{
	glfwShowWindow(window);
}

#endif

} // namespace Engine::Editor::Ui
