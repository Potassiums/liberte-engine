#include "Engine/Platform/Folders.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"

#include <cstdlib>
#ifdef _WIN32
#include <windows.h>

#include <shellapi.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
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

std::filesystem::path ProgramFolder()
{
#if defined(_WIN32)
	std::wstring path(MAX_PATH, L'\0');
	DWORD length = 0;
	// What does not fit is cut off.
	while ((length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()))) == path.size())
		path.resize(path.size() * 2);
	path.resize(length);
	return std::filesystem::path(path).parent_path();
#elif defined(__APPLE__)
	uint32_t length = 0;
	_NSGetExecutablePath(nullptr, &length);
	std::string path(length, '\0');
	_NSGetExecutablePath(path.data(), &length);
	std::error_code code;
	return std::filesystem::weakly_canonical(path.c_str(), code).parent_path();
#else
	std::error_code code;
	return std::filesystem::read_symlink("/proc/self/exe", code).parent_path();
#endif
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
