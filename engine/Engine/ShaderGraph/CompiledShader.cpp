#include "Engine/ShaderGraph/CompiledShader.h"

#include "Engine/Core/File.h"

#include <Stamps/GraphShaders.h>

#include <cstring>
#include <format>

namespace Engine
{

namespace
{

constexpr uint32_t s_Mark = 0x52444853; // "SHDR"
constexpr uint32_t s_Format = 1;        // Of the file, and of how the code is compiled.

struct Header
{
	uint32_t Mark = s_Mark;
	uint32_t Format = s_Format;
	uint64_t Key = 0;
	uint64_t Hash = 0; // Of all that follows.
	std::array<uint64_t, static_cast<size_t>(ShaderStage::Count)> Sizes{};
};

} // namespace

const char* EntryOf(ShaderStage stage)
{
	constexpr const char* entries[] = {"SurfacePixel", "PrepassPixel", "ShadowPixel", "MaskPixel"};
	return entries[static_cast<size_t>(stage)];
}

uint64_t KeyOf(const WrittenShader& written)
{
	const uint64_t parts[] = {written.Key, Stamps::s_GraphShaders, s_Format};
	return HashBytes(std::as_bytes(std::span(parts)));
}

std::filesystem::path CompiledShaderPath(const std::filesystem::path& project, AssetId shader)
{
	return project / s_CompiledShadersFolder / (shader.ToText() + ".spirv");
}

Result<CompiledShader> LoadCompiledShader(const std::filesystem::path& path)
{
	const Result<std::vector<std::byte>> bytes = ReadFile(path);
	if (!bytes)
		return bytes.GetError();
	Header header;
	if (bytes->size() >= sizeof(header))
		std::memcpy(&header, bytes->data(), sizeof(header));
	if (bytes->size() < sizeof(header) || header.Mark != s_Mark || header.Format != s_Format)
		return Error{"is no compiled shader of this version", PathToUtf8(path)};
	std::span<const std::byte> rest = std::span(*bytes).subspan(sizeof(header));
	const Error broken{"is a compiled shader that is not whole", PathToUtf8(path)};
	if (header.Hash != HashBytes(rest))
		return broken;
	CompiledShader shader;
	shader.Key = header.Key;
	for (size_t i = 0; i < header.Sizes.size(); i++)
	{
		if (header.Sizes[i] > rest.size())
			return broken;
		const auto size = static_cast<size_t>(header.Sizes[i]);
		shader.Stages[i].assign(rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(size));
		rest = rest.subspan(size);
	}
	return shader;
}

Result<void> SaveCompiledShader(const std::filesystem::path& path, const CompiledShader& shader)
{
	Header header;
	header.Key = shader.Key;
	std::vector<std::byte> bytes(sizeof(header));
	for (size_t i = 0; i < header.Sizes.size(); i++)
	{
		header.Sizes[i] = shader.Stages[i].size();
		bytes.insert(bytes.end(), shader.Stages[i].begin(), shader.Stages[i].end());
	}
	header.Hash = HashBytes(std::span(bytes).subspan(sizeof(header)));
	std::memcpy(bytes.data(), &header, sizeof(header));
	return WriteFile(path, bytes);
}

KeptShaders::Answer KeptShaders::Find(AssetId shader, const WrittenShader& written)
{
	const AssetEntry* entry = m_Assets.Find(shader);
	const std::string name = entry ? entry->Path : shader.ToText();
	Result<CompiledShader> kept = LoadCompiledShader(CompiledShaderPath(m_Assets.Folder(), shader));
	if (!kept)
		return {State::Failed, nullptr,
			std::format("{} was not compiled, which the editor does. {}", name, kept.GetError().Describe())};
	if (kept->Key != KeyOf(written))
		return {State::Failed, nullptr,
			std::format("{} was compiled for another version of its nodes or of the engine. Opening the project in the "
						"editor brings it up to date",
				name)};
	return {State::Ready, std::make_shared<const CompiledShader>(kept.Take()), {}};
}

} // namespace Engine
