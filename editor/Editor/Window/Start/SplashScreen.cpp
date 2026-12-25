#include "Editor/Window/Start/SplashScreen.h"

#include "Editor/Window/Start/SplashMotion.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Product.h"

#ifdef _WIN32
#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
#include <future>
#include <mutex>
#include <thread>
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
// Seconds. When the computer is busy it goes on where it was, and leaves nothing out.
constexpr float s_LongestStep = 0.1f;

// Pictures for a window that can be transparent at each pixel.
class Canvas
{
public:
	explicit Canvas(uvec2 size)
		: m_Size(size)
	{
		BITMAPINFO about{};
		about.bmiHeader = {.biSize = sizeof(about.bmiHeader),
			.biWidth = static_cast<LONG>(size.x),
			.biHeight = -static_cast<LONG>(size.y), // The first row is the upper one.
			.biPlanes = 1,
			.biBitCount = 32,
			.biCompression = BI_RGB};
		m_Context = CreateCompatibleDC(nullptr);
		m_Bitmap = CreateDIBSection(m_Context, &about, DIB_RGB_COLORS, &m_Pixels, nullptr, 0);
		m_Before = SelectObject(m_Context, m_Bitmap);
	}
	~Canvas()
	{
		SelectObject(m_Context, m_Before);
		DeleteObject(m_Bitmap);
		DeleteDC(m_Context);
	}
	Canvas(const Canvas&) = delete;
	Canvas& operator=(const Canvas&) = delete;

	void Show(HWND window, const Image& image)
	{
		if (!m_Pixels || image.Width != m_Size.x || image.Height != m_Size.y)
			return;
		// Windows wants blue first, and each colour as much weaker as it is transparent.
		auto* to = static_cast<uint8_t*>(m_Pixels);
		for (size_t i = 0; i < image.Pixels.size(); i += 4)
		{
			const uint8_t* const from = &image.Pixels[i];
			const uint32_t cover = from[3];
			for (size_t c = 0; c < 3; c++)
				to[i + c] = static_cast<uint8_t>((from[2 - c] * cover + 127) / 255);
			to[i + 3] = from[3];
		}
		SIZE size{static_cast<LONG>(m_Size.x), static_cast<LONG>(m_Size.y)};
		POINT corner{};
		BLENDFUNCTION blend{.BlendOp = AC_SRC_OVER, .SourceConstantAlpha = 255, .AlphaFormat = AC_SRC_ALPHA};
		UpdateLayeredWindow(window, nullptr, nullptr, &size, m_Context, &corner, 0, &blend, ULW_ALPHA);
	}

private:
	uvec2 m_Size;
	HDC m_Context = nullptr;
	HBITMAP m_Bitmap = nullptr;
	HGDIOBJ m_Before = nullptr;
	void* m_Pixels = nullptr;
};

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
		case WM_CLOSE:
			return 0; // It goes when the editor is there.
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
		SetWindowPos(m_Window, nullptr, room.left + (int(width) - int(size.x)) / 2,
			room.top + (int(height) - int(size.y)) / 2, int(size.x), int(size.y), SWP_NOZORDER | SWP_NOACTIVATE);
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
		SplashMotion motion(!isMoving);
		Canvas canvas(SplashPixels(scale));
		SplashMoment last{.Share = -1};
		bool isShown = false;
		auto before = std::chrono::steady_clock::now();
		while (!m_HasToGo && !motion.IsOver())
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
				motion.Follow(m_Progress);
			}
			const auto now = std::chrono::steady_clock::now();
			const float passed = std::min(std::chrono::duration<float>(now - before).count(), s_LongestStep);
			// It begins with the lines: they are read in a moment.
			SplashMoment moment = motion.Move(lights.valid() ? 0 : passed);
			before = now;
			if (isNew || moment != last)
			{
				canvas.Show(m_Window, picture.Draw(moment));
				last = std::move(moment);
			}
			if (m_IsVisible && !isShown)
				// Not ShowWindow, which would do as the shortcut says that started the editor: maximized, for instance.
				SetWindowPos(m_Window, m_IsInFront ? HWND_TOPMOST : HWND_TOP, 0, 0, 0, 0,
					SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
			isShown = true;
			// What moves across the screen does so with every picture that this shows.
			if (last.Gone <= 0 || !m_IsVisible || FAILED(DwmFlush()))
				MsgWaitForMultipleObjects(0, nullptr, FALSE, s_Pause, QS_ALLINPUT);
			for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);)
				DispatchMessageW(&message);
		}
	}

	const std::filesystem::path m_Pictures;
	const WindowPlace m_Editor;
	const bool m_IsVisible;

	std::mutex m_Mutex;
	LoadProgress m_Progress;
	std::atomic<bool> m_HasToGo = false, m_IsInFront = false, m_IsOver = false;
	std::atomic<HWND> m_Window = nullptr;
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
