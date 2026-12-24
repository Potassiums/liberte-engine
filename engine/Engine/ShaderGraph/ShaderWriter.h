#pragma once
// Makes HLSL of a graph: a function that fills the engine's Surface (Render/Shaders/Surface.hlsli). The numbers and
// colours that are set in the nodes are not written into it, they are read from a buffer: so nothing has to be compiled
// while somebody drags one of them, only when nodes and wires change.
#include "Engine/Render/Mips.h"
#include "Engine/ShaderGraph/ShaderGraph.h"

namespace Engine
{

struct ShaderFill // What one place of the buffer is for. Each has four numbers.
{
	enum class What : uint8_t
	{
		Input,
		StopColor,
		StopPlace,
		Image, // Where the texture is, as SampleTexture in Scene.hlsli takes it.
	};
	What Is = What::Input;
	uint32_t Node = 0;
	uint32_t Index = 0; // Of the input or the stop.
	TextureUse Use = TextureUse::Color;
	bool operator==(const ShaderFill&) const = default;
};

struct WrittenShader
{
	std::string Code;
	std::vector<uint32_t> NodeOfLine; // For each line of the code. 0: it belongs to none.
	std::vector<ShaderFill> Fills;
	bool HasMotion = false; // It changes with the time, so what shows it has to be drawn again and again.
	uint64_t Key = 0;       // Equal for equal code, whatever the numbers in the nodes are.
};

// With `shown` not the surface, but only what comes out of that node, as a colour: for the small picture under it.
struct ShownOutput
{
	uint32_t Node = 0;
	size_t Output = 0;
};
WrittenShader WriteShader(const ShaderGraph& graph, ShownOutput shown = {});

// What goes into the buffer: floats, but as their bits, for a texture's place is none. `placeOf` says where one is.
std::vector<glm::uvec4> ValuesOf(const ShaderGraph& graph, const WrittenShader& written,
	const std::function<uint32_t(AssetId image, TextureUse use)>& placeOf);

} // namespace Engine
