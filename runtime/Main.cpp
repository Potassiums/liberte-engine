#include "Engine/Core/Product.h"

#include <cstdio>

int main()
{
	std::printf("%s runtime %s\n", Engine::ProductName, Engine::ProductVersion);
	return 0;
}
