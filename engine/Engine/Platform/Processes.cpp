#include "Engine/Platform/Processes.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#include <unistd.h>
#endif

namespace Engine
{

#ifdef _WIN32
int ThisProcess()
{
	return static_cast<int>(GetCurrentProcessId());
}

bool IsRunning(int process)
{
	const HANDLE handle = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(process));
	if (!handle)
		return false;
	const bool isRunning = WaitForSingleObject(handle, 0) == WAIT_TIMEOUT;
	CloseHandle(handle);
	return isRunning;
}
#else
int ThisProcess()
{
	return getpid();
}

bool IsRunning(int process)
{
	return process > 0 && kill(process, 0) == 0;
}
#endif

} // namespace Engine
