#include "Engine/Core/Failures.h"

#ifdef _WIN32
#include <windows.h>

#include <crtdbg.h>
#include <cstdlib>
#include <initializer_list>
#include <werapi.h>
#endif

namespace Engine
{

void SendFailuresToStderr()
{
#ifdef _WIN32
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
	WerSetFlags(WER_FAULT_REPORTING_NO_UI);
	_set_error_mode(_OUT_TO_STDERR);
	_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#ifdef _DEBUG
	for (const int kind : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT})
	{
		_CrtSetReportMode(kind, _CRTDBG_MODE_FILE);
		_CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
	}
#endif
#endif
}

} // namespace Engine
