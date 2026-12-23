#include "Engine/Core/Base64.h"

#include <cstdint>

namespace Engine
{

std::string EncodeBase64(std::span<const std::byte> bytes)
{
	constexpr const char* letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string text;
	text.reserve((bytes.size() + 2) / 3 * 4);
	for (size_t i = 0; i < bytes.size(); i += 3)
	{
		uint32_t three = 0;
		for (size_t k = 0; k < 3; k++)
			three = three << 8 | (i + k < bytes.size() ? static_cast<uint32_t>(bytes[i + k]) : 0);
		for (size_t k = 0; k < 4; k++)
			text += i + k <= bytes.size() ? letters[three >> (18 - 6 * k) & 63] : '=';
	}
	return text;
}

std::optional<std::vector<std::byte>> DecodeBase64(std::string_view text)
{
	while (text.ends_with('='))
		text.remove_suffix(1);
	std::vector<std::byte> bytes;
	bytes.reserve(text.size() * 3 / 4);
	uint32_t held = 0;
	int bits = 0;
	for (const char c : text)
	{
		const int value = c >= 'A' && c <= 'Z'   ? c - 'A'
						  : c >= 'a' && c <= 'z' ? c - 'a' + 26
						  : c >= '0' && c <= '9' ? c - '0' + 52
						  : c == '+'             ? 62
						  : c == '/'             ? 63
												 : -1;
		if (value < 0)
			return {};
		held = held << 6 | static_cast<uint32_t>(value);
		bits += 6;
		if (bits >= 8)
		{
			bits -= 8;
			bytes.push_back(std::byte(held >> bits & 0xff));
		}
	}
	return bytes;
}

} // namespace Engine
