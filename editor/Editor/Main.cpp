#include "Engine/Core/Product.h"

#include <cstdio>

int main()
{
	std::printf("%s editor %s\n", Engine::ProductName, Engine::ProductVersion);
	return 0;
}
