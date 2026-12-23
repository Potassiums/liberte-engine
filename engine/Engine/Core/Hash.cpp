#include "Engine/Core/Hash.h"

#include <cstring>

namespace Engine
{

static uint64_t Mix(uint64_t value)
{
	value = (value ^ (value >> 32)) * 0xd6e8feb86659fd93;
	value = (value ^ (value >> 32)) * 0xd6e8feb86659fd93;
	return value ^ (value >> 32);
}

uint64_t HashBytes(std::span<const std::byte> bytes, uint64_t seed)
{
	// Four lanes that do not wait for each other.
	uint64_t lanes[4] = {
		seed ^ 0x9e3779b97f4a7c15, seed ^ 0xbf58476d1ce4e5b9, seed ^ 0x94d049bb133111eb, seed ^ 0x2545f4914f6cdd1d};
	size_t at = 0;
	for (; at + 32 <= bytes.size(); at += 32)
	{
		uint64_t words[4];
		std::memcpy(words, bytes.data() + at, 32);
		for (int i = 0; i < 4; i++)
		{
			lanes[i] = (lanes[i] ^ words[i]) * 0x9fb21c651e98df25;
			lanes[i] ^= lanes[i] >> 29;
		}
	}
	uint64_t hash = bytes.size();
	for (const uint64_t lane : lanes)
		hash = Mix(hash ^ lane);
	for (; at < bytes.size(); at += 8)
	{
		uint64_t word = 0;
		std::memcpy(&word, bytes.data() + at, bytes.size() - at < 8 ? bytes.size() - at : 8);
		hash = Mix(hash ^ word);
	}
	return hash;
}

} // namespace Engine
