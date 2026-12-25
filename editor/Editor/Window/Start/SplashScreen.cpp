#include "Editor/Window/Start/SplashScreen.h"

#include "Editor/Window/Start/SplashMotion.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Product.h"

#ifdef _WIN32
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <future>
#include <mutex>
#include <thread>
#include <utility>
// clang-format off
#include <windows.h>
#include <dwmapi.h>
// clang-format on
#endif

namespace Engine::Editor::Ui
{

#ifdef _WIN32

namespace
{

constexpr const wchar_t* s_ClassName = L"EditorSplashScreen";
constexpr WORD s_Arrow = 32512; // IDC_ARROW, which exists for narrow text only here.
constexpr UINT s_ToFront = WM_APP + 1;
constexpr DWORD s_Pause = 15; // Milliseconds between two pictures, besides what drawing them takes.
constexpr float s_LongestStep =
	0.1f; // Seconds. When the computer is busy it goes on where it was, and leaves nothing out.
constexpr LPARAM s_WasDown = 1 << 30; // Of a key that has been held since before.

class SystemSplashScreen final : public SplashScreen
{
public:
	SystemSplashScreen(std::filesystem::path pictures, const WindowPlace& editor, LoadProgress begin, bool isVisible)
		: m_Pictures(std::move(pictures)),
		  m_Editor(editor),
		  m_IsVisible(isVisible),
		  m_Progress(std::move(begin)),
		  m_Thread([this] { Run(); })
	{
	}
	~SystemSplashScreen() override
	{
		m_HasToGo = true;
		m_Thread.join();
	}

	void Follow(const LoadProgress& progress) override
	{
		const std::scoped_lock lock(m_Mutex);
		m_Progress = progress;
	}
	void KeepInFront() override
	{
		m_IsInFront = true;
		// Waits for it, but not for ever: the editor's window must not come up before.
		if (const HWND window = m_Window)
			SendMessageTimeoutW(window, s_ToFront, 0, 0, SMTO_NORMAL, 200, nullptr);
	}
	bool IsOver() const override { return m_IsOver; }

private:
	static LRESULT CALLBACK Receive(HWND window, UINT message, WPARAM wide, LPARAM longer)
	{
		if (message == WM_NCCREATE)
			SetWindowLongPtrW(window, GWLP_USERDATA,
				reinterpret_cast<LONG_PTR>(reinterpret_cast<const CREATESTRUCTW*>(longer)->lpCreateParams));
		auto* self = reinterpret_cast<SystemSplashScreen*>(GetWindowLongPtrW(window, GWLP_USERDATA));
		switch (message)
		{
		case WM_PAINT:
		{
			PAINTSTRUCT paint;
			self->Show(BeginPaint(window, &paint));
			EndPaint(window, &paint);
			return 0;
		}
		case WM_ERASEBKGND:
			return 1; // The picture covers all of it.
		case WM_CLOSE:
			return 0; // It goes when the editor is there.
		case WM_LBUTTONDOWN:
		case WM_RBUTTONDOWN:
		case WM_MBUTTONDOWN:
			self->m_Motion.Skip();
			return 0;
		case WM_KEYDOWN:
			if (!(longer & s_WasDown)) // It may be the one that started the editor.
				self->m_Motion.Skip();
			return 0;
		case s_ToFront:
			self->BringToFront();
			return 0;
		default:
			return DefWindowProcW(window, message, wide, longer);
		}
	}

	void BringToFront() const
	{
		if (m_IsVisible)
			SetWindowPos(m_Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	}

	// So that no key gets through to the window behind, which cannot be seen yet. Once only: whoever clicks on that one
	// wants to use it.
	void TakeKeyboard()
	{
		const HWND front = GetForegroundWindow();
		DWORD program = 0;
		GetWindowThreadProcessId(front, &program);
		if (!m_IsVisible || !m_IsInFront || m_Behind || front == m_Window || program != GetCurrentProcessId())
			return;
		m_Behind = front;
		SetForegroundWindow(m_Window);
	}
	void GiveKeyboardBack() const
	{
		if (m_Behind && GetForegroundWindow() == m_Window)
			SetForegroundWindow(m_Behind);
	}

	void MoveTo(const SplashPlace& place, float scale) const
	{
		SetLayeredWindowAttributes(m_Window, 0, static_cast<BYTE>(std::lround(place.Opacity * 255)), LWA_ALPHA);
		SetWindowPos(m_Window, nullptr, m_Left, m_Top + int(std::lround(place.Down * scale)), 0, 0,
			SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	}

	void Show(HDC into) const
	{
		if (!m_Shown)
			return;
		BITMAPV4HEADER header{.bV4Size = sizeof(header)};
		header.bV4Width = static_cast<LONG>(m_Shown->Width);
		header.bV4Height = -static_cast<LONG>(m_Shown->Height); // The first row is the upper one.
		header.bV4Planes = 1;
		header.bV4BitCount = 32;
		header.bV4V4Compression = BI_BITFIELDS;
		header.bV4RedMask = 0x000000FF;
		header.bV4GreenMask = 0x0000FF00;
		header.bV4BlueMask = 0x00FF0000;
		SetDIBitsToDevice(into, 0, 0, m_Shown->Width, m_Shown->Height, 0, 0, 0, m_Shown->Height, m_Shown->Pixels.data(),
			reinterpret_cast<const BITMAPINFO*>(&header), DIB_RGB_COLORS);
	}

	// Makes the window in the middle of its screen. Returns how many pixels a point has there.
	float MakeWindow()
	{
		const POINT middle{m_Editor.X + m_Editor.Width / 2, m_Editor.Y + m_Editor.Height / 2};
		MONITORINFO screen{.cbSize = sizeof(screen)};
		GetMonitorInfoW(MonitorFromPoint(m_Editor.Width > 0 ? middle : POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &screen);
		const RECT& room = screen.rcWork;
		const HINSTANCE program = GetModuleHandleW(nullptr);
		const WNDCLASSW type{.lpfnWndProc = &SystemSplashScreen::Receive,
			.hInstance = program,
			.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(s_Arrow)),
			.lpszClassName = s_ClassName};
		RegisterClassW(&type); // It may be there from the last time.
		// No button in the taskbar: the editor's window gets one soon enough.
		m_Window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_LAYERED, s_ClassName, L"", WS_POPUP, room.left, room.top, 1,
			1, nullptr, nullptr, program, this);
		if (!m_Window)
			return 0;
		const float width = float(room.right - room.left), height = float(room.bottom - room.top);
		const float scale = std::min(
			{float(GetDpiForWindow(m_Window)) / 96, width / float(s_SplashSize.x), height / float(s_SplashSize.y)});
		const uvec2 size = SplashPixels(scale);
		m_Left = room.left + (int(width) - int(size.x)) / 2;
		m_Top = room.top + (int(height) - int(size.y)) / 2;
		SetWindowPos(m_Window, nullptr, m_Left, m_Top, int(size.x), int(size.y), SWP_NOZORDER | SWP_NOACTIVATE);
		const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
		DwmSetWindowAttribute(m_Window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
		return scale;
	}

	void Run()
	{
		// The program's own awareness is set when its first window is made, which is later than this one.
		SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
		if (const float scale = MakeWindow(); scale > 0)
		{
			Play(scale);
			const HWND window = m_Window.exchange(nullptr);
			DestroyWindow(window);
		}
		m_IsOver = true;
	}

	void Play(float scale)
	{
		// Reading is most of the work, and whoever has it go waits for it.
		if (m_HasToGo)
			return;
		Result<SplashLayers> ground = LoadSplashGround(m_Pictures, scale);
		if (!ground)
		{
			Log::Warning("Editor", "There is no splash screen. {}", ground.GetError().Describe());
			return;
		}
		if (m_HasToGo)
			return;
		SplashPicture picture(ground.Take(), std::format("Version {}", ProductVersion));
		// The artwork is seen at once, and the lines as soon as they are read.
		std::future<Result<SplashLayers>> lights =
			std::async(std::launch::async, [&] { return LoadSplashLights(m_Pictures, scale); });

		BOOL isMoving = TRUE;
		SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &isMoving, 0);
		m_Motion = SplashMotion(!isMoving);
		MoveTo({}, scale);
		SplashMoment last{.Share = -1};
		bool isShown = false, wasLeaving = false;
		auto before = std::chrono::steady_clock::now();
		while (!m_HasToGo && !m_Motion.IsOver())
		{
			bool isNew = false;
			if (lights.valid() && lights.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
			{
				if (Result<SplashLayers> layers = lights.get())
					picture.Add(layers.Take());
				else
					Log::Warning("Editor", "The splash screen lacks something. {}", layers.GetError().Describe());
				isNew = true;
			}
			{
				const std::scoped_lock lock(m_Mutex);
				m_Motion.Follow(m_Progress);
			}
			const auto now = std::chrono::steady_clock::now();
			const float passed = std::min(std::chrono::duration<float>(now - before).count(), s_LongestStep);
			SplashMoment moment =
				m_Motion.Move(lights.valid() ? 0 : passed); // Without the lines it would miss their beginning.
			before = now;
			if (isNew || moment != last)
			{
				m_Shown = &picture.Draw(moment);
				last = std::move(moment);
				const HDC into = GetDC(m_Window);
				Show(into);
				ReleaseDC(m_Window, into);
			}
			if (m_IsVisible && !isShown)
				// Not ShowWindow, which would do as the shortcut says that started the editor: maximized, for instance.
				SetWindowPos(m_Window, m_IsInFront ? HWND_TOPMOST : HWND_TOP, 0, 0, 0, 0,
					SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
			isShown = true;
			if (m_Motion.IsLeaving())
			{
				if (!std::exchange(wasLeaving, true))
					GiveKeyboardBack();
				MoveTo(m_Motion.Place(), scale);
			}
			else
				TakeKeyboard();
			// What moves across the screen does so with every picture that this shows.
			if (!wasLeaving || !m_IsVisible || FAILED(DwmFlush()))
				MsgWaitForMultipleObjects(0, nullptr, FALSE, s_Pause, QS_ALLINPUT);
			for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);)
				DispatchMessageW(&message);
		}
		m_Shown = nullptr;
	}

	const std::filesystem::path m_Pictures;
	const WindowPlace m_Editor;
	const bool m_IsVisible;

	std::mutex m_Mutex;
	LoadProgress m_Progress;
	std::atomic<bool> m_HasToGo = false, m_IsInFront = false, m_IsOver = false;
	std::atomic<HWND> m_Window = nullptr;
	// Used by the thread alone.
	const Image* m_Shown = nullptr;
	SplashMotion m_Motion;
	int m_Left = 0, m_Top = 0;
	HWND m_Behind = nullptr;

	std::thread m_Thread; // The last one, because it uses all the others.
};

} // namespace

std::unique_ptr<SplashScreen> SplashScreen::Open(
	const std::filesystem::path& pictures, const WindowPlace& editor, const LoadProgress& begin, bool isVisible)
{
	return std::make_unique<SystemSplashScreen>(pictures, editor, begin, isVisible);
}

#else

std::unique_ptr<SplashScreen> SplashScreen::Open(
	const std::filesystem::path&, const WindowPlace&, const LoadProgress&, bool)
{
	return nullptr;
}

#endif

} // namespace Engine::Editor::Ui
