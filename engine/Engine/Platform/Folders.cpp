#include "Engine/Platform/Folders.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"

#include <cstdlib>
#ifdef _WIN32
#include <windows.h>

#include <shellapi.h>
#endif

namespace Engine
{

namespace
{

std::filesystem::path FromEnvironment(const char* name)
{
#ifdef _WIN32
	const std::wstring wideName(name, name + std::string_view(name).size());
	const wchar_t* value = _wgetenv(wideName.c_str());
#else
	const char* value = std::getenv(name);
#endif
	return value ? std::filesystem::path(value) : std::filesystem::path();
}

} // namespace

std::filesystem::path UserFolder()
{
	if (const std::filesystem::path chosen = FromEnvironment("ENGINE_USER_FOLDER"); !chosen.empty())
		return chosen;
#if defined(_WIN32)
	const std::filesystem::path parent = FromEnvironment("LOCALAPPDATA");
#elif defined(__APPLE__)
	const std::filesystem::path parent = FromEnvironment("HOME") / "Library/Application Support";
#else
	std::filesystem::path parent = FromEnvironment("XDG_STATE_HOME");
	if (parent.empty())
		parent = FromEnvironment("HOME") / ".local/state";
#endif
	return parent / ProductFileName;
}

std::vector<std::string> ReadArguments(int argc, char** argv)
{
	std::vector<std::string> arguments;
#ifdef _WIN32
	static_cast<void>(argv);
	wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &argc);
	for (int i = 1; i < argc; i++)
	{
		const std::u8string text = std::filesystem::path(wide[i]).u8string();
		arguments.emplace_back(text.begin(), text.end());
	}
	LocalFree(wide);
#else
	arguments.assign(argv + (argc > 0), argv + argc);
#endif
	return arguments;
}

} // namespace Engine
