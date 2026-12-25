#include "Editor/Program.h"

#include "Editor/Automation/AutomationServer.h"
#include "Editor/Automation/McpServer.h"
#include "Editor/Desktop.h"
#include "Editor/Session.h"
#include "Editor/Window/EditorWindow.h"
#include "Editor/Window/Start/Fulfil.h"
#include "Editor/Window/Start/ProjectsWindow.h"
#include "Editor/Window/Start/SplashScreen.h"
#include "Editor/Window/Start/WarmUp.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Product.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Platform/Folders.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <future>
#include <optional>
#include <thread>
#include <utility>

namespace Engine::Editor
{

namespace
{

constexpr const char* s_Help =
	"usage: editor [--headless | --mcp [--attach]] [--project <folder>]\n"
	"              [--plugins <folder>] [--port <number>]\n"
	"\n"
	"Opens the editor's window. Other programs can use it at the same time (--mcp --attach).\n"
	"\n"
	"  --headless          runs without a window; other programs use it through JSON-RPC.\n"
	"                      Its first line of output says where, and which token to give\n"
	"  --mcp               the same, and is an MCP server on its standard input and output\n"
	"  --mcp --attach      an MCP server for the editor that is running already\n"
	"  --project <folder>  opens a project\n"
	"  --plugins <folder>  looks for plugins there as well. May be given more than once\n"
	"  --port <number>     listens on this port instead of any that is free\n"
	"  --sound             plays sounds aloud without a window too. Otherwise it is silent\n"
	"  --hidden            the window is made, but never shown. For tests\n"
	"  --version           says which version this is\n";

// What the editor does again and again, with a window and without one: answers others and keeps the game going.
class Routine
{
public:
	Routine(Session& session, AutomationServer& server)
		: m_Session(session),
		  m_Server(server)
	{
	}

	// Waits so long at most for somebody who asks something, and returns whether somebody did.
	bool Do(double mostSeconds)
	{
		const bool wasRunning = IsRunning();
		const bool wasAsked = m_Server.Poll(std::chrono::milliseconds(static_cast<int>(std::ceil(mostSeconds * 1000))));
		const Clock::time_point now = Clock::now();
		// The time before it was started or resumed is not the game's.
		if (wasRunning)
			m_Session.Advance(std::chrono::duration<double>(now - m_Last).count());
		m_Last = now;
		m_Session.Poll();
		return wasAsked;
	}
	bool IsRunning() const { return m_Session.Game() && !m_Session.IsPaused(); }

private:
	using Clock = std::chrono::steady_clock;

	Session& m_Session;
	AutomationServer& m_Server;
	Clock::time_point m_Last = Clock::now();
};

// Until somebody has it quit.
void RunLoop(Session& session, AutomationServer& server)
{
	Routine routine(session, server);
	while (!session.WantsToQuit())
	{
		const double most = session.Plugins().HasTasks() ? 0.05 : 1.0;
		routine.Do(routine.IsRunning() ? std::clamp(session.Game()->SecondsToNextStep(), 0.0, 0.1) : most);
	}
}

int Fail(const Error& error)
{
	std::fprintf(stderr, "%s\n", error.Describe().c_str());
	return 1;
}

// The splash screen for as long as something is loaded, whoever has it loaded.
class LoadingScreen
{
public:
	LoadingScreen(Session& session, bool isVisible)
		: m_Session(session),
		  m_IsVisible(isVisible)
	{
		session.FollowLoading([this](const LoadProgress& progress) { Follow(progress); });
	}
	~LoadingScreen() { m_Session.FollowLoading({}); }
	LoadingScreen(const LoadingScreen&) = delete;
	LoadingScreen& operator=(const LoadingScreen&) = delete;

	void Follow(const LoadProgress& progress)
	{
		if (!m_IsLoading)
			m_Splash.reset(); // One that is about to go tells of what was loaded before.
		if (m_Splash)
			m_Splash->Follow(progress);
		else
		{
			m_Splash = Ui::SplashScreen::Open(
				ProgramFolder() / "Resources/Start", m_Session.UserPreferences().Window, progress, m_IsVisible);
			if (m_Splash && m_IsInFront)
				m_Splash->KeepInFront();
		}
		m_IsLoading = progress.Step != LoadStep::Ready;
		m_Rounds = 0;
		if (WhenShown)
			WhenShown();
	}
	void Drop() // At once, because something else is to be seen.
	{
		m_Splash.reset();
		m_IsLoading = false;
	}
	void Finish() // Nothing more is loaded for now. It shows the rest and goes by itself.
	{
		if (m_IsLoading)
			Follow({.Step = LoadStep::Ready});
		m_IsInFront = false; // The next one has a window of its own to come up with.
	}
	void KeepInFront() // Of the editor's window, from now on.
	{
		m_IsInFront = true;
		if (m_Splash)
			m_Splash->KeepInFront();
	}
	// To be called before each picture of the editor: it goes when one has been drawn. Returns whether it waits for
	// that.
	bool WaitForPicture()
	{
		if (m_IsLoading && ++m_Rounds > 1)
			Follow({.Step = LoadStep::Ready});
		else if (m_Splash && m_Splash->IsOver())
			m_Splash.reset();
		return m_IsLoading;
	}

	std::function<void()> WhenShown;

private:
	Session& m_Session;
	std::unique_ptr<Ui::SplashScreen> m_Splash;
	bool m_IsVisible;
	bool m_IsInFront = false;
	bool m_IsLoading = false;
	int m_Rounds = 0;
};

// The projects menu, until there is something for the editor's window to show. Returns how much of it could not be
// read, or nothing if the program is to end.
Result<std::optional<size_t>> ChooseProject(Session& session, LoadingScreen& loading, const std::function<bool()>& work,
	const std::string& problem, bool isVisible)
{
	const Result<std::unique_ptr<Ui::ProjectsWindow>> opened = Ui::ProjectsWindow::Open(session, isVisible);
	if (!opened)
		return opened.GetError();
	Ui::ProjectsWindow& menu = **opened;
	menu.Contents().Say(problem);
	// The first time it comes up behind the splash screen. What went wrong is to be read at once.
	bool isBehind = problem.empty();
	if (isBehind)
		loading.KeepInFront();
	while (true)
	{
		const Ui::ProjectWish wish = menu.Run(
			[&]
			{
				work();
				// Another program may have begun without waiting for the user.
				return !session.WantsToQuit() && !session.Project() && !session.IsModified() &&
					   session.ScenePath().empty();
			},
			[&]
			{
				if (std::exchange(isBehind, false))
					loading.Finish();
				else
					loading.Drop();
			});
		if (session.WantsToQuit() || wish.What == Ui::ProjectWish::Kind::Close)
			return std::optional<size_t>();
		if (wish.What == Ui::ProjectWish::Kind::None)
			return std::optional<size_t>(0);
		loading.WhenShown = [&] { menu.Hide(); };
		const Result<size_t> done = Ui::Fulfil(session, wish);
		loading.WhenShown = {};
		if (done)
			return std::optional<size_t>(*done);
		menu.Contents().Say(done.GetError().Describe());
	}
}

int RunWindow(const ProgramOptions& options, Session& session)
{
	if (!options.IsHidden)
		LeaveOwnConsole();
	if (!options.IsHidden || options.PlaysSound)
		session.Sounds().MayBeHeard();
	session.LoadPreferencesFrom(UserFolder() / "Editor.json");
	LoadingScreen loading(session, !options.IsHidden);
	const auto fail = [&](const Error& error)
	{
		loading.Drop();
		if (!options.IsHidden)
			TellInFront(ProductName, std::format("The editor cannot start.\n\n{}", error.Describe()));
		return Fail(error);
	};
	loading.Follow({.Step = LoadStep::Graphics});
	if (const Result<void> allowed = Ui::AllowWindows(session); !allowed)
		return fail(allowed.GetError());
	if (const Result<void> ready = Ui::WarmUp(session, [&](const LoadProgress& progress) { loading.Follow(progress); });
		!ready)
		return fail(ready.GetError());

	const Result<std::unique_ptr<AutomationServer>> server = AutomationServer::Start(session, options.Port);
	if (!server)
		return fail(server.GetError());
	const Result<std::unique_ptr<RunningEditor>> announced = RunningEditor::Announce(**server);
	if (!announced)
		Log::Warning("Automation", "Others will not find this editor. {}", announced.GetError().Describe());
	Routine routine(session, **server);
	const auto work = [&]
	{
		// Who asks one thing often asks the next at once, and is not to wait for the screen each time.
		const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(8);
		const bool wasAsked = routine.Do(0);
		for (bool goesOn = wasAsked; goesOn && !session.WantsToQuit() && std::chrono::steady_clock::now() < end;)
			goesOn = routine.Do(0.002);
		return wasAsked;
	};

	size_t problems = 0;
	std::string problem;
	if (!options.Project.empty())
	{
		const Result<std::vector<Error>> opened = session.OpenProject(PathFromUtf8(options.Project));
		if (opened)
			problems = opened->size();
		else
			problem = opened.GetError().Describe();
	}
	if (!session.Project())
	{
		const Result<std::optional<size_t>> chosen = ChooseProject(session, loading, work, problem, !options.IsHidden);
		if (!chosen)
			return fail(chosen.GetError());
		if (!*chosen)
			return 0;
		problems = **chosen;
	}

	const Result<std::unique_ptr<Ui::EditorWindow>> window = Ui::EditorWindow::Open(session, !options.IsHidden);
	if (!window)
		return fail(window.GetError());
	(*window)->Contents().BeginWith(problems);
	loading.KeepInFront();
	(*window)->Run(
		[&]
		{
			const bool wasAsked = work();
			return loading.WaitForPicture() || wasAsked;
		});
	return 0;
}

int RunEditor(const ProgramOptions& options)
{
	ComponentRegistry components;
	AddEngineComponents(components);
	PluginFolders plugins{.Places = {}, .User = UserFolder()};
	for (const std::string& folder : options.Plugins)
		plugins.Places.push_back(std::filesystem::absolute(PathFromUtf8(folder)));
	plugins.Places.push_back(plugins.User / s_PluginsFolder);
	Session session(components, MakeEngineSystems(), std::move(plugins));
	if (options.Mode == ProgramMode::Window)
		return RunWindow(options, session);
	if (options.PlaysSound)
		session.Sounds().MayBeHeard();
	if (!options.Project.empty())
	{
		const Result<std::vector<Error>> opened = session.OpenProject(PathFromUtf8(options.Project));
		if (!opened)
			return Fail(opened.GetError());
	}
	const Result<std::unique_ptr<AutomationServer>> server = AutomationServer::Start(session, options.Port);
	if (!server)
		return Fail(server.GetError());
	const Result<std::unique_ptr<RunningEditor>> announced = RunningEditor::Announce(**server);
	if (!announced)
		Log::Warning("Automation", "Others will not find this editor. {}", announced.GetError().Describe());

	if (options.Mode == ProgramMode::Headless)
	{
		const Json where = Json::MakeObject(
			{{"Url", std::format("http://127.0.0.1:{}/rpc", (*server)->Port())}, {"Token", (*server)->Token()}});
		std::printf("%s\n", WriteJson(where, JsonStyle::Compact).c_str());
		std::fflush(stdout);
		RunLoop(session, **server);
		return 0;
	}

	// The MCP server has a thread of its own, on which it does nothing but ask this one, as any other program would.
	std::packaged_task<void()> task(
		[port = (*server)->Port(), token = (*server)->Token()]
		{
			RpcClient editor(port, token);
			McpServer mcp(
				[&](std::string_view command, const Json& arguments) { return editor.Call(command, arguments); });
			RunMcpServer(mcp);
			if (mcp.IsOver())
				return;
			// Whoever used it is gone.
			const Result<Json> state = editor.Call("Editor.State");
			if (state && state->Find("Scene")->Find("IsModified")->AsBool())
				Log::Warning("Editor", "Ended by its MCP client with a scene that was not saved");
			static_cast<void>(editor.Call("Editor.Quit", Json::MakeObject({{"DiscardChanges", true}})));
		});
	const std::future<void> ended = task.get_future();
	std::thread(std::move(task)).detach();
	RunLoop(session, **server);
	// When another program had the editor quit, the thread still waits for input that may never come. Otherwise it is
	// only writing its last answer.
	if (ended.wait_for(std::chrono::milliseconds(500)) != std::future_status::ready)
	{
		if (announced)
			(*announced)->Withdraw();
		std::fflush(stdout);
		std::_Exit(0);
	}
	return 0;
}

int RunAttached()
{
	Result<RpcClient> editor = RunningEditor::Find();
	if (!editor)
		return Fail(editor.GetError());
	McpServer mcp([&](std::string_view command, const Json& arguments) { return editor->Call(command, arguments); });
	RunMcpServer(mcp);
	return 0;
}

} // namespace

Result<ProgramOptions> ReadOptions(const std::vector<std::string>& arguments)
{
	ProgramOptions options;
	bool isHeadless = false, isMcp = false, isAttached = false;
	for (size_t i = 0; i < arguments.size(); i++)
	{
		const std::string& argument = arguments[i];
		if (argument == "--help")
			return ProgramOptions{.Mode = ProgramMode::Help};
		if (argument == "--version")
			return ProgramOptions{.Mode = ProgramMode::Version};
		if (argument == "--headless")
			isHeadless = true;
		else if (argument == "--mcp")
			isMcp = true;
		else if (argument == "--attach")
			isAttached = true;
		else if (argument == "--hidden")
			options.IsHidden = true;
		else if (argument == "--sound")
			options.PlaysSound = true;
		else if (argument == "--project" || argument == "--plugins" || argument == "--port")
		{
			if (i + 1 == arguments.size())
				return Error{std::format("{} needs a value after it", argument)};
			const std::string& value = arguments[++i];
			if (argument == "--project")
				options.Project = value;
			else if (argument == "--plugins")
				options.Plugins.push_back(value);
			else if (const auto [stop, error] =
						 std::from_chars(value.data(), value.data() + value.size(), options.Port);
				error != std::errc() || stop != value.data() + value.size())
				return Error{std::format("--port has to be a number from 0 to 65535, not '{}'", value)};
		}
		else
			return Error{std::format("unknown option '{}'. --help lists those there are", argument)};
	}
	if (isAttached && !isMcp)
		return Error{"--attach goes with --mcp only"};
	if (isAttached &&
		(isHeadless || !options.Project.empty() || !options.Plugins.empty() || options.Port != 0 || options.PlaysSound))
		return Error{"--attach uses the editor that is running, so nothing else can be asked for with it"};
	if (options.IsHidden && (isMcp || isHeadless))
		return Error{"--hidden is for the editor's window, and --mcp and --headless open none"};
	options.Mode = isAttached   ? ProgramMode::Attach
				   : isMcp      ? ProgramMode::Mcp
				   : isHeadless ? ProgramMode::Headless
								: ProgramMode::Window;
	return options;
}

int RunProgram(const ProgramOptions& options)
{
	switch (options.Mode)
	{
	case ProgramMode::Help:
		std::fputs(s_Help, stdout);
		return 0;
	case ProgramMode::Version:
		std::printf("%s editor %s\n", ProductFileName, ProductVersion);
		return 0;
	case ProgramMode::Attach:
		return RunAttached();
	case ProgramMode::Headless:
	case ProgramMode::Mcp:
	case ProgramMode::Window:
		return RunEditor(options);
	}
	return 0;
}

} // namespace Engine::Editor
