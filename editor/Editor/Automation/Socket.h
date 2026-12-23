#pragma once
// A TCP connection within this computer: every address here is 127.0.0.1, so nobody on the network can reach it.
// Nothing waits unless it says so.
#include "Engine/Core/Result.h"

#include <chrono>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace Engine::Editor
{

class Socket
{
public:
	Socket() = default;
	~Socket() { Close(); }
	Socket(Socket&& other) noexcept
		: m_Handle(std::exchange(other.m_Handle, s_None))
	{
	}
	Socket& operator=(Socket&& other) noexcept
	{
		std::swap(m_Handle, other.m_Handle);
		return *this;
	}

	// Port 0: any that is free.
	static Result<Socket> Listen(uint16_t port);
	// Waits until the other side has answered.
	static Result<Socket> Connect(uint16_t port);

	explicit operator bool() const { return m_Handle != s_None; }
	uint16_t Port() const; // Its own.
	Socket Accept();       // Empty when nobody is waiting.
	// Appends what has come in. False: the other side is gone.
	bool Receive(std::string& to);
	// Takes off what could be sent right away. False: the other side is gone.
	bool Send(std::string_view& from);
	void Close();

	struct Wish
	{
		const Socket* Of = nullptr;
		bool ToSend = false;      // Else to receive, or to accept.
		bool IsFulfilled = false; // Said by Wait. Also when the other side is gone.
	};
	// Until at least one of them can go on, or the time is over.
	static void Wait(std::span<Wish> wishes, std::chrono::milliseconds most);

private:
	// SOCKET on Windows, a file descriptor elsewhere.
	static constexpr uintptr_t s_None = ~uintptr_t{0};
	static Result<Socket> Make();

	uintptr_t m_Handle = s_None;
};

} // namespace Engine::Editor
