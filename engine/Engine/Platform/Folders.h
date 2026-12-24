#pragma once
// Where things lie that belong to no project: the user's and the program's own.
#include <filesystem>
#include <string>
#include <vector>

namespace Engine
{

// Of this program and this user alone. It may not exist yet. The environment variable ENGINE_USER_FOLDER puts it
// elsewhere, so that a test leaves the user's own alone.
std::filesystem::path UserFolder();

// Where the program itself lies, with what belongs to it beside it.
std::filesystem::path ProgramFolder();

// The program's arguments as UTF-8, without its name. main's own are in the system's old character set on Windows.
std::vector<std::string> ReadArguments(int argc, char** argv);

} // namespace Engine
