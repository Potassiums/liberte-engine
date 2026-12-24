#include "Engine/Core/Text.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <version>

namespace Engine
{

std::optional<size_t> FindInvalidUtf8(std::string_view text)
{
	for (size_t i = 0; i < text.size();)
	{
		const auto byte = [&](size_t at) { return at < text.size() ? static_cast<uint8_t>(text[at]) : uint8_t{0}; };
		const uint8_t first = byte(i);
		if (first < 0x80)
		{
			i++;
			continue;
		}
		const int more = first >= 0xC2 && first < 0xE0   ? 1
						 : first >= 0xE0 && first < 0xF0 ? 2
						 : first >= 0xF0 && first < 0xF5 ? 3
														 : 0;
		if (more == 0)
			return i;
		uint32_t point = first & (0x3F >> more);
		for (int k = 1; k <= more; k++)
		{
			if ((byte(i + k) & 0xC0) != 0x80)
				return i;
			point = point << 6 | (byte(i + k) & 0x3F);
		}
		const bool tooLong = (more == 2 && point < 0x800) || (more == 3 && point < 0x10000);
		if (tooLong || point > 0x10FFFF || (point >= 0xD800 && point < 0xE000))
			return i;
		i += more + 1;
	}
	return {};
}

std::string RepairUtf8(std::string_view text)
{
	std::string out;
	while (const std::optional<size_t> bad = FindInvalidUtf8(text))
	{
		out += text.substr(0, *bad);
		AppendUtf8(out, 0xFFFD);
		text.remove_prefix(*bad + 1);
	}
	return out += text;
}

void AppendUtf8(std::string& out, uint32_t codePoint)
{
	const auto more = [&](int shift) { out += static_cast<char>(0x80 | (codePoint >> shift & 0x3F)); };
	if (codePoint < 0x80)
		out += static_cast<char>(codePoint);
	else if (codePoint < 0x800)
	{
		out += static_cast<char>(0xC0 | codePoint >> 6);
		more(0);
	}
	else if (codePoint < 0x10000)
	{
		out += static_cast<char>(0xE0 | codePoint >> 12);
		more(6);
		more(0);
	}
	else
	{
		out += static_cast<char>(0xF0 | codePoint >> 18);
		more(12);
		more(6);
		more(0);
	}
}

std::optional<double> ParseReal(std::string_view text)
{
	double value = 0;
#ifdef __cpp_lib_to_chars
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if (error != std::errc() || end != text.data() + text.size())
		return {};
#else
	// Apple's library reads no floating-point numbers with from_chars. strtod depends on the C locale, which this
	// program never changes for numbers.
	const std::string terminated(text);
	char* end = nullptr;
	value = std::strtod(terminated.c_str(), &end);
	if (text.empty() || end != terminated.c_str() + terminated.size())
		return {};
#endif
	if (!std::isfinite(value))
		return {};
	return value;
}

bool MatchesPattern(std::string_view text, std::string_view pattern)
{
	// Where to go on when what follows the last * does not fit: one letter further than the last time.
	size_t star = std::string_view::npos, retry = 0;
	size_t at = 0, in = 0;
	while (at < text.size())
	{
		if (in < pattern.size() && pattern[in] == '*')
		{
			star = in++;
			retry = at;
		}
		else if (in < pattern.size() && pattern[in] == text[at])
		{
			in++;
			at++;
		}
		else if (star != std::string_view::npos)
		{
			in = star + 1;
			at = ++retry;
		}
		else
			return false;
	}
	return pattern.find_first_not_of('*', in) == std::string_view::npos;
}

bool IsSameName(std::string_view one, std::string_view other)
{
	const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
	return std::ranges::equal(one, other, {}, lower, lower);
}

std::string JoinWords(std::span<const std::string> words, std::string_view last)
{
	std::string out;
	for (size_t i = 0; i < words.size(); i++)
	{
		if (i > 0)
			out += i + 1 == words.size() ? std::format(" {} ", last) : ", ";
		out += words[i];
	}
	return out;
}

std::string Suggest(std::string_view written, std::span<const std::string> known)
{
	const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
	const std::string* best = nullptr;
	size_t bestDistance = written.size() / 3 + 1; // Further away it would be a guess.
	for (const std::string& candidate : known)
	{
		// How many letters have to be added, removed, changed or swapped with their neighbour.
		std::vector<size_t> beforeLast, last(candidate.size() + 1), row(candidate.size() + 1);
		for (size_t j = 0; j <= candidate.size(); j++)
			last[j] = j;
		for (size_t i = 1; i <= written.size(); i++)
		{
			row[0] = i;
			for (size_t j = 1; j <= candidate.size(); j++)
			{
				const bool same = lower(written[i - 1]) == lower(candidate[j - 1]);
				row[j] = std::min({last[j] + 1, row[j - 1] + 1, last[j - 1] + (same ? 0 : 1)});
				if (i > 1 && j > 1 && lower(written[i - 1]) == lower(candidate[j - 2]) &&
					lower(written[i - 2]) == lower(candidate[j - 1]))
					row[j] = std::min(row[j], beforeLast[j - 2] + 1);
			}
			beforeLast = last;
			last = row;
		}
		if (last.back() < bestDistance)
		{
			bestDistance = last.back();
			best = &candidate;
		}
	}
	return best ? std::format(" Did you mean '{}'?", *best) : std::string();
}

} // namespace Engine
