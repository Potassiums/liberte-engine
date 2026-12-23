#include "Editor/Program.h"

#include "Editor/Automation/AutomationServer.h"
#include "Editor/Automation/McpServer.h"
#include "Editor/Session.h"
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
#include <thread>

namespace Engine::Editor
{

namespace
{

constexpr const char* s_Help = "usage: editor --headless | --mcp [--attach] [--project <folder>] [--plugins <folder>]\n"
							   "              [--port <number>]\n"
							   "\n"
							   "  --headless          runs without a window; other programs use it through JSON-RPC.\n"
							   "                      Its first line of output says where, and which token to give\n"
							   "  --mcp               the same, and is an MCP server on its standard input and output\n"
							   "  --mcp --attach      an MCP server for the editor that is running already\n"
							   "  --project <folder>  opens a project\n"
							   "  --plugins <folder>  looks for plugins there as well. May be given more than once\n"
							   "  --port <number>     listens on this port instead of any that is free\n"
							   "  --version           says which version this is\n"
							   "\n"
							   "The editor's window does not exist yet (docs/STATUS.md).\n";

using Clock = std::chrono::steady_clock;

// Until somebody has it quit.
void RunLoop(Session& session, AutomationServer& server)
{
	Clock::time_point last = Clock::now();
	while (!session.WantsToQuit())
	{
		const bool wasRunning = session.Game() && !session.IsPaused();
		const double most = session.Plugins().HasTasks() ? 0.05 : 1.0;
		const double seconds = wasRunning ? std::clamp(session.Game()->SecondsToNextStep(), 0.0, 0.1) : most;
		server.Poll(std::chrono::milliseconds(static_cast<int>(std::ceil(seconds * 1000))));
		const Clock::time_point now = Clock::now();
		// The time before it was started or resumed is not the game's.
		if (wasRunning)
			session.Advance(std::chrono::duration<double>(now - last).count());
		last = now;
		session.Poll();
	}
}

int Fail(const Error& error)
{
	std::fprintf(stderr, "%s\n", error.Describe().c_str());
	return 1;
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
	if (isAttached && (isHeadless || !options.Project.empty() || !options.Plugins.empty() || options.Port != 0))
		return Error{"--attach uses the editor that is running, so nothing else can be asked for with it"};
	if (isMcp || isHeadless)
		options.Mode = isAttached ? ProgramMode::Attach : isMcp ? ProgramMode::Mcp : ProgramMode::Headless;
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
		return RunEditor(options);
	}
	return 0;
}

} // namespace Engine::Editor
