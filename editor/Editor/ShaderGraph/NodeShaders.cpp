#include "Editor/ShaderGraph/NodeShaders.h"

#include <algorithm>

namespace Engine::Editor
{

namespace
{

constexpr int s_MostAtOnce = 2;    // The whole shader is made at the same time, and more urgent.
constexpr size_t s_MostKept = 256; // Going back and forth between a few of them costs nothing.

} // namespace

const ShaderOutcome* NodeShaders::Find(const WrittenShader& written)
{
	const auto [entry, isNew] = m_Entries.try_emplace(written.Key);
	entry->second.IsWanted = true;
	if (isNew)
		m_Jobs.emplace_back().Written = written;
	return entry->second.Made ? &*entry->second.Made : nullptr;
}

bool NodeShaders::Poll()
{
	bool hasNews = false;
	for (auto job = m_Jobs.begin(); job != m_Jobs.end();)
		if (job->IsOver)
		{
			m_Entries[job->Written.Key].Made = std::move(job->Made);
			job = m_Jobs.erase(job);
			hasNews = true;
		}
		else
			++job;
	std::erase_if(m_Jobs,
		[&](const Job& job)
		{
			const bool isIdle = !job.Thread.joinable() && !m_Entries[job.Written.Key].IsWanted;
			if (isIdle)
				m_Entries.erase(job.Written.Key);
			return isIdle;
		});
	if (m_Entries.size() > s_MostKept)
		std::erase_if(m_Entries, [](const auto& entry) { return entry.second.Made && !entry.second.IsWanted; });
	for (auto& [_, entry] : m_Entries)
		entry.IsWanted = false;
	auto running = std::ranges::count_if(m_Jobs, [](const Job& job) { return job.Thread.joinable(); });
	for (Job& job : m_Jobs)
		if (!job.Thread.joinable() && running < s_MostAtOnce)
		{
			job.Thread = std::jthread(
				[&job]
				{
					job.Made = CompileGraph("NodePicture.hlsl", "PicturePixel", job.Written);
					job.IsOver = true;
				});
			running++;
		}
	return hasNews;
}

} // namespace Engine::Editor
