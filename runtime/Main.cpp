#include "Engine/Core/Failures.h"
#include "Engine/Core/Product.h"

#include <cstdio>

int main()
{
	Engine::SendFailuresToStderr();
	std::printf("%s runtime %s\n", Engine::ProductFileName, Engine::ProductVersion);
	return 0;
}
