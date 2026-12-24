#pragma once
// As much of HTTP/1.1 as is needed to ask an editor on this computer and to be asked: whole messages whose length is
// said beforehand, one after the other on a connection that stays open.
#include "Editor/Automation/Socket.h"

#include <functional>
#include <optional>
#include <vector>

namespace Engine::Editor
{

struct HttpMessage
{
	std::string StartLine; // "POST /rpc HTTP/1.1", "HTTP/1.1 200 OK"
	std::vector<std::pair<std::string, std::string>> Headers;
	std::string Body;

	const std::string* FindHeader(std::string_view name) const; // In any case. Null: it has none.
};

struct HttpResponse
{
	int Status = 200;
	std::string Body = {};
};

// Takes the first message off what was received; empty as long as it is not all there. After an error nothing that
// follows on this connection can be understood.
Result<std::optional<HttpMessage>> TakeHttpMessage(std::string& received);

class HttpServer
{
public:
	using Handler = std::function<HttpResponse(const HttpMessage& request)>;

	static Result<HttpServer> Listen(uint16_t port);
	uint16_t Port() const { return m_Port; }
	// Answers what comes in, on the calling thread. Waits for the first so long, and not at all once it had something
	// to do.
	bool Poll(std::chrono::milliseconds most, const Handler& handler);

private:
	struct Connection
	{
		Socket Peer;
		std::string Received;
		std::string ToSend;
		size_t Sent = 0;
		bool IsLast = false; // Close it when all is sent.
	};
	bool Serve(Connection& connection, const Handler& handler); // False: it is over.
	static bool SendRest(Connection& connection);

	static constexpr size_t s_MostConnections = 64;
	Socket m_Listener;
	uint16_t m_Port = 0;
	std::vector<Connection> m_Connections; // The one that was heard of longest ago first.
};

class HttpClient
{
public:
	explicit HttpClient(uint16_t port)
		: m_Port(port)
	{
	}
	// Waits for the answer, however long it takes.
	Result<HttpResponse> Post(std::string_view path, std::string_view token, std::string_view body);

private:
	uint16_t m_Port;
	Socket m_Socket; // Kept open between two requests.
};

} // namespace Engine::Editor
