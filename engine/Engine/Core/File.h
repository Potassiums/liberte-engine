#pragma once
// Whole files at once. Paths given as text are UTF-8 on every platform.
#include "Engine/Core/Result.h"

#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

std::filesystem::path PathFromUtf8(std::string_view text);
// With forward slashes.
std::string PathToUtf8(const std::filesystem::path& path);

Result<std::vector<std::byte>> ReadFile(const std::filesystem::path& path);
Result<std::string> ReadTextFile(const std::filesystem::path& path);

// Writes beside the target first and then puts it in its place, so that a crash or a full disk never leaves half a
// file where a good one was. Makes the folders on the way.
Result<void> WriteFile(const std::filesystem::path& path, std::span<const std::byte> bytes);
Result<void> WriteTextFile(const std::filesystem::path& path, std::string_view text);

} // namespace Engine
