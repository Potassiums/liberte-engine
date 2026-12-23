#pragma once
// Numbers that stand for contents: the same on every machine and in every version, so they may be written to files.
// Not for secrets: whoever wants to can make two contents with the same number.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace Engine
{

// For names. FNV-1a.
constexpr uint64_t HashText(std::string_view text, uint64_t seed = 0xcbf29ce484222325)
{
	uint64_t hash = seed;
	for (const char c : text)
		hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001b3;
	return hash;
}

// For whole files: several gigabytes a second.
uint64_t HashBytes(std::span<const std::byte> bytes, uint64_t seed = 0);

} // namespace Engine
