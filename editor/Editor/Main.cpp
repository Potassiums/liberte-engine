#include "Editor/Program.h"
#include "Engine/Core/Failures.h"
#include "Engine/Platform/Folders.h"

#include <cstdio>

int main(int argc, char** argv)
{
	Engine::SendFailuresToStderr();
	const Engine::Result<Engine::Editor::ProgramOptions> options =
		Engine::Editor::ReadOptions(Engine::ReadArguments(argc, argv));
	if (options)
		return Engine::Editor::RunProgram(*options);
	std::fprintf(stderr, "%s\n", options.GetError().Message.c_str());
	return 2;
}
