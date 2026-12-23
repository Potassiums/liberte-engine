#include "Programs/ChildProcess.h"

#include "Engine/Core/File.h"

#include <doctest/doctest.h>
#include <windows.h>

#include <utility>

namespace Tests
{

namespace
{

// The end that `isChildReading` says is for the child; the other stays here and is not handed on.
std::pair<HANDLE, HANDLE> MakePipe(bool isChildReading)
{
	SECURITY_ATTRIBUTES inherited{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
	HANDLE read = nullptr, write = nullptr;
	REQUIRE(CreatePipe(&read, &write, &inherited, 0));
	const HANDLE own = isChildReading ? write : read;
	SetHandleInformation(own, HANDLE_FLAG_INHERIT, 0);
	return {isChildReading ? read : write, own};
}

void Close(void*& handle)
{
	if (handle)
		CloseHandle(std::exchange(handle, nullptr));
}

} // namespace

ChildProcess::ChildProcess(const std::filesystem::path& program, const std::vector<std::string>& arguments)
{
	// No argument of these tests has a quote or ends in a backslash.
	std::wstring line = L"\"" + program.wstring() + L"\"";
	for (const std::string& argument : arguments)
		line += L" \"" + Engine::PathFromUtf8(argument).wstring() + L"\"";
	const auto [childInput, input] = MakePipe(true);
	const auto [childOutput, output] = MakePipe(false);
	m_Input = input;
	m_Output = output;
	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = childInput;
	startup.hStdOutput = childOutput;
	startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
	PROCESS_INFORMATION process{};
	const BOOL isStarted = CreateProcessW(
		program.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
	CloseHandle(childInput);
	CloseHandle(childOutput);
	REQUIRE_MESSAGE(isStarted, Engine::PathToUtf8(program), " could not be started");
	CloseHandle(process.hThread);
	m_Process = process.hProcess;
}

ChildProcess::~ChildProcess()
{
	Kill();
	Close(m_Process);
	Close(m_Input);
	Close(m_Output);
}

void ChildProcess::WriteLine(std::string_view line)
{
	const std::string text = std::string(line) + "\n";
	DWORD written = 0;
	CHECK(WriteFile(m_Input, text.data(), static_cast<DWORD>(text.size()), &written, nullptr));
	CHECK_EQ(written, text.size());
}

std::string ChildProcess::ReadLine()
{
	size_t end = 0;
	while ((end = m_Read.find('\n')) == std::string::npos)
	{
		char buffer[4096];
		DWORD count = 0;
		if (!ReadFile(m_Output, buffer, sizeof(buffer), &count, nullptr) || count == 0)
			return std::exchange(m_Read, {});
		m_Read.append(buffer, count);
	}
	std::string line = m_Read.substr(0, end);
	m_Read.erase(0, end + 1);
	if (line.ends_with('\r'))
		line.pop_back();
	return line;
}

void ChildProcess::CloseInput()
{
	Close(m_Input);
}

int ChildProcess::WaitForEnd()
{
	DWORD code = 0;
	if (WaitForSingleObject(m_Process, 10'000) != WAIT_OBJECT_0 || !GetExitCodeProcess(m_Process, &code))
		return -1;
	return static_cast<int>(code);
}

void ChildProcess::Kill()
{
	if (WaitForSingleObject(m_Process, 0) == WAIT_OBJECT_0)
		return;
	TerminateProcess(m_Process, 1);
	WaitForSingleObject(m_Process, 10'000);
}

} // namespace Tests
