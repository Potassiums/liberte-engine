#pragma once
// What a plugin does on threads of its own.
#include "Engine/Plugin/PluginGuard.h"

#include <atomic>
#include <list>
#include <memory>
#include <stop_token>
#include <thread>

namespace Engine
{

class PluginTasks
{
public:
	PluginTasks(std::string id, std::shared_ptr<PluginGuard> guard)
		: m_Id(std::move(id)),
		  m_Guard(std::move(guard))
	{
	}
	~PluginTasks() { StopAll(); }

	void Add(std::string name, std::function<void(std::stop_token)> work, std::function<void()> done);
	bool IsEmpty() const { return m_Tasks.empty(); }
	void Poll();    // Tells what is done. On the main thread.
	void StopAll(); // Asks all to stop and waits for them.

private:
	struct Task
	{
		std::string Name;
		std::function<void()> Done;
		std::atomic<bool> IsOver = false;
		std::jthread Thread;
	};
	std::string m_Id;
	std::shared_ptr<PluginGuard> m_Guard;
	std::list<Task> m_Tasks; // The threads point at them.
	bool m_IsStopping = false;
};

} // namespace Engine
