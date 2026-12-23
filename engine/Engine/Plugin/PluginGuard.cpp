#include "Engine/Plugin/PluginGuard.h"

#include "Engine/Core/Log.h"

#include <format>

namespace Engine
{

Result<void> PluginGuard::Run(const std::string& part, const std::function<Result<void>()>& call)
{
	try
	{
		return call();
	}
	catch (const std::exception& exception)
	{
		return Note(part, exception.what());
	}
	catch (...)
	{
		return Note(part, "it threw something that is no std::exception");
	}
}

Error PluginGuard::Note(const std::string& part, const std::string& reason)
{
	std::string message = std::format("{} of the plugin {} failed by a mistake in its code: {}", part, m_Id, reason);
	Log::Error("Plugin", "{}", message);
	{
		const std::lock_guard lock(m_Mutex);
		m_Failures[part] = message;
	}
	return Error{std::move(message)};
}

std::vector<std::string> PluginGuard::Failures() const
{
	const std::lock_guard lock(m_Mutex);
	std::vector<std::string> all;
	for (const auto& [part, message] : m_Failures)
		all.push_back(message);
	return all;
}

} // namespace Engine
