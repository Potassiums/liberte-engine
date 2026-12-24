// Starts a test program so that nothing that goes wrong with it can open a window on the screen of whoever sits there:
// not a DLL that is missing, which Windows reports before the program's own first line, and not a crash.
//
//     TestStarter <program> [arguments]
//
// Nor can any of them play a sound.
//
// It is built without the sanitizers and with the runtime library inside, so that it needs no DLL that could be
// missing.
#include <windows.h>

#include <cstdio>
#include <cwchar>

static constexpr UINT s_NoWindows = SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX;

// What follows this program's own name, exactly as it was written.
static wchar_t* SkipProgramName(wchar_t* line)
{
	const bool isQuoted = *line == L'"';
	line += isQuoted;
	while (*line && (isQuoted ? *line != L'"' : *line != L' ' && *line != L'\t'))
		line++;
	line += isQuoted && *line;
	while (*line == L' ' || *line == L'\t')
		line++;
	return line;
}

int wmain(int argc, wchar_t** argv)
{
	if (argc == 2 && std::wcscmp(argv[1], L"--error-mode") == 0)
	{
		// For the test that this is passed on to the programs started.
		const UINT mode = GetErrorMode();
		std::printf("missing DLL: %s, crash: %s\n", mode & SEM_FAILCRITICALERRORS ? "no window" : "WINDOW",
			mode & SEM_NOGPFAULTERRORBOX ? "no window" : "WINDOW");
		return 0;
	}
	if (argc < 2)
	{
		std::fprintf(stderr, "usage: TestStarter <program> [arguments]\n");
		return 2;
	}

	SetErrorMode(s_NoWindows);                         // Programs started from here inherit it.
	SetEnvironmentVariableW(L"ENGINE_NO_SOUND", L"1"); // And this: AudioDevice::s_SilenceVariable.
	// The job ends the program when this one ends, however that happens: ctest stops a test that takes too long by
	// stopping this. And it keeps the second flag set even if the program should change it.
	const HANDLE job = CreateJobObjectW(nullptr, nullptr);
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
	limits.BasicLimitInformation.LimitFlags =
		JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
	SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
	startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
	startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
	PROCESS_INFORMATION process{};
	// Given as a whole path, because a relative one with forward slashes is not found otherwise.
	wchar_t program[MAX_PATH] = {};
	GetFullPathNameW(argv[1], MAX_PATH, program, nullptr);
	if (GetFileAttributesW(program) == INVALID_FILE_ATTRIBUTES)
		wcscat_s(program, L".exe");
	if (!CreateProcessW(program, SkipProgramName(GetCommandLineW()), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr,
			nullptr, &startup, &process))
	{
		std::fprintf(stderr, "TestStarter: %ls could not be started (Windows error %lu)\n", argv[1], GetLastError());
		return 2;
	}
	if (!AssignProcessToJobObject(job, process.hProcess))
	{
		std::fprintf(stderr, "TestStarter: no job for %ls (Windows error %lu)\n", argv[1], GetLastError());
		TerminateProcess(process.hProcess, 2);
		return 2;
	}
	ResumeThread(process.hThread);
	WaitForSingleObject(process.hProcess, INFINITE);
	DWORD code = 0;
	GetExitCodeProcess(process.hProcess, &code);
	if (code < 0xC0000000)
		return static_cast<int>(code);
	// Not handed on as it is: a shell would take it for this program's own and report that this one did not start.
	if (code == 0xC0000135) // STATUS_DLL_NOT_FOUND
		std::fprintf(stderr, "TestStarter: %ls did not start: a DLL it needs was not found\n", argv[1]);
	else
		std::fprintf(stderr, "TestStarter: %ls crashed (0x%08lX)\n", argv[1], code);
	return 1;
}
