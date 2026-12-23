#pragma once
// The Model Context Protocol, by which agents such as Claude use other programs: every command of the editor is a tool.
// It sits on top of the JSON-RPC interface and can do nothing that is not in there.
//
// Two kinds of it are spoken: that of 2026-07-28, in which every request says all that is needed to answer it, and the
// ones before, which begin with a handshake. https://modelcontextprotocol.io
#include "Engine/Core/Json.h"

#include <functional>
#include <map>

namespace Engine::Editor
{

class McpServer
{
public:
	// Has the editor run a command.
	using Ask = std::function<Result<Json>(std::string_view command, const Json& arguments)>;
	explicit McpServer(Ask ask)
		: m_Ask(std::move(ask))
	{
	}

	// The answer to a message as one line, without the line's end. Empty: there is nothing to answer.
	std::string Answer(std::string_view message);
	// To be sent after the answer: that there are other tools now, because plugins came or went. Mostly empty.
	std::string TakeNotice();
	// The editor was told to quit, so there is nothing left to ask.
	bool IsOver() const { return m_IsOver; }

private:
	Json AnswerRequest(const Json& id, const std::string& method, const Json& parameters);
	Result<Json> ListTools();
	Json CallTool(const Json& id, const Json& parameters);

	Ask m_Ask;
	std::map<std::string, std::string> m_Commands; // By the name of their tool.
	int64_t m_Revision = 0;                        // Of that list.
	int64_t m_ToldRevision = 0;                    // Of the one that the client has. 0: it has none.
	bool m_HasShakenHands = false;                 // Only such a client can be told something without asking.
	bool m_IsOver = false;
};

// Reads messages from the standard input and answers on the standard output, until the input ends or the editor does.
void RunMcpServer(McpServer& server);

} // namespace Engine::Editor
