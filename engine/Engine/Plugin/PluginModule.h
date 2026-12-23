#pragma once
// A file with a plugin's code, opened. It is opened as a copy, so that a compiler can replace the file meanwhile.
#include "Engine/Core/Result.h"
#include "Engine/PluginApi/PluginStamp.h"

#include <filesystem>
#include <memory>

namespace Engine
{

class PluginModule
{
public:
	// `name` without ending, `folder` the plugin's. Also checks whether it fits this program. Copies go to `copies`.
	static Result<std::shared_ptr<PluginModule>> Open(
		const std::filesystem::path& folder, const std::string& name, const std::filesystem::path& copies);
	// Nothing of it may be in use any more.
	~PluginModule();
	PluginModule(const PluginModule&) = delete;
	PluginModule& operator=(const PluginModule&) = delete;

	template <class Function>
	Function Find(const char* name) const
	{
		return reinterpret_cast<Function>(FindFunction(name));
	}

private:
	PluginModule() = default;
	using AnyFunction = void (*)();
	AnyFunction FindFunction(const char* name) const;

	void* m_Handle = nullptr;
	std::filesystem::path m_Copy;
};

// What is wrong with a stamp; nothing when the module fits. Null: it has none.
Result<void> CheckPluginStamp(const PluginStamp* stamp);

// Deletes what programs left there that ended before they could clean up, once it is an hour old.
void RemoveOldCopies(const std::filesystem::path& copies);

} // namespace Engine
