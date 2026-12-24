#pragma once
// What a new project begins with.
#include "Engine/Reflect/Type.h"
#include "Engine/World/World.h"

#include <filesystem>

namespace Engine::Editor
{

enum class ProjectStart : uint8_t
{
	Empty,
	Flat,
	PlayArea,
};
void Describe(EnumBuilder<ProjectStart>& type);

// Puts it into the folder, which may have files already: none of them is replaced. Returns the start scene from there,
// or nothing if it has none.
Result<std::string> MakeProjectStart(
	const std::filesystem::path& folder, ProjectStart start, const ComponentRegistry& components);

} // namespace Engine::Editor
