#pragma once
// Files that are made in the editor and hold one described struct: materials, animations.
#include "Engine/Core/Result.h"
#include "Engine/Reflect/Type.h"

#include <filesystem>

namespace Engine
{

// {"format": 1, "kind": "Material", "version": 1, "material": {...}}, with the version of the type.
Result<void> LoadContentFile(const std::filesystem::path& path, std::string_view kind, const Type& type, void* content);
Result<void> SaveContentFile(
	const std::filesystem::path& path, std::string_view kind, const Type& type, const void* content);

} // namespace Engine
