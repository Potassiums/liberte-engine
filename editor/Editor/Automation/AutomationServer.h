#pragma once
// The door to the editor for other programs on this computer: JSON-RPC in HTTP POST requests to
// http://127.0.0.1:<port>/rpc, each with the header "Authorization: Bearer <token>".
//
// The token is new for every run. Only who can read the user's files or start the editor learns it, so neither
// another user of the computer nor a page in a browser gets in.
#include "Editor/Automation/JsonRpc.h"

#include <filesystem>

namespace Engine::Editor
{

class AutomationServer
{
public:
	// Port 0: any that is free. The session has to outlive it.
	static Result<std::unique_ptr<AutomationServer>> Start(Session& session, uint16_t port = 0);

	uint16_t Port() const { return m_Http.Port(); }
	const std::string& Token() const { return m_Token; }
	// Does what was asked for in the meantime, on the calling thread; if there was nothing, waits so long for it.
	// Returns whether somebody was there.
	bool Poll(std::chrono::milliseconds most);

private:
	AutomationServer(Session& session, HttpServer http);
	HttpResponse Answer(const HttpMessage& request);
	bool IsAllowed(const HttpMessage& request) const;

	Session& m_Session;
	HttpServer m_Http;
	std::string m_Token;
};

// Tells others of the same user that an editor is running and how to reach it, by a file in the user's folder that
// goes away with this object.
class RunningEditor
{
public:
	static Result<std::unique_ptr<RunningEditor>> Announce(const AutomationServer& server);
	~RunningEditor() { Withdraw(); }
	RunningEditor(const RunningEditor&) = delete;
	RunningEditor& operator=(const RunningEditor&) = delete;

	// The one that was started last and answers. Files of those that ended without tidying up are removed.
	static Result<RpcClient> Find();
	void Withdraw(); // What the destructor does as well.

private:
	explicit RunningEditor(std::filesystem::path file)
		: m_File(std::move(file))
	{
	}
	std::filesystem::path m_File;
};

} // namespace Engine::Editor
