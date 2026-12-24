#pragma once
// Compiles the shaders of the open project beside the work, whenever their nodes have changed so that they have to be,
// and keeps the results in the project (CompiledShader.h).
#include "Editor/ShaderGraph/ShaderCompiler.h"

#include <atomic>
#include <list>
#include <thread>
#include <unordered_map>

namespace Engine::Editor
{

class ShaderMaker final : public CompiledShaders
{
public:
	explicit ShaderMaker(AssetDatabase& assets)
		: m_Assets(assets)
	{
	}
	~ShaderMaker() override; // Waits for what has been begun.

	// Compiles it if need be: until that is over it is being made.
	Answer Find(AssetId shader, const WrittenShader& written) override;
	uint64_t Revision() const override { return m_Revision; }

	// To be called again and again: sees to it that all shaders of the project are compiled, whether anything uses them
	// or not, and takes in what is done.
	void Poll();
	void Finish(); // The same, but waits until everything is done.
	bool IsBusy() const { return !m_Jobs.empty(); }

	struct Report
	{
		State Is = State::Failed;
		std::vector<ShaderProblem> Problems;
	};
	// As of the last Poll or Finish.
	Report Of(AssetId shader) const;

private:
	struct Entry
	{
		uint64_t Key = 0; // Of what it is, or is being made of.
		State Is = State::Making;
		std::shared_ptr<const CompiledShader> Shader;
		std::vector<ShaderProblem> Problems;
		uint32_t Version = 0; // Of the asset, when its code was written last.
	};
	struct Job
	{
		AssetId Id;
		std::filesystem::path Path;
		WrittenShader Written;
		CompiledShader Made;
		std::vector<ShaderProblem> Problems;
		std::atomic<bool> IsOver = false;
		std::jthread Thread; // Not running: it waits for its turn.
	};
	static void Compile(Job& job);
	Entry& Want(AssetId shader, const WrittenShader& written);
	void Begin(); // As many as may run at a time.
	void Collect();

	AssetDatabase& m_Assets;
	uint64_t m_Revision = 1;
	uint64_t m_SeenAssets = 0; // Their revision when all were looked at.
	std::unordered_map<AssetId, Entry> m_Entries;
	std::list<Job> m_Jobs; // Threads point at them.
};

} // namespace Engine::Editor
