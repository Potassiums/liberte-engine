#pragma once
// Shaders made of nodes as the graphics card takes them. The editor compiles them and keeps the result in the project,
// where a game finds it: that has no compiler.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/ShaderGraph/ShaderWriter.h"

#include <array>
#include <cstddef>

namespace Engine
{

// In a project, beside its assets. As it begins with a dot, nothing in it is one.
inline constexpr const char* s_CompiledShadersFolder = ".Shaders";

enum class ShaderStage : uint8_t
{
	Surface,
	Prepass, // The other ones are for materials that are cut out.
	Shadow,
	Mask, // Of what is outlined in the editor.
	Count
};
const char* EntryOf(ShaderStage stage); // In Render/Shaders/Graph.hlsl.

struct CompiledShader
{
	uint64_t Key = 0;
	std::array<std::vector<std::byte>, static_cast<size_t>(ShaderStage::Count)> Stages; // SPIR-V.
};

// Another one when the code is, or the engine's own part of the shader.
uint64_t KeyOf(const WrittenShader& written);

std::filesystem::path CompiledShaderPath(const std::filesystem::path& project, AssetId shader);
Result<CompiledShader> LoadCompiledShader(const std::filesystem::path& path);
Result<void> SaveCompiledShader(const std::filesystem::path& path, const CompiledShader& shader);

// Whom the renderer asks for them.
class CompiledShaders
{
public:
	enum class State : uint8_t
	{
		Ready,
		Making, // It is being compiled. Revision says when that is over.
		Failed,
	};
	struct Answer
	{
		State Is = State::Failed;
		std::shared_ptr<const CompiledShader> Shader; // Only if it is ready.
		std::string Problem;                          // Only if it failed.
	};
	virtual ~CompiledShaders() = default;
	virtual Answer Find(AssetId shader, const WrittenShader& written) = 0;
	// Another number whenever an answer may be another one, although the graphs are the same.
	virtual uint64_t Revision() const = 0;
};

// Only those that the editor left in the project: for games.
class KeptShaders final : public CompiledShaders
{
public:
	explicit KeptShaders(const AssetDatabase& assets)
		: m_Assets(assets)
	{
	}
	Answer Find(AssetId shader, const WrittenShader& written) override;
	uint64_t Revision() const override { return 0; }

private:
	const AssetDatabase& m_Assets;
};

} // namespace Engine
