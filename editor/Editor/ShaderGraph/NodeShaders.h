#pragma once
// Compiles what comes out of single nodes, for the small pictures under them. Beside the work, as ShaderMaker, but
// nothing of it is kept in the project: it is needed only while somebody looks.
#include "Editor/ShaderGraph/ShaderCompiler.h"

#include <atomic>
#include <list>
#include <optional>
#include <thread>
#include <unordered_map>

namespace Engine::Editor
{

class NodeShaders
{
public:
	// Null: it is being made. Good until the next Poll.
	const ShaderOutcome* Find(const WrittenShader& written);
	// To be called once after everything was asked for: takes in what is done, and begins with what is waiting. What
	// was not asked for since the last time is no longer made. True when Find has something new to give.
	bool Poll();
	bool IsBusy() const { return !m_Jobs.empty(); }

private:
	struct Entry
	{
		std::optional<ShaderOutcome> Made;
		bool IsWanted = true;
	};
	struct Job
	{
		WrittenShader Written;
		ShaderOutcome Made;
		std::atomic<bool> IsOver = false;
		std::jthread Thread; // Not running: it waits for its turn.
	};

	std::unordered_map<uint64_t, Entry> m_Entries; // By the keys of what was written.
	std::list<Job> m_Jobs;                         // Threads point at them.
};

} // namespace Engine::Editor
