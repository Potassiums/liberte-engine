#include "Editor/ShaderGraph/ShaderMaker.h"

#include "Engine/Core/Log.h"

#include <algorithm>
#include <format>
#include <iterator>

namespace Engine::Editor
{

static constexpr int s_MostAtOnce = 2; // Each on four threads. The rest of the processor is for the work.

ShaderMaker::~ShaderMaker() = default;

void ShaderMaker::Compile(Job& job)
{
	std::array<ShaderOutcome, static_cast<size_t>(ShaderStage::Count)> outcomes;
	{
		std::vector<std::jthread> others;
		for (size_t i = 0; i < outcomes.size(); i++)
			others.emplace_back([&, i]
				{ outcomes[i] = CompileGraph("Graph.hlsl", EntryOf(static_cast<ShaderStage>(i)), job.Written); });
	}
	for (size_t i = 0; i < outcomes.size(); i++)
	{
		job.Made.Stages[i] = std::move(outcomes[i].Code);
		if (job.Problems.empty()) // They are nearly always the same in all of them.
			job.Problems = std::move(outcomes[i].Problems);
	}
	job.IsOver = true;
}

ShaderMaker::Entry& ShaderMaker::Want(AssetId shader, const WrittenShader& written)
{
	Entry& entry = m_Entries[shader];
	const uint64_t key = KeyOf(written);
	if (entry.Key == key)
		return entry;
	entry.Key = key;
	entry.Problems.clear();
	// One that has not begun yet would be of no use any more.
	std::erase_if(m_Jobs, [&](const Job& job) { return job.Id == shader && !job.Thread.joinable(); });
	const std::filesystem::path path = CompiledShaderPath(m_Assets.Folder(), shader);
	std::error_code code;
	if (std::filesystem::exists(path, code))
		if (Result<CompiledShader> kept = LoadCompiledShader(path); kept && kept->Key == key)
		{
			entry.Is = State::Ready;
			entry.Shader = std::make_shared<const CompiledShader>(kept.Take());
			return entry;
		}
	entry.Is = State::Making;
	Job& job = m_Jobs.emplace_back();
	job.Id = shader;
	job.Path = path;
	job.Written = written;
	job.Made.Key = key;
	Begin();
	return entry;
}

void ShaderMaker::Begin()
{
	auto running = std::ranges::count_if(m_Jobs, [](const Job& job) { return job.Thread.joinable(); });
	for (Job& job : m_Jobs)
		if (!job.Thread.joinable() && running < s_MostAtOnce)
		{
			job.Thread = std::jthread([&job] { Compile(job); });
			running++;
		}
}

void ShaderMaker::Collect()
{
	for (auto job = m_Jobs.begin(); job != m_Jobs.end();)
	{
		if (!job->IsOver)
		{
			++job;
			continue;
		}
		Entry& entry = m_Entries[job->Id];
		if (entry.Key == job->Made.Key) // Else its nodes have changed again in the meantime.
		{
			m_Revision++;
			entry.Is = job->Problems.empty() ? State::Ready : State::Failed;
			entry.Problems = std::move(job->Problems);
			if (entry.Is == State::Ready)
			{
				entry.Shader = std::make_shared<const CompiledShader>(std::move(job->Made));
				if (const Result<void> good = SaveCompiledShader(job->Path, *entry.Shader); !good)
					Log::Warning("Shader", "A compiled shader cannot be kept: {}", good.GetError().Describe());
			}
		}
		job = m_Jobs.erase(job);
	}
	Begin();
}

ShaderMaker::Answer ShaderMaker::Find(AssetId shader, const WrittenShader& written)
{
	const Entry& entry = Want(shader, written);
	if (entry.Is != State::Failed)
		return {entry.Is, entry.Is == State::Ready ? entry.Shader : nullptr, {}};
	const AssetEntry* asset = m_Assets.Find(shader);
	const ShaderProblem& first = entry.Problems.front();
	return {State::Failed, nullptr,
		std::format("{}{}: {}", asset ? asset->Path : shader.ToText(),
			first.Node ? std::format(", node {}", first.Node) : std::string(), first.Message)};
}

void ShaderMaker::Poll()
{
	Collect();
	if (m_SeenAssets == m_Assets.Revision())
		return;
	m_SeenAssets = m_Assets.Revision();
	std::erase_if(m_Entries, [&](const auto& entry) { return !m_Assets.Find(entry.first); });
	std::vector<std::pair<AssetId, uint32_t>> changed;
	for (const AssetEntry* asset : m_Assets.All())
		if (asset->Kind == ShaderGraph::s_AssetKind && asset->Provider.empty())
			if (const auto known = m_Entries.find(asset->Id);
				known == m_Entries.end() || known->second.Version != asset->Version)
				changed.push_back({asset->Id, asset->Version});
	for (const auto& [id, version] : changed)
	{
		// One that cannot be read says so where it is used.
		if (const Result<std::shared_ptr<const ShaderGraph>> graph = m_Assets.Load<ShaderGraph>(id))
			Want(id, WriteShader(**graph)).Version = version;
		else
			m_Entries[id] = {
				.Is = State::Failed, .Problems = {{0, 0, graph.GetError().Describe()}}, .Version = version};
	}
	m_Assets.CloseFiles();
}

void ShaderMaker::Finish()
{
	Poll();
	while (!m_Jobs.empty())
	{
		for (Job& job : m_Jobs)
			if (job.Thread.joinable())
			{
				job.Thread.join();
				break;
			}
		Collect();
	}
}

ShaderMaker::Report ShaderMaker::Of(AssetId shader) const
{
	const auto found = m_Entries.find(shader);
	if (found == m_Entries.end())
		return {State::Making, {}};
	return {found->second.Is, found->second.Problems};
}

} // namespace Engine::Editor
