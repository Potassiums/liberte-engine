#pragma once
// Every call from the program into a plugin goes through its guard. An exception ends the call, not the program: it is
// logged with the plugin's name and that of the part, and becomes an error. Whatever is called again and again by
// itself, as a system is, has to stop with that; what somebody asks for, a command or an asset, may be tried once more.
#include "Engine/Core/Result.h"

#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace Engine
{

class PluginGuard
{
public:
	explicit PluginGuard(std::string id)
		: m_Id(std::move(id))
	{
	}
	PluginGuard(const PluginGuard&) = delete;
	PluginGuard& operator=(const PluginGuard&) = delete;

	// `part` as in a message: "the system Wind". From any thread.
	Result<void> Run(const std::string& part, const std::function<Result<void>()>& call);
	// For a call that has something to return.
	template <class T>
	Result<T> Get(const std::string& part, const std::function<Result<T>()>& call)
	{
		std::optional<Result<T>> result;
		const Result<void> good = Run(part,
			[&]() -> Result<void>
			{
				result.emplace(call());
				return {};
			});
		return good ? std::move(*result) : Result<T>(good.GetError());
	}
	// The last message of each part that failed.
	std::vector<std::string> Failures() const;

private:
	Error Note(const std::string& part, const std::string& reason);

	std::string m_Id;
	mutable std::mutex m_Mutex;
	std::map<std::string, std::string> m_Failures; // By part.
};

} // namespace Engine
