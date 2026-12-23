#pragma once
// JSON-RPC 2.0. Every command of the editor is a method of the same name, its arguments are the parameters, by name.
#include "Editor/Automation/Http.h"
#include "Engine/Core/Json.h"

namespace Engine::Editor
{

class Session;

namespace RpcCode
{
inline constexpr int NoJson = -32700;
inline constexpr int NoRequest = -32600;
inline constexpr int UnknownMethod = -32601;
inline constexpr int WrongArguments = -32602;
inline constexpr int Failed = 1; // The command was understood, but could not be done.
} // namespace RpcCode

Json MakeRpcAnswer(const Json& id, Json result);
Json MakeRpcError(const Json& id, int code, std::string_view message, Json data = {});

// Runs what a message asks for: a request, a notification or a list of them. Empty: there is nothing to answer.
std::string AnswerJsonRpc(Session& session, std::string_view message);

// Asks an editor that is running on this computer.
class RpcClient
{
public:
	RpcClient(uint16_t port, std::string token)
		: m_Http(port),
		  m_Token(std::move(token))
	{
	}
	Result<Json> Call(std::string_view method, const Json& arguments = Json::MakeObject());

private:
	HttpClient m_Http;
	std::string m_Token;
	int m_LastId = 0;
};

} // namespace Engine::Editor
