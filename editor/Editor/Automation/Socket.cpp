#include "Editor/Automation/Socket.h"

#include <algorithm>
#include <format>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>

#include <mstcpip.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace Engine::Editor
{

namespace
{

#ifdef _WIN32
using Native = SOCKET;
int LastError()
{
	return WSAGetLastError();
}
bool WouldWait(int error)
{
	return error == WSAEWOULDBLOCK;
}
void CloseNative(Native handle)
{
	closesocket(handle);
}
// It is not waited for, and not handed on to programs started from here, which would keep it open.
bool Prepare(Native handle)
{
	u_long yes = 1;
	return ioctlsocket(handle, FIONBIO, &yes) == 0 &&
		   SetHandleInformation(reinterpret_cast<HANDLE>(handle), HANDLE_FLAG_INHERIT, 0);
}
// Windows asks a port nobody listens on again and again for two seconds, as if the question had been lost on its way.
void AskOnlyOnce(Native handle)
{
	TCP_INITIAL_RTO_PARAMETERS once{TCP_INITIAL_RTO_NO_SYN_RETRANSMISSIONS, TCP_INITIAL_RTO_NO_SYN_RETRANSMISSIONS};
	DWORD size = 0;
	WSAIoctl(handle, SIO_TCP_INITIAL_RTO, &once, sizeof(once), nullptr, 0, &size, nullptr, nullptr);
}
void StartNetwork()
{
	static const int s_Started = []
	{
		WSADATA data;
		return WSAStartup(MAKEWORD(2, 2), &data);
	}();
	static_cast<void>(s_Started);
}
#else
using Native = int;
int LastError()
{
	return errno;
}
bool WouldWait(int error)
{
	return error == EAGAIN || error == EWOULDBLOCK || error == EINTR;
}
void CloseNative(Native handle)
{
	close(handle);
}
// It is not waited for, and not handed on to programs started from here, which would keep it open.
bool Prepare(Native handle)
{
	return fcntl(handle, F_SETFL, fcntl(handle, F_GETFL) | O_NONBLOCK) == 0 && fcntl(handle, F_SETFD, FD_CLOEXEC) == 0;
}
void AskOnlyOnce(Native) {}
void StartNetwork()
{
	// Writing to somebody who is gone is an error like any other, not the end of the program.
	static const auto s_Ignored = std::signal(SIGPIPE, SIG_IGN);
	static_cast<void>(s_Ignored);
}
#endif

Error NetworkError(std::string_view what)
{
	return Error{std::format("{}: {}", what, std::system_category().message(LastError()))};
}

sockaddr_in AddressOf(uint16_t port)
{
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_port = htons(port);
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	return address;
}

} // namespace

Result<Socket> Socket::Make()
{
	StartNetwork();
	Socket out;
	const Native handle = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (handle == static_cast<Native>(-1))
		return NetworkError("no connection could be made");
	out.m_Handle = static_cast<uintptr_t>(handle);
	return out;
}

Result<Socket> Socket::Listen(uint16_t port)
{
	Result<Socket> made = Make();
	if (!made)
		return made;
	const Native handle = static_cast<Native>(made->m_Handle);
	const int yes = 1;
#ifdef _WIN32
	// Else another program could take the same port and be asked in this one's place.
	setsockopt(handle, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&yes), sizeof(yes));
#else
	setsockopt(handle, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)); // The port of an editor that has just ended.
#endif
	const sockaddr_in address = AddressOf(port);
	if (bind(handle, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 ||
		listen(handle, SOMAXCONN) != 0 || !Prepare(handle))
		return NetworkError(std::format("port {} cannot be listened on", port));
	return made;
}

Result<Socket> Socket::Connect(uint16_t port)
{
	Result<Socket> made = Make();
	if (!made)
		return made;
	const Native handle = static_cast<Native>(made->m_Handle);
	const sockaddr_in address = AddressOf(port);
	const int yes = 1;
	AskOnlyOnce(handle);
	if (connect(handle, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0 || !Prepare(handle))
		return NetworkError(std::format("nobody answers on port {}", port));
	setsockopt(handle, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof(yes));
	return made;
}

uint16_t Socket::Port() const
{
	sockaddr_in address{};
	socklen_t size = sizeof(address);
	getsockname(static_cast<Native>(m_Handle), reinterpret_cast<sockaddr*>(&address), &size);
	return ntohs(address.sin_port);
}

Socket Socket::Accept()
{
	Socket out;
	const Native handle = accept(static_cast<Native>(m_Handle), nullptr, nullptr);
	if (handle == static_cast<Native>(-1))
		return out;
	out.m_Handle = static_cast<uintptr_t>(handle);
	const int yes = 1;
	setsockopt(handle, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof(yes));
	if (!Prepare(handle))
		out.Close();
	return out;
}

bool Socket::Receive(std::string& to)
{
	char buffer[16384];
	// Not without end: somebody who sends faster than this reads would keep everybody else waiting.
	for (int i = 0; i < 64; i++)
	{
		const auto count = recv(static_cast<Native>(m_Handle), buffer, sizeof(buffer), 0);
		if (count <= 0)
			return count < 0 && WouldWait(LastError());
		to.append(buffer, static_cast<size_t>(count));
		if (static_cast<size_t>(count) < sizeof(buffer))
			break;
	}
	return true;
}

bool Socket::Send(std::string_view& from)
{
	while (!from.empty())
	{
		const size_t part = std::min<size_t>(from.size(), 1 << 20);
		const auto count = send(static_cast<Native>(m_Handle), from.data(), static_cast<int>(part), 0);
		if (count < 0)
			return WouldWait(LastError());
		from.remove_prefix(static_cast<size_t>(count));
	}
	return true;
}

void Socket::Close()
{
	if (m_Handle != s_None)
		CloseNative(static_cast<Native>(std::exchange(m_Handle, s_None)));
}

void Socket::Wait(std::span<Wish> wishes, std::chrono::milliseconds most)
{
	std::vector<pollfd> polled;
	for (const Wish& wish : wishes)
		polled.push_back(
			{static_cast<Native>(wish.Of->m_Handle), static_cast<short>(wish.ToSend ? POLLOUT : POLLIN), 0});
	const int time = static_cast<int>(most.count());
#ifdef _WIN32
	WSAPoll(polled.data(), static_cast<ULONG>(polled.size()), time);
#else
	poll(polled.data(), polled.size(), time);
#endif
	for (size_t i = 0; i < polled.size(); i++)
		wishes[i].IsFulfilled = polled[i].revents != 0;
}

} // namespace Engine::Editor
