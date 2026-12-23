#define DOCTEST_CONFIG_IMPLEMENT
#include "Engine/Core/Failures.h"

#include <doctest/doctest.h>

int main(int argc, char** argv)
{
	Engine::SendFailuresToStderr();
	doctest::Context context(argc, argv);
	return context.run();
}
