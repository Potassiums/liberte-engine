#include "Editor/Automation/Http.h"

#include <algorithm>
#include <charconv>
#include <format>

namespace Engine::Editor
{

namespace
{

constexpr size_t s_MostHeadBytes = 16 * 1024;
constexpr size_t s_MostBodyBytes = 64 * 1024 * 1024;

bool AreSameWord(std::string_view a, std::string_view b)
{
	const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
	return std::ranges::equal(a, b, {}, lower, lower);
}

std::string_view Trim(std::string_view text)
{
	const size_t begin = text.find_first_not_of(" \t");
	return begin == std::string_view::npos ? "" : text.substr(begin, text.find_last_not_of(" \t") - begin + 1);
}

std::string_view NameOf(int status)
{
	switch (status)
	{
	case 200:
		return "OK";
	case 204:
		return "No Content";
	case 400:
		return "Bad Request";
	case 401:
		return "Unauthorized";
	case 403:
		return "Forbidden";
	case 404:
		return "Not Found";
	case 405:
		return "Method Not Allowed";
	}
	return "Error";
}

std::string Write(const HttpResponse& response, bool isLast)
{
	return std::format("HTTP/1.1 {} {}\r\nContent-Type: application/json\r\nContent-Length: {}\r\n{}\r\n{}",
		response.Status, NameOf(response.Status), response.Body.size(), isLast ? "Connection: close\r\n" : "",
		response.Body);
}

} // namespace

const std::string* HttpMessage::FindHeader(std::string_view name) const
{
	const auto found =
		std::ranges::find_if(Headers, [&](const auto& header) { return AreSameWord(header.first, name); });
	return found == Headers.end() ? nullptr : &found->second;
}

Result<std::optional<HttpMessage>> TakeHttpMessage(std::string& received)
{
	const size_t end = received.find("\r\n\r\n");
	if (end == std::string::npos ? received.size() > s_MostHeadBytes : end > s_MostHeadBytes)
		return Error{std::format("the head of a message is longer than {} bytes", s_MostHeadBytes)};
	if (end == std::string::npos)
		return std::optional<HttpMessage>();

	HttpMessage message;
	const std::string_view head = std::string_view(received).substr(0, end);
	size_t at = head.find("\r\n");
	message.StartLine = head.substr(0, at);
	while (at != std::string_view::npos)
	{
		const size_t begin = at + 2;
		at = head.find("\r\n", begin);
		const std::string_view line = head.substr(begin, at == std::string_view::npos ? at : at - begin);
		const size_t colon = line.find(':');
		if (colon == 0 || colon == std::string_view::npos)
			return Error{std::format("'{}' is no header: it has to be a name, a colon and a value", line)};
		message.Headers.emplace_back(line.substr(0, colon), Trim(line.substr(colon + 1)));
	}
	if (message.FindHeader("Transfer-Encoding"))
		return Error{"a message has to say its Content-Length; Transfer-Encoding is not understood"};
	size_t length = 0;
	if (const std::string* text = message.FindHeader("Content-Length"))
	{
		const auto [stop, error] = std::from_chars(text->data(), text->data() + text->size(), length);
		if (text->empty() || error != std::errc() || stop != text->data() + text->size() || length > s_MostBodyBytes)
			return Error{
				std::format("Content-Length has to be a number of bytes up to {}, not '{}'", s_MostBodyBytes, *text)};
	}
	const size_t body = end + 4;
	if (received.size() - body < length)
		return std::optional<HttpMessage>();
	message.Body = received.substr(body, length);
	received.erase(0, body + length);
	return std::optional(std::move(message));
}

Result<HttpServer> HttpServer::Listen(uint16_t port)
{
	Result<Socket> listener = Socket::Listen(port);
	if (!listener)
		return listener.GetError();
	HttpServer server;
	server.m_Listener = listener.Take();
	server.m_Port = server.m_Listener.Port();
	return server;
}

bool HttpServer::SendRest(Connection& connection)
{
	std::string_view rest = std::string_view(connection.ToSend).substr(connection.Sent);
	if (!connection.Peer.Send(rest))
		return false;
	connection.Sent = connection.ToSend.size() - rest.size();
	if (!rest.empty())
		return true;
	connection.ToSend.clear();
	connection.Sent = 0;
	return !connection.IsLast;
}

bool HttpServer::Serve(Connection& connection, const Handler& handler)
{
	if (!connection.ToSend.empty())
		return SendRest(connection);
	if (!connection.Peer.Receive(connection.Received))
		return false;
	while (!connection.IsLast)
	{
		const Result<std::optional<HttpMessage>> request = TakeHttpMessage(connection.Received);
		if (request && !*request)
			break;
		if (request)
		{
			const std::string* wish = (*request)->FindHeader("Connection");
			connection.IsLast = wish && AreSameWord(*wish, "close");
			connection.ToSend += Write(handler(**request), connection.IsLast);
			continue;
		}
		connection.IsLast = true;
		connection.ToSend += Write({400, request.GetError().Message}, true);
	}
	return SendRest(connection);
}

bool HttpServer::Poll(std::chrono::milliseconds most, const Handler& handler)
{
	std::vector<Socket::Wish> wishes = {{&m_Listener}};
	for (const Connection& connection : m_Connections)
		wishes.push_back({&connection.Peer, !connection.ToSend.empty()});
	Socket::Wait(wishes, most);

	std::vector<Connection> quiet, active;
	for (size_t i = 0; i < m_Connections.size(); i++)
	{
		if (!wishes[i + 1].IsFulfilled)
			quiet.push_back(std::move(m_Connections[i]));
		else if (Serve(m_Connections[i], handler))
			active.push_back(std::move(m_Connections[i]));
	}
	m_Connections = std::move(quiet);
	std::ranges::move(active, std::back_inserter(m_Connections));
	if (wishes[0].IsFulfilled)
		while (Socket peer = m_Listener.Accept())
		{
			if (m_Connections.size() == s_MostConnections)
				m_Connections.erase(m_Connections.begin());
			m_Connections.push_back({.Peer = std::move(peer)});
		}
	return std::ranges::any_of(wishes, &Socket::Wish::IsFulfilled);
}

Result<HttpResponse> HttpClient::Post(std::string_view path, std::string_view token, std::string_view body)
{
	const std::string request =
		std::format("POST {} HTTP/1.1\r\nHost: 127.0.0.1:{}\r\nAuthorization: Bearer {}\r\nContent-Type: "
					"application/json\r\nContent-Length: {}\r\n\r\n{}",
			path, m_Port, token, body.size(), body);
	std::string received;
	// The server may have closed it since. Found out before anything is sent: nothing is ever asked twice.
	if (m_Socket && !m_Socket.Receive(received))
		m_Socket.Close();
	if (!m_Socket)
	{
		Result<Socket> connected = Socket::Connect(m_Port);
		if (!connected)
			return connected.GetError();
		m_Socket = connected.Take();
	}
	const Error isGone{std::format("the program on port {} ended the connection without an answer", m_Port)};
	std::string_view toSend = request;
	received.clear();
	while (true)
	{
		Socket::Wish wish{&m_Socket, !toSend.empty()};
		Socket::Wait({&wish, 1}, std::chrono::hours(1));
		if (!wish.IsFulfilled)
			continue;
		const bool isThere = toSend.empty() ? m_Socket.Receive(received) : m_Socket.Send(toSend);
		Result<std::optional<HttpMessage>> answer = TakeHttpMessage(received);
		if (!answer)
			return answer.GetError();
		if (!*answer && isThere)
			continue;
		if (!*answer)
		{
			m_Socket.Close();
			return isGone;
		}
		if (!isThere)
			m_Socket.Close();
		HttpResponse response{0, std::move((*answer)->Body)};
		const std::string& line = (*answer)->StartLine; // "HTTP/1.1 200 OK"
		if (line.size() > 12)
			std::from_chars(line.data() + 9, line.data() + 12, response.Status);
		return response;
	}
}

} // namespace Engine::Editor
