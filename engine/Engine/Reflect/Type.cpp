#include "Engine/Reflect/Type.h"

#include <algorithm>
#include <format>
#include <set>

namespace Engine
{

const Field* Type::FindField(std::string_view name) const
{
	const auto found = std::ranges::find(Fields, name, &Field::Name);
	return found == Fields.end() ? nullptr : &*found;
}

bool IsGoodName(std::string_view name)
{
	const auto isLetter = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
	return !name.empty() && isLetter(name[0]) &&
		   std::ranges::all_of(name, [&](char c) { return isLetter(c) || (c >= '0' && c <= '9'); });
}

std::vector<FieldCondition> Detail::ReadConditions(std::string_view text)
{
	// Calls run(piece) for what is between the marks, without the spaces around it.
	const auto split = [](std::string_view whole, char mark, const auto& run)
	{
		while (!whole.empty())
		{
			const size_t end = std::min(whole.find(mark), whole.size());
			std::string_view piece = whole.substr(0, end);
			whole.remove_prefix(std::min(end + 1, whole.size()));
			while (piece.starts_with(' '))
				piece.remove_prefix(1);
			while (piece.ends_with(' '))
				piece.remove_suffix(1);
			run(piece);
		}
	};
	std::vector<FieldCondition> out;
	split(text, ';',
		[&](std::string_view condition)
		{
			const size_t colon = std::min(condition.find(':'), condition.size());
			out.push_back({std::string(condition.substr(0, colon)), {}});
			split(condition.substr(std::min(colon + 1, condition.size())), ',',
				[&](std::string_view value) { out.back().Values.emplace_back(value); });
		});
	return out;
}

// Whether there can be an entity or an asset in it, or something whose meaning is not known.
static bool Names(const Type& type)
{
	if (type.Kind == TypeKind::Entity || type.Kind == TypeKind::Asset || type.Kind == TypeKind::Any)
		return true;
	return (type.Element && Names(*type.Element)) ||
		   std::ranges::any_of(type.Fields, [](const Field& field) { return Names(*field.ValueType); });
}

static Result<void> CheckConditions(const Type& type, const Field& field)
{
	for (const FieldCondition& condition : field.GoesWith)
	{
		const Field* other = type.FindField(condition.Field);
		// What comes first cannot depend on what comes later, so no two can wait for each other.
		if (!other || other >= &field)
			return Error{std::format(
				"{}.{} goes with '{}', which is no field above it", type.Name, field.Name, condition.Field)};
		const Type& kind = *other->ValueType;
		const auto canBe = [&](const std::string& value)
		{
			if (kind.Kind == TypeKind::Bool)
				return value == "true" || value == "false";
			return kind.Kind == TypeKind::Enum &&
				   std::ranges::find(kind.Values, value, &EnumValue::Name) != kind.Values.end();
		};
		if (condition.Values.empty() || !std::ranges::all_of(condition.Values, canBe))
			return Error{
				std::format("{}.{} goes with a value that {} cannot have", type.Name, field.Name, condition.Field)};
	}
	return {};
}

Result<void> CheckType(const Type& type)
{
	if (type.Kind == TypeKind::List)
		return CheckType(*type.Element);
	if (type.Kind == TypeKind::Shared)
	{
		// Nobody looks for them in there.
		if (Names(*type.Element))
			return Error{std::format("{} is shared, so it may name neither entities nor assets", type.Name)};
		return CheckType(*type.Element);
	}
	if (type.Kind != TypeKind::Struct && type.Kind != TypeKind::Enum)
		return {};
	if (!IsGoodName(type.Name))
		return Error{std::format("'{}' is no name for a type: it takes letters and digits, a letter first", type.Name)};

	std::set<std::string> names;
	const auto checkName = [&](const std::string& name) -> Result<void>
	{
		if (!IsGoodName(name))
			return Error{
				std::format("'{}' in {} is no name: it takes letters and digits, a letter first", name, type.Name)};
		if (!names.insert(name).second)
			return Error{std::format("{} has '{}' twice", type.Name, name)};
		return {};
	};
	if (type.Kind == TypeKind::Enum && type.Values.empty())
		return Error{std::format("{} has no values", type.Name)};
	for (const EnumValue& value : type.Values)
		if (const Result<void> good = checkName(value.Name); !good)
			return good;
	for (const Field& field : type.Fields)
	{
		if (const Result<void> good = checkName(field.Name); !good)
			return good;
		if (field.Min > field.Max)
			return Error{std::format("{}.{} has a smallest value above its largest", type.Name, field.Name)};
		if (const Result<void> good = CheckType(*field.ValueType); !good)
			return good;
		const Type& single = field.ValueType->Kind == TypeKind::List ? *field.ValueType->Element : *field.ValueType;
		if ((single.Kind == TypeKind::Asset) == field.AssetKind.empty())
			return Error{std::format(
				"{}.{} has to name a kind of asset, and only a field for assets may", type.Name, field.Name)};
		if (!field.Having.empty() && single.Kind != TypeKind::Entity)
			return Error{std::format("{}.{} is no entity, so it cannot have a component", type.Name, field.Name)};
		if (const Result<void> good = CheckConditions(type, field); !good)
			return good;
	}
	bool mayBeLeftOut = false;
	for (const Field& field : type.Fields)
	{
		if (!type.IsRow)
			break;
		const TypeKind kind = field.ValueType->Kind;
		if (kind == TypeKind::Struct || kind == TypeKind::List || kind == TypeKind::Any || kind == TypeKind::Shared)
			return Error{std::format("{} is a row, so {} may not be a list or an object", type.Name, field.Name)};
		if (field.IsRequired && mayBeLeftOut)
			return Error{std::format("{} is a row, so what is required has to come first", type.Name)};
		mayBeLeftOut = !field.IsRequired;
	}
	for (int version = 1; version < type.Version; version++)
		if (std::ranges::count(type.Upgrades, version, &TypeUpgrade::From) != 1)
			return Error{std::format("{} is at version {}, but there is not exactly one upgrade from version {}",
				type.Name, type.Version, version)};
	return {};
}

} // namespace Engine
