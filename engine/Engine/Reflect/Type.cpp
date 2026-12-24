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

// Whether there can be an entity or an asset in it, or something whose meaning is not known.
static bool Names(const Type& type)
{
	if (type.Kind == TypeKind::Entity || type.Kind == TypeKind::Asset || type.Kind == TypeKind::Any)
		return true;
	return (type.Element && Names(*type.Element)) ||
		   std::ranges::any_of(type.Fields, [](const Field& field) { return Names(*field.ValueType); });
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
