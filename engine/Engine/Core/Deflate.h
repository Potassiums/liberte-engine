#pragma once
// The compression of PNG and zlib (RFC 1950 and 1951).
#include "Engine/Core/Result.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace Engine
{

// Both in zlib's wrapping, with its checksum.
std::vector<std::byte> ZlibCompress(std::span<const std::byte> bytes);
// mostBytes: refuses more than this, so that a small damaged file cannot ask for all the memory there is.
Result<std::vector<std::byte>> ZlibDecompress(std::span<const std::byte> bytes, size_t mostBytes);

uint32_t Crc32(std::span<const std::byte> bytes, uint32_t before = 0);
uint32_t Adler32(std::span<const std::byte> bytes);

} // namespace Engine
