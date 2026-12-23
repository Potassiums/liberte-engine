#pragma once
// The log. Every line has a number that only grows, so a reader (the console, the automation interface) can ask for
// what came since the last one it saw. Any thread may write.
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

enum class LogLevel : uint8_t
{
	Debug,
	Info,
	Warning,
	Error,
};

const char* ToString(LogLevel level);

struct LogEntry
{
	uint64_t Number = 0; // From 1.
	LogLevel Level = LogLevel::Info;
	double Seconds = 0; // Since the program started.
	std::string Source; // Who says it: "Render", "Script".
	std::string Message;
};

namespace Log
{

// The oldest lines are forgotten beyond this many.
inline constexpr size_t MostEntries = 10000;

void Write(LogLevel level, std::string_view source, std::string_view message);

// Lines numbered above `after`, the oldest first.
std::vector<LogEntry> ReadAfter(uint64_t after);
uint64_t LastNumber();
// Whether lines also go to the standard error stream. They do from the start.
void SetEcho(bool echo);

template <class... Args>
void Debug(std::string_view source, std::format_string<Args...> text, Args&&... args)
{
	Write(LogLevel::Debug, source, std::format(text, std::forward<Args>(args)...));
}

template <class... Args>
void Info(std::string_view source, std::format_string<Args...> text, Args&&... args)
{
	Write(LogLevel::Info, source, std::format(text, std::forward<Args>(args)...));
}

template <class... Args>
void Warning(std::string_view source, std::format_string<Args...> text, Args&&... args)
{
	Write(LogLevel::Warning, source, std::format(text, std::forward<Args>(args)...));
}

template <class... Args>
void Error(std::string_view source, std::format_string<Args...> text, Args&&... args)
{
	Write(LogLevel::Error, source, std::format(text, std::forward<Args>(args)...));
}

} // namespace Log
} // namespace Engine
