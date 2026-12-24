#pragma once
// From HLSL to SPIR-V, with the same compiler and the same options that the engine's own shaders are built with. It is
// a library beside the program, and is only opened when a shader has to be compiled.
#include "Engine/ShaderGraph/CompiledShader.h"

namespace Engine::Editor
{

struct ShaderProblem
{
	uint32_t Node = 0; // The one that it comes from. 0: not known.
	int Line = 0;      // Of the code that was written, from 1. 0: it is not about a line.
	std::string Message;
};

struct ShaderOutcome
{
	std::vector<std::byte> Code;         // Empty: it failed,
	std::vector<ShaderProblem> Problems; // and this is why.
};

// `file` is one in Engine/Render/Shaders that includes Written.hlsli. May be called on any thread.
ShaderOutcome CompileGraph(const std::string& file, const char* entry, const WrittenShader& written);

} // namespace Engine::Editor
