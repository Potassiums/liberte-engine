#define DOCTEST_CONFIG_IMPLEMENT
#include "Engine/Audio/AudioDevice.h"
#include "Engine/Core/Failures.h"

#include <doctest/doctest.h>

#include <cstdlib>

int main(int argc, char** argv)
{
	Engine::SendFailuresToStderr();
	// Whatever a test does, and whatever a program does that it starts, nobody hears it.
#ifdef _WIN32
	_putenv_s(Engine::AudioDevice::s_SilenceVariable, "1");
#else
	setenv(Engine::AudioDevice::s_SilenceVariable, "1", 1);
#endif
	doctest::Context context(argc, argv);
	return context.run();
}
