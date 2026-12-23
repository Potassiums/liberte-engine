#include "Editor/Automation/AutomationServer.h"

#include "Editor/Session.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Id.h"
#include "Engine/Core/Log.h"
#include "Engine/Platform/Folders.h"

#include <algorithm>
#include <format>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace Engine::Editor
{

Result<std::unique_ptr<AutomationServer>> AutomationServer::Start(Session& session, uint16_t port)
{
	Result<HttpServer> http = HttpServer::Listen(port);
	if (!http)
		return http.GetError();
	std::unique_ptr<AutomationServer> server(new AutomationServer(session, http.Take()));
	Log::Info("Automation", "Listening on http://127.0.0.1:{}/rpc", server->Port());
	return server;
}

AutomationServer::AutomationServer(Session& session, HttpServer http)
	: m_Session(session),
	  m_Http(std::move(http)),
	  m_Token(IdToText(RandomBits()) + IdToText(RandomBits()))
{
}

void AutomationServer::Poll(std::chrono::milliseconds most)
{
	m_Http.Poll(most, [this](const HttpMessage& request) { return Answer(request); });
}

bool AutomationServer::IsAllowed(const HttpMessage& request) const
{
	const std::string* given = request.FindHeader("Authorization");
	const std::string wanted = "Bearer " + m_Token;
	if (!given || given->size() != wanted.size())
		return false;
	// All of it is always compared, so that the time it takes gives nothing away.
	unsigned difference = 0;
	for (size_t i = 0; i < wanted.size(); i++)
		difference |= static_cast<unsigned char>((*given)[i]) ^ static_cast<unsigned char>(wanted[i]);
	return difference == 0;
}

HttpResponse AutomationServer::Answer(const HttpMessage& request)
{
	// A browser says which page asks (Origin), and a page that had its own name point to this computer is given away
	// by Host. No page has any business here, whatever else it knows.
	const std::string* host = request.FindHeader("Host");
	const bool isLocal =
		host && (*host == std::format("127.0.0.1:{}", Port()) || *host == std::format("localhost:{}", Port()));
	if (request.FindHeader("Origin") || !isLocal)
		return {403, "only programs on this computer may ask, no pages of a browser"};
	if (!IsAllowed(request))
		return {401, "the header \"Authorization: Bearer <token>\" with the token of this session is needed"};
	const size_t methodEnd = request.StartLine.find(' ');
	const std::string_view target =
		std::string_view(request.StartLine).substr(std::min(methodEnd, request.StartLine.size()));
	if (!target.starts_with(" /rpc "))
		return {404, "there is only /rpc"};
	if (request.StartLine.substr(0, methodEnd) != "POST")
		return {405, "JSON-RPC requests are sent with POST"};
	std::string answer = AnswerJsonRpc(m_Session, request.Body);
	return answer.empty() ? HttpResponse{204} : HttpResponse{200, std::move(answer)};
}

// --- running editors ---

static std::filesystem::path RunningFolder()
{
	return UserFolder() / "Running";
}

Result<std::unique_ptr<RunningEditor>> RunningEditor::Announce(const AutomationServer& server)
{
	const std::filesystem::path folder = RunningFolder();
	std::error_code code;
	std::filesystem::create_directories(folder, code);
	// On Windows the user's folder is closed to others as it is.
	std::filesystem::permissions(folder, std::filesystem::perms::owner_all, code);
#ifdef _WIN32
	const int process = _getpid();
#else
	const int process = getpid();
#endif
	std::filesystem::path file = folder / std::format("{}.json", process);
	const Json content = Json::MakeObject({{"Port", server.Port()}, {"Token", server.Token()}, {"Process", process}});
	if (const Result<void> good = WriteJsonFile(file, content); !good)
		return good.GetError();
	return std::unique_ptr<RunningEditor>(new RunningEditor(std::move(file)));
}

void RunningEditor::Withdraw()
{
	std::error_code ignored;
	std::filesystem::remove(m_File, ignored);
}

Result<RpcClient> RunningEditor::Find()
{
	std::vector<std::filesystem::directory_entry> files;
	std::error_code code;
	for (const auto& file : std::filesystem::directory_iterator(RunningFolder(), code))
		if (file.path().extension() == ".json")
			files.push_back(file);
	std::ranges::sort(files, std::ranges::greater(), [&](const auto& file) { return file.last_write_time(code); });
	for (const auto& file : files)
	{
		const Result<Json> content = ReadJsonFile(file.path());
		const Json* port = content ? content->Find("Port") : nullptr;
		const Json* token = content ? content->Find("Token") : nullptr;
		if (!port || !port->IsInteger() || !token || !token->IsString())
			continue;
		const uint16_t number = static_cast<uint16_t>(port->AsInteger());
		if (!Socket::Connect(number))
		{
			std::filesystem::remove(file.path(), code);
			continue;
		}
		RpcClient client(number, token->AsString());
		if (client.Call("Editor.State"))
			return client;
	}
	return Error{"no editor is running"};
}

} // namespace Engine::Editor
