#pragma once
// Bytes as text that passes through JSON.
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

std::string EncodeBase64(std::span<const std::byte> bytes);
// Empty when there is something else in it.
std::optional<std::vector<std::byte>> DecodeBase64(std::string_view text);

} // namespace Engine
