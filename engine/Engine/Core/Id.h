#pragma once
// Names that never change: 64 random bits, written as 16 hexadecimal digits. An entity or asset keeps its id for life,
// so renaming or moving it breaks no reference, and two people can add things without agreeing on numbers.
#include <compare>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace Engine
{

uint64_t RandomBits();

// Tag keeps the ids of different things apart.
template <class Tag>
struct Id
{
	uint64_t Value = 0; // 0: none.

	static Id Make() { return {RandomBits()}; }
	static std::optional<Id> Parse(std::string_view text);
	std::string ToText() const;

	explicit operator bool() const { return Value != 0; }
	auto operator<=>(const Id&) const = default;
};

std::string IdToText(uint64_t value);
std::optional<uint64_t> ParseId(std::string_view text);

template <class Tag>
std::string Id<Tag>::ToText() const
{
	return IdToText(Value);
}

template <class Tag>
std::optional<Id<Tag>> Id<Tag>::Parse(std::string_view text)
{
	const std::optional<uint64_t> value = ParseId(text);
	return value ? std::optional(Id{*value}) : std::nullopt;
}

using EntityId = Id<struct EntityTag>;
using AssetId = Id<struct AssetTag>;

} // namespace Engine

template <class Tag>
struct std::hash<Engine::Id<Tag>>
{
	size_t operator()(Engine::Id<Tag> id) const { return static_cast<size_t>(id.Value); }
};
