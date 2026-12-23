#include "Engine/Plugin/PluginModule.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Id.h"
#include "Engine/PluginApi/Key.h"

#include <chrono>
#include <format>
#include <string_view>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace Engine
{

namespace
{

#if defined(_WIN32)
constexpr const char* s_Ending = ".dll";
#elif defined(__APPLE__)
constexpr const char* s_Ending = ".dylib";
#else
constexpr const char* s_Ending = ".so";
#endif

// Null when that fails; `problem` then says why.
void* OpenLibrary(const std::filesystem::path& copy, const std::filesystem::path& folder, std::string& problem)
{
#ifdef _WIN32
	// What it needs besides lies where the original is. And Windows shall not open a window about what is missing.
	const DLL_DIRECTORY_COOKIE cookie = AddDllDirectory(folder.c_str());
	DWORD before = 0;
	SetThreadErrorMode(SEM_FAILCRITICALERRORS, &before);
	const HMODULE module = LoadLibraryExW(copy.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
	const DWORD error = module ? 0 : GetLastError();
	SetThreadErrorMode(before, nullptr);
	if (cookie)
		RemoveDllDirectory(cookie);
	if (error == ERROR_MOD_NOT_FOUND)
		problem = "a library it needs was not found";
	else if (error)
		problem = std::system_category().message(static_cast<int>(error));
	return module;
#else
	static_cast<void>(folder);
	void* handle = dlopen(copy.c_str(), RTLD_NOW | RTLD_LOCAL);
	if (!handle)
		problem = dlerror();
	return handle;
#endif
}

} // namespace

Result<void> CheckPluginStamp(const PluginStamp* stamp)
{
	if (!stamp || stamp->StructSize != sizeof(PluginStamp) || stamp->Magic != s_PluginMagic)
		return Error{"this is no module of a plugin"};
	if (stamp->ApiMajor != s_PluginApiMajor || stamp->ApiMinor > s_PluginApiMinor)
		return Error{
			std::format("it was built for version {}.{} of the interface for plugins, and this program has {}.{}",
				stamp->ApiMajor, stamp->ApiMinor, s_PluginApiMajor, s_PluginApiMinor)};
	if (stamp->Build != std::string_view(s_PluginBuild))
		return Error{std::format(
			"it was built with {}, and this program with {}. Both have to be the same", stamp->Build, s_PluginBuild)};
	if (stamp->Key != std::string_view(ENGINE_PLUGIN_KEY))
		return Error{"it was built with the headers of another version of the engine. Build it again with this one's"};
	return {};
}

Result<std::shared_ptr<PluginModule>> PluginModule::Open(
	const std::filesystem::path& folder, const std::string& name, const std::filesystem::path& copies)
{
	const std::filesystem::path bin = folder / "bin" / s_PluginPlatform;
	const std::filesystem::path original = bin / PathFromUtf8(name + s_Ending);
	const std::string file = PathToUtf8(original);
	std::error_code code;
	if (!std::filesystem::is_regular_file(original, code))
		return Error{"the module is not there. The plugin was not built for this kind of program", file};

	std::shared_ptr<PluginModule> module(new PluginModule);
	const std::filesystem::path copyFolder = copies / IdToText(RandomBits());
	std::filesystem::create_directories(copyFolder, code);
	module->m_Copy = copyFolder / original.filename();
	if (!std::filesystem::copy_file(original, module->m_Copy, code))
		return Error{
			std::format("the module cannot be copied to {}: {}", PathToUtf8(copyFolder), code.message()), file};
	std::string problem;
	module->m_Handle = OpenLibrary(module->m_Copy, bin, problem);
	if (!module->m_Handle)
		return Error{"the module cannot be opened: " + problem, file};
	using GetStamp = const PluginStamp* (*)();
	const GetStamp getStamp = module->Find<GetStamp>(s_PluginStampFunction);
	if (const Result<void> good = CheckPluginStamp(getStamp ? getStamp() : nullptr); !good)
		return Error{good.GetError().Message, file};
	return module;
}

PluginModule::~PluginModule()
{
	if (m_Handle)
	{
#ifdef _WIN32
		FreeLibrary(static_cast<HMODULE>(m_Handle));
#else
		dlclose(m_Handle);
#endif
	}
	std::error_code code;
	if (!m_Copy.empty())
		std::filesystem::remove_all(m_Copy.parent_path(), code);
}

PluginModule::AnyFunction PluginModule::FindFunction(const char* name) const
{
#ifdef _WIN32
	return reinterpret_cast<AnyFunction>(GetProcAddress(static_cast<HMODULE>(m_Handle), name));
#else
	return reinterpret_cast<AnyFunction>(dlsym(m_Handle, name));
#endif
}

void RemoveOldCopies(const std::filesystem::path& copies)
{
	// Those of a program that is running are open and cannot be deleted on Windows. Elsewhere they can, and go on
	// working. The hour is for those that were copied but are not open yet.
	std::error_code code;
	const auto limit = std::filesystem::file_time_type::clock::now() - std::chrono::hours(1);
	std::vector<std::filesystem::path> old;
	for (std::filesystem::directory_iterator at(copies, code), end; !code && at != end; at.increment(code))
		if (at->last_write_time(code) < limit)
			old.push_back(at->path());
	for (const std::filesystem::path& folder : old)
		std::filesystem::remove_all(folder, code);
}

} // namespace Engine
