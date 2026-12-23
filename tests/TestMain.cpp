#define DOCTEST_CONFIG_IMPLEMENT
#include "Engine/Core/Log.h"

#include <doctest/doctest.h>

#ifdef _WIN32
#include <crtdbg.h>
#include <cstdlib>
#endif

int main(int argc, char** argv)
{
#ifdef _WIN32
	// A failed assertion ends the test with a message and not with a dialog nobody is there to click.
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
	doctest::Context context(argc, argv);
	return context.run();
}
