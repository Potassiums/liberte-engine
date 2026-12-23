#include "Engine/Core/Log.h"

#include <chrono>
#include <cstdio>
#include <deque>
#include <mutex>

namespace Engine
{
namespace
{

struct LogState
{
	std::mutex Gate;
	std::deque<LogEntry> Entries;
	uint64_t Last = 0;
	bool Echo = true;
	std::chrono::steady_clock::time_point Start = std::chrono::steady_clock::now();
};

LogState& State()
{
	// Never destroyed: threads and other static objects may still log while the program ends.
	static LogState* s_State = new LogState;
	return *s_State;
}

} // namespace

const char* ToString(LogLevel level)
{
	switch (level)
	{
	case LogLevel::Debug:
		return "Debug";
	case LogLevel::Info:
		return "Info";
	case LogLevel::Warning:
		return "Warning";
	case LogLevel::Error:
		return "Error";
	}
	return "";
}

namespace Log
{

void Write(LogLevel level, std::string_view source, std::string_view message)
{
	LogState& state = State();
	const std::lock_guard lock(state.Gate);
	const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - state.Start).count();
	state.Entries.push_back({++state.Last, level, seconds, std::string(source), std::string(message)});
	if (state.Entries.size() > MostEntries)
		state.Entries.pop_front();
	if (state.Echo)
	{
		const std::string line = std::format("[{:9.3f}] {:7} {}: {}\n", seconds, ToString(level), source, message);
		std::fwrite(line.data(), 1, line.size(), stderr);
	}
}

std::vector<LogEntry> ReadAfter(uint64_t after)
{
	LogState& state = State();
	const std::lock_guard lock(state.Gate);
	const uint64_t oldest = state.Last - state.Entries.size(); // The number before the first one that is kept.
	if (after >= state.Last)
		return {};
	const size_t skip = after > oldest ? size_t(after - oldest) : 0;
	return {state.Entries.begin() + ptrdiff_t(skip), state.Entries.end()};
}

uint64_t LastNumber()
{
	LogState& state = State();
	const std::lock_guard lock(state.Gate);
	return state.Last;
}

void SetEcho(bool echo)
{
	LogState& state = State();
	const std::lock_guard lock(state.Gate);
	state.Echo = echo;
}

} // namespace Log
} // namespace Engine
