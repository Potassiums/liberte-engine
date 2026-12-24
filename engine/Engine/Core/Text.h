#pragma once
// Small helpers for text. All text is UTF-8.
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

// Where the first byte is that is not UTF-8.
std::optional<size_t> FindInvalidUtf8(std::string_view text);
std::string RepairUtf8(std::string_view text); // With a U+FFFD for each byte that belongs to no character.
void AppendUtf8(std::string& out, uint32_t codePoint);

// A decimal number, all of the text, whatever the system's language is. Empty when it is none or cannot be held.
std::optional<double> ParseReal(std::string_view text);

// Whether all of the text is as the pattern says, in which * stands for any text, also for none.
bool MatchesPattern(std::string_view text, std::string_view pattern);

// Whatever the case. Only of the letters A to Z.
bool IsSameName(std::string_view one, std::string_view other);

// "A, B and C"
std::string JoinWords(std::span<const std::string> words, std::string_view last = "and");
// " Did you mean 'Range'?" when one of them is close to what was written, else nothing. Goes at the end of a message.
std::string Suggest(std::string_view written, std::span<const std::string> known);

} // namespace Engine
