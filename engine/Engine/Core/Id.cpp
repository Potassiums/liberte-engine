#include "Engine/Core/Id.h"

#include <charconv>
#include <format>
#include <random>

namespace Engine
{

uint64_t RandomBits()
{
	// Straight from the system: a generator of our own, seeded badly, would hand out the same ids on two machines.
	thread_local std::random_device device;
	uint64_t bits = 0;
	while (bits == 0)
		bits = static_cast<uint64_t>(device()) << 32 | device();
	return bits;
}

std::string IdToText(uint64_t value)
{
	return std::format("{:016x}", value);
}

std::optional<uint64_t> ParseId(std::string_view text)
{
	uint64_t value = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
	if (text.size() != 16 || error != std::errc() || end != text.data() + text.size())
		return {};
	return value;
}

} // namespace Engine
