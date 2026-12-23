#include "Engine/Plugin/PluginTasks.h"

#include "Engine/Core/Log.h"

#include <chrono>

namespace Engine
{

void PluginTasks::Add(std::string name, std::function<void(std::stop_token)> work, std::function<void()> done)
{
	if (m_IsStopping)
		return;
	Task& task = m_Tasks.emplace_back();
	task.Name = "the task " + name;
	task.Done = std::move(done);
	task.Thread = std::jthread(
		[&task, guard = m_Guard, work = std::move(work)](std::stop_token stop)
		{
			const Result<void> good = guard->Run(task.Name,
				[&]() -> Result<void>
				{
					work(stop);
					return {};
				});
			if (!good)
				task.Done = nullptr;
			task.IsOver = true;
		});
}

void PluginTasks::Poll()
{
	for (auto task = m_Tasks.begin(); task != m_Tasks.end();)
	{
		if (!task->IsOver)
		{
			++task;
			continue;
		}
		task->Thread.join();
		const std::string name = task->Name;
		const std::function<void()> done = std::move(task->Done);
		task = m_Tasks.erase(task);
		if (done)
			static_cast<void>(m_Guard->Run(name,
				[&]() -> Result<void>
				{
					done();
					return {};
				}));
	}
}

void PluginTasks::StopAll()
{
	m_IsStopping = true;
	for (Task& task : m_Tasks)
		task.Thread.request_stop();
	const auto patience = std::chrono::steady_clock::now() + std::chrono::seconds(1);
	for (Task& task : m_Tasks)
	{
		while (!task.IsOver && std::chrono::steady_clock::now() < patience)
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		if (!task.IsOver)
			Log::Warning("Plugin", "Waiting for {} of the plugin {} to end", task.Name, m_Id);
		task.Thread.join();
	}
	m_Tasks.clear();
	m_IsStopping = false;
}

} // namespace Engine
