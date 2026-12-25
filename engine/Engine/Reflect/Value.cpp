#include "Engine/Reflect/Value.h"

#include "Engine/Core/Text.h"

#include <algorithm>
#include <cassert>
#include <charconv>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <iterator>
#include <optional>

namespace Engine
{

namespace
{

// These functions may be a plugin's. One that throws is an error like any other: whatever the value is for, a scene
// that is opened, say, goes on without it.
Result<void> Guard(const std::string& what, const std::function<Result<void>()>& run)
{
	try
	{
		return run();
	}
	catch (const std::exception& exception)
	{
		return Error{std::format("{} failed by a mistake in its code: {}", what, exception.what())};
	}
	catch (...)
	{
		return Error{std::format("{} failed by a mistake in its code", what)};
	}
}

Result<void> RunCheck(const Type& type, const void* value)
{
	return Guard("the check of " + type.Name, [&] { return type.Check(value); });
}

int64_t LoadInteger(const Type& type, const void* value)
{
	const auto load = [&]<class T>(T number)
	{
		std::memcpy(&number, value, sizeof(T));
		return static_cast<int64_t>(number);
	};
	switch (type.Size)
	{
	case 1:
		return type.IsSigned ? load(int8_t{}) : load(uint8_t{});
	case 2:
		return type.IsSigned ? load(int16_t{}) : load(uint16_t{});
	case 4:
		return type.IsSigned ? load(int32_t{}) : load(uint32_t{});
	default:
		return load(int64_t{});
	}
}

void StoreInteger(const Type& type, void* value, int64_t number)
{
	// Little-endian, as every system this runs on is: the low bytes come first.
	std::memcpy(value, &number, type.Size);
}

std::string DescribeRange(const Type& type, const Field* field)
{
	double low = field ? field->Min : -std::numeric_limits<double>::infinity();
	double high = field ? field->Max : std::numeric_limits<double>::infinity();
	if (type.Kind == TypeKind::Integer)
	{
		if (!type.IsSigned)
			low = std::max(low, 0.0);
		if (type.Size < 4)
		{
			low = std::max(low, static_cast<double>(IntegerRange(type).first));
			high = std::min(high, static_cast<double>(IntegerRange(type).second));
		}
	}
	const auto text = [](double number) { return WriteJson(Json(number), JsonStyle::Compact); };
	if (std::isfinite(low) && std::isfinite(high))
		return std::format(" from {} to {}", text(low), text(high));
	if (std::isfinite(low))
		return std::format(" of at least {}", text(low));
	if (std::isfinite(high))
		return std::format(" of at most {}", text(high));
	return {};
}

std::vector<std::string> NamesOf(const std::vector<Field>& fields)
{
	std::vector<std::string> names;
	for (const Field& field : fields)
		names.push_back(field.Name);
	return names;
}

std::vector<std::string> NamesOf(const std::vector<EnumValue>& values)
{
	std::vector<std::string> names;
	for (const EnumValue& value : values)
		names.push_back(value.Name);
	return names;
}

Error WrongValue(const Type& type, const Json& json, const std::string& name, const Field* field)
{
	return json.ErrorHere(
		std::format("{} has to be {}, not {}", name, DescribeValid(type, field), json.DescribeValue()));
}

bool IsInside(double number, const Field* field)
{
	return !field || (number >= field->Min && number <= field->Max);
}

Result<void> ReadFloats(
	const Type& type, float* out, int count, const Json& json, const std::string& name, const Field* field)
{
	if (!json.IsArray() || json.AsArray().size() != static_cast<size_t>(count))
		return WrongValue(type, json, name, field);
	float numbers[4] = {};
	for (int i = 0; i < count; i++)
	{
		const Json& element = json.AsArray()[i];
		if (!element.IsNumber() || !std::isfinite(static_cast<float>(element.AsReal())) ||
			!IsInside(element.AsReal(), field))
			return element.ErrorHere(std::format("{} has to be {}, but its number {} is {}", name,
				DescribeValid(type, field), i + 1, element.DescribeValue()));
		numbers[i] = static_cast<float>(element.AsReal());
	}
	std::copy_n(numbers, count, out);
	return {};
}

Result<void> ReadRotation(const Type& type, quat& out, const Json& json, const std::string& name)
{
	if (json.IsArray() && json.AsArray().size() == 3)
	{
		vec3 degrees;
		if (const Result<void> good = ReadFloats(type, &degrees.x, 3, json, name, nullptr); !good)
			return good;
		out = FromEulerDegrees(degrees);
		return {};
	}
	vec4 q;
	if (const Result<void> good = ReadFloats(type, &q.x, 4, json, name, nullptr); !good)
		return good;
	const float length = glm::length(q);
	if (length < 1e-6f)
		return json.ErrorHere(
			std::format("{} is no rotation: all four numbers are 0. No rotation is [0, 0, 0, 1]", name));
	// One that is as good as normalized stays as it is, so that saving what was loaded gives the same file.
	if (std::abs(length - 1.0f) > 1e-5f)
		q /= length;
	out = quat(q.w, q.x, q.y, q.z);
	return {};
}

Result<void> CheckAndSet(const Type& type, void* value, AnyValue& read, const Json& json, const std::string& name)
{
	if (type.Check)
		if (const Result<void> good = RunCheck(type, read.Data()); !good)
			return json.ErrorHere(std::format("{}: {}", name, good.GetError().Message));
	type.MoveAssign(value, read.Data());
	return {};
}

Result<void> ReadRow(const Type& type, void* value, const Json& json, const std::string& name)
{
	const Json::Array& values = json.AsArray();
	const auto required = static_cast<size_t>(std::ranges::count(type.Fields, true, &Field::IsRequired));
	if (values.size() < required || values.size() > type.Fields.size())
		return json.ErrorHere(
			std::format("{} has {} values. It has to be {}", name, values.size(), DescribeValid(type)));
	AnyValue read(type);
	for (size_t i = 0; i < values.size(); i++)
	{
		const Field& field = type.Fields[i];
		if (const Result<void> good = FromJson(*field.ValueType, static_cast<std::byte*>(read.Data()) + field.Offset,
				values[i], name + "." + field.Name, &field);
			!good)
			return good;
	}
	return CheckAndSet(type, value, read, json, name);
}

Json WriteRow(const Type& type, const void* value)
{
	const AnyValue defaults(type);
	const auto at = [](const void* whole, const Field& field)
	{ return static_cast<const std::byte*>(whole) + field.Offset; };
	size_t count = type.Fields.size();
	for (; count > 0; count--)
		if (const Field& field = type.Fields[count - 1];
			field.IsRequired || !AreEqual(*field.ValueType, at(value, field), at(defaults.Data(), field)))
			break;
	Json out = Json::MakeArray();
	out.AsArray().reserve(count);
	for (size_t i = 0; i < count; i++)
		out.Append(ToJson(*type.Fields[i].ValueType, at(value, type.Fields[i])));
	return out;
}

Result<void> ReadStruct(const Type& type, void* value, const Json& json, const std::string& name)
{
	if (type.IsRow && json.IsArray())
		return ReadRow(type, value, json, name);
	if (!json.IsObject())
		return WrongValue(type, json, name, nullptr);
	for (const Json::Member& member : json.AsObject())
		if (!type.FindField(member.Name))
		{
			const std::vector<std::string> known = NamesOf(type.Fields);
			return member.Value.ErrorHere(std::format("{} has no field '{}'.{} It has {}", name, member.Name,
				Suggest(member.Name, known), known.empty() ? "none" : JoinWords(known)));
		}
	AnyValue read(type);
	for (const Field& field : type.Fields)
	{
		const std::string fieldName = name + "." + field.Name;
		if (const Json* member = json.Find(field.Name))
		{
			void* target = static_cast<std::byte*>(read.Data()) + field.Offset;
			if (const Result<void> good = FromJson(*field.ValueType, target, *member, fieldName, &field); !good)
				return good;
		}
		else if (field.IsRequired)
			return json.ErrorHere(
				std::format("{} is missing. It has to be {}", fieldName, DescribeValid(*field.ValueType, &field)));
	}
	return CheckAndSet(type, value, read, json, name);
}

// Runs the Check of a struct and of all structs in it.
Result<void> CheckAll(const Type& type, const void* value, const std::string& name)
{
	if (type.Kind == TypeKind::List)
	{
		for (size_t i = 0; i < type.ListCount(value); i++)
			if (const Result<void> good =
					CheckAll(*type.Element, type.ListAt(const_cast<void*>(value), i), std::format("{}[{}]", name, i));
				!good)
				return good;
		return {};
	}
	if (type.Kind != TypeKind::Struct) // What is shared was checked when it was put there.
		return {};
	for (const Field& field : type.Fields)
		if (const Result<void> good = CheckAll(
				*field.ValueType, static_cast<const std::byte*>(value) + field.Offset, name + "." + field.Name);
			!good)
			return good;
	if (type.Check)
		if (const Result<void> good = RunCheck(type, value); !good)
			return Error{std::format("{}: {}", name, good.GetError().Message)};
	return {};
}

} // namespace

std::pair<int64_t, int64_t> IntegerRange(const Type& type)
{
	const int bits = static_cast<int>(type.Size) * 8;
	if (bits == 64)
		return {type.IsSigned ? std::numeric_limits<int64_t>::min() : 0, std::numeric_limits<int64_t>::max()};
	return type.IsSigned ? std::pair(-(int64_t{1} << (bits - 1)), (int64_t{1} << (bits - 1)) - 1)
						 : std::pair(int64_t{0}, (int64_t{1} << bits) - 1);
}

std::string DescribeValid(const Type& type, const Field* field)
{
	const std::string unit = field && !field->Unit.empty() ? std::format(" ({})", field->Unit) : "";
	switch (type.Kind)
	{
	case TypeKind::Bool:
		return "true or false";
	case TypeKind::Integer:
		return "a whole number" + DescribeRange(type, field) + unit;
	case TypeKind::Real:
		return "a number" + DescribeRange(type, field) + unit;
	case TypeKind::String:
		return "a text";
	case TypeKind::Vector:
		return std::format("a list of {} numbers", type.Count) +
			   (field && field->IsColor ? " (red, green, blue" + std::string(type.Count == 4 ? ", opacity)" : ")")
										: "") +
			   (DescribeRange(type, field).empty() ? "" : ", each" + DescribeRange(type, field)) + unit;
	case TypeKind::Rotation:
		return "a rotation: three numbers (degrees around X, Y and Z) or four (a quaternion x, y, z, w)";
	case TypeKind::Entity:
		return "the id of an entity (16 hexadecimal digits) or null";
	case TypeKind::Asset:
		return std::format("the id of an asset{} (16 hexadecimal digits) or null",
			field && field->AssetKind != AnyAssetKind ? " of the kind " + field->AssetKind : "");
	case TypeKind::Any:
		return "any value";
	case TypeKind::Enum:
		return "one of " + JoinWords(NamesOf(type.Values), "or");
	case TypeKind::List:
		return "a list, each element " + DescribeValid(*type.Element, field);
	case TypeKind::Struct:
	{
		const std::vector<std::string> names = NamesOf(type.Fields);
		if (type.IsRow)
			return std::format("a list with {}, in this order; those at its end may be left out", JoinWords(names));
		return names.empty() ? "an empty object" : "an object with " + JoinWords(names);
	}
	case TypeKind::Shared:
		return DescribeValid(*type.Element, field);
	}
	return {};
}

Json ToJson(const Type& type, const void* value)
{
	switch (type.Kind)
	{
	case TypeKind::Bool:
		return *static_cast<const bool*>(value);
	case TypeKind::Integer:
		return LoadInteger(type, value);
	case TypeKind::Real:
		return type.Size == sizeof(float) ? Json(*static_cast<const float*>(value))
										  : Json(*static_cast<const double*>(value));
	case TypeKind::String:
		return *static_cast<const std::string*>(value);
	case TypeKind::Vector:
	{
		Json out = Json::MakeArray();
		for (int i = 0; i < type.Count; i++)
			out.Append(static_cast<const float*>(value)[i]);
		return out;
	}
	case TypeKind::Rotation:
	{
		const quat& q = *static_cast<const quat*>(value);
		return Json::MakeArray({q.x, q.y, q.z, q.w});
	}
	case TypeKind::Entity:
	{
		const EntityId id = *static_cast<const EntityId*>(value);
		return id ? Json(id.ToText()) : Json();
	}
	case TypeKind::Asset:
	{
		const AssetId id = *static_cast<const AssetId*>(value);
		return id ? Json(id.ToText()) : Json();
	}
	case TypeKind::Any:
		return *static_cast<const Json*>(value);
	case TypeKind::Enum:
	{
		const int64_t number = LoadInteger(type, value);
		for (const EnumValue& candidate : type.Values)
			if (candidate.Value == number)
				return candidate.Name;
		return number;
	}
	case TypeKind::List:
	{
		Json out = Json::MakeArray();
		const size_t count = type.ListCount(value);
		out.AsArray().reserve(count);
		for (size_t i = 0; i < count; i++)
			out.Append(ToJson(*type.Element, type.ListAt(const_cast<void*>(value), i)));
		return out;
	}
	case TypeKind::Struct:
	{
		if (type.IsRow)
			return WriteRow(type, value);
		Json out = Json::MakeObject();
		out.AsObject().reserve(type.Fields.size());
		for (const Field& field : type.Fields)
			out.AsObject().push_back(
				{field.Name, ToJson(*field.ValueType, static_cast<const std::byte*>(value) + field.Offset)});
		return out;
	}
	case TypeKind::Shared:
		return ToJson(*type.Element, type.LookInto(value));
	}
	return {};
}

static std::string KeyOf(const Field& list, const void* element)
{
	const Field* const key = list.ValueType->Element->FindField(list.KeyedBy);
	assert(key && (key->ValueType->Kind == TypeKind::String || key->ValueType->Kind == TypeKind::Asset));
	const Json text = ToJson(*key->ValueType, static_cast<const std::byte*>(element) + key->Offset);
	return text.IsString() ? text.AsString() : "";
}

// Those of a list that is a set: written in another order they are still the same.
static void SortByKeys(const Field& list, void* value)
{
	const Type &all = *list.ValueType, &element = *all.Element;
	const size_t count = all.ListCount(value);
	std::vector<std::pair<std::string, size_t>> keys;
	for (size_t i = 0; i < count; i++)
		keys.emplace_back(KeyOf(list, all.ListAt(value, i)), i);
	if (std::ranges::is_sorted(keys))
		return;
	std::ranges::sort(keys);
	AnyValue sorted(all);
	all.ListResize(sorted.Data(), count);
	for (size_t i = 0; i < count; i++)
		element.MoveAssign(all.ListAt(sorted.Data(), i), all.ListAt(value, keys[i].second));
	all.MoveAssign(value, sorted.Data());
}

Result<void> FromJson(const Type& type, void* value, const Json& json, const std::string& name, const Field* field)
{
	switch (type.Kind)
	{
	case TypeKind::Bool:
		if (!json.IsBool())
			return WrongValue(type, json, name, field);
		*static_cast<bool*>(value) = json.AsBool();
		return {};
	case TypeKind::Integer:
	{
		if (!json.IsNumber() || json.AsReal() != std::floor(json.AsReal()) || std::abs(json.AsReal()) > 9.3e18)
			return WrongValue(type, json, name, field);
		const int64_t number = json.IsInteger() ? json.AsInteger() : static_cast<int64_t>(json.AsReal());
		const auto [low, high] = IntegerRange(type);
		if (number < low || number > high || !IsInside(static_cast<double>(number), field))
			return WrongValue(type, json, name, field);
		StoreInteger(type, value, number);
		return {};
	}
	case TypeKind::Real:
	{
		if (!json.IsNumber() || !IsInside(json.AsReal(), field))
			return WrongValue(type, json, name, field);
		if (type.Size == sizeof(double))
			*static_cast<double*>(value) = json.AsReal();
		else if (const float number = static_cast<float>(json.AsReal()); std::isfinite(number))
			*static_cast<float*>(value) = number;
		else
			return WrongValue(type, json, name, field);
		return {};
	}
	case TypeKind::String:
		if (!json.IsString())
			return WrongValue(type, json, name, field);
		*static_cast<std::string*>(value) = json.AsString();
		return {};
	case TypeKind::Vector:
		return ReadFloats(type, static_cast<float*>(value), type.Count, json, name, field);
	case TypeKind::Rotation:
		return ReadRotation(type, *static_cast<quat*>(value), json, name);
	case TypeKind::Entity:
	case TypeKind::Asset:
	{
		const std::optional<uint64_t> id = json.IsNull()     ? std::optional<uint64_t>(0)
										   : json.IsString() ? ParseId(json.AsString())
															 : std::nullopt;
		if (!id)
			return WrongValue(type, json, name, field);
		if (type.Kind == TypeKind::Entity)
			*static_cast<EntityId*>(value) = {*id};
		else
			*static_cast<AssetId*>(value) = {*id};
		return {};
	}
	case TypeKind::Any:
		*static_cast<Json*>(value) = json;
		return {};
	case TypeKind::Enum:
	{
		if (json.IsString())
			for (const EnumValue& candidate : type.Values)
				if (candidate.Name == json.AsString())
				{
					StoreInteger(type, value, candidate.Value);
					return {};
				}
		Error error = WrongValue(type, json, name, field);
		if (json.IsString())
			error.Message += "." + Suggest(json.AsString(), NamesOf(type.Values));
		return error;
	}
	case TypeKind::List:
	{
		if (!json.IsArray())
			return WrongValue(type, json, name, field);
		AnyValue read(type);
		type.ListResize(read.Data(), json.AsArray().size());
		for (size_t i = 0; i < json.AsArray().size(); i++)
			if (const Result<void> good = FromJson(*type.Element, type.ListAt(read.Data(), i), json.AsArray()[i],
					std::format("{}[{}]", name, i), field);
				!good)
				return good;
		if (field && field->IsSet && field->ValueType == &type)
			SortByKeys(*field, read.Data());
		type.MoveAssign(value, read.Data());
		return {};
	}
	case TypeKind::Struct:
		return ReadStruct(type, value, json, name);
	case TypeKind::Shared:
	{
		AnyValue read(*type.Element);
		if (const Result<void> good = FromJson(*type.Element, read.Data(), json, name, field); !good)
			return good;
		type.PutInto(value, read.Data());
		return {};
	}
	}
	return {};
}

// Brings an object that was written as an older version to the present one.
static Result<Json> Upgraded(const Type& type, int version, const Json& json, const std::string& name)
{
	if (version > type.Version)
		return json.ErrorHere(std::format(
			"{} was written by a newer version ({}; this program knows up to {})", name, version, type.Version));
	if (version < 1 || !json.IsObject())
		return json.ErrorHere(std::format("{} has version {} and is {}", name, version, json.DescribeValue()));
	Json fields = json;
	for (; version < type.Version; version++)
		if (const Result<void> good = Guard(std::format("the upgrade of {} from version {}", type.Name, version),
				[&]
				{
					std::ranges::find(type.Upgrades, version, &TypeUpgrade::From)->Run(fields);
					return Result<void>();
				});
			!good)
			return json.ErrorHere(good.GetError().Message);
	return fields;
}

Result<void> FromVersionedJson(const Type& type, void* value, int version, const Json& json, const std::string& name)
{
	if (version == type.Version)
		return FromJson(type, value, json, name);
	const Result<Json> fields = Upgraded(type, version, json, name);
	return fields ? FromJson(type, value, *fields, name) : fields.GetError();
}

// --- elements of lists that have keys ---

static bool HasKeys(const ValueRef& at)
{
	return at.Limits && at.Limits->ValueType == at.ValueType && !at.Limits->KeyedBy.empty();
}

static std::optional<size_t> FindKey(const ValueRef& list, std::string_view key)
{
	for (size_t i = 0; i < list.ValueType->ListCount(list.Value); i++)
		if (KeyOf(*list.Limits, list.ValueType->ListAt(list.Value, i)) == key)
			return i;
	return {};
}

static std::optional<size_t> ReadIndex(std::string_view digits)
{
	size_t index = 0;
	const auto [stop, error] = std::from_chars(digits.data(), digits.data() + digits.size(), index);
	const bool isIndex = !digits.empty() && error == std::errc() && stop == digits.data() + digits.size();
	return isIndex ? std::optional(index) : std::nullopt;
}

// Nothing: a path could not name each of them.
static std::optional<std::vector<std::string>> KeysOf(const Field& list, const void* value)
{
	std::vector<std::string> keys;
	for (size_t i = 0; i < list.ValueType->ListCount(value); i++)
	{
		std::string key = KeyOf(list, list.ValueType->ListAt(const_cast<void*>(value), i));
		if (key.empty() || key.find_first_of("[]") != std::string::npos || ReadIndex(key) ||
			std::ranges::find(keys, key) != keys.end())
			return {};
		keys.push_back(std::move(key));
	}
	return keys;
}

// Makes, changes or takes away the element that a path names by its key. False: the path does nothing of the kind.
static Result<bool> SetKeyed(
	const Type& type, void* value, const std::string& path, const Json& json, const std::string& name)
{
	const size_t open = path.rfind('[');
	if (open == std::string::npos || !path.ends_with(']'))
		return false;
	const std::string key = path.substr(open + 1, path.size() - open - 2);
	const Result<ValueRef> list = FindValue(type, value, std::string_view(path).substr(0, open), name);
	if (!list || !HasKeys(*list) || key.empty())
		return false; // Whoever goes the whole path says what is wrong with it.
	const Type &all = *list->ValueType, &element = *all.Element;
	const std::optional<size_t> found = FindKey(*list, key);
	if (!found && ReadIndex(key))
		return false;
	const size_t count = all.ListCount(list->Value);
	if (json.IsNull())
	{
		if (found)
		{
			for (size_t i = *found; i + 1 < count; i++)
				element.MoveAssign(all.ListAt(list->Value, i), all.ListAt(list->Value, i + 1));
			all.ListResize(list->Value, count - 1);
		}
		return true;
	}
	AnyValue made(element);
	const std::string called = std::format("{}.{}", name, path);
	if (const Result<void> good = FromJson(element, made.Data(), json, called); !good)
		return good.GetError();
	if (const std::string other = KeyOf(*list->Limits, made.Data()); other != key)
		return json.ErrorHere(
			std::format("{} has '{}' as its {}, which has to be '{}'", called, other, list->Limits->KeyedBy, key));
	size_t place = found.value_or(count);
	if (!found)
	{
		all.ListResize(list->Value, count + 1);
		for (; list->Limits->IsSet && place > 0 && KeyOf(*list->Limits, all.ListAt(list->Value, place - 1)) > key;
			place--)
			element.MoveAssign(all.ListAt(list->Value, place), all.ListAt(list->Value, place - 1));
	}
	element.MoveAssign(all.ListAt(list->Value, place), made.Data());
	return true;
}

Result<void> SetFields(const Type& type, void* value, const Json& values, const std::string& name)
{
	if (!values.IsObject())
		return values.ErrorHere(std::format(
			"the new values of {} have to be an object with paths and values, not {}", name, values.DescribeValue()));
	AnyValue changed(type, value);
	for (const auto& [path, newValue] : values.AsObject())
	{
		if (const Result<bool> isSet = SetKeyed(type, changed.Data(), path, newValue, name); !isSet)
			return isSet.GetError();
		else if (*isSet)
			continue;
		const Result<ValueRef> field = FindValue(type, changed.Data(), path, name);
		if (!field)
			return newValue.ErrorHere(field.GetError().Message);
		const std::string fieldName = std::format("{}{}{}", name, path.empty() || path[0] == '[' ? "" : ".", path);
		if (const Result<void> good = FromJson(*field->ValueType, field->Value, newValue, fieldName, field->Limits);
			!good)
			return good;
	}
	if (const Result<void> good = CheckAll(type, changed.Data(), name); !good)
		return values.ErrorHere(good.GetError().Message);
	type.MoveAssign(value, changed.Data());
	return {};
}

bool AreEqual(const Type& type, const void* a, const void* b)
{
	switch (type.Kind)
	{
	case TypeKind::Bool:
	case TypeKind::Integer:
	case TypeKind::Entity:
	case TypeKind::Asset:
	case TypeKind::Enum:
		return std::memcmp(a, b, type.Size) == 0;
	case TypeKind::Real:
		return type.Size == sizeof(float) ? *static_cast<const float*>(a) == *static_cast<const float*>(b)
										  : *static_cast<const double*>(a) == *static_cast<const double*>(b);
	case TypeKind::String:
		return *static_cast<const std::string*>(a) == *static_cast<const std::string*>(b);
	case TypeKind::Vector:
	case TypeKind::Rotation:
		return std::equal(static_cast<const float*>(a), static_cast<const float*>(a) + type.Size / sizeof(float),
			static_cast<const float*>(b));
	case TypeKind::Any:
		return *static_cast<const Json*>(a) == *static_cast<const Json*>(b);
	case TypeKind::List:
	{
		const size_t count = type.ListCount(a);
		if (count != type.ListCount(b))
			return false;
		for (size_t i = 0; i < count; i++)
			if (!AreEqual(*type.Element, type.ListAt(const_cast<void*>(a), i), type.ListAt(const_cast<void*>(b), i)))
				return false;
		return true;
	}
	case TypeKind::Struct:
		for (const Field& field : type.Fields)
			if (!AreEqual(*field.ValueType, static_cast<const std::byte*>(a) + field.Offset,
					static_cast<const std::byte*>(b) + field.Offset))
				return false;
		return true;
	case TypeKind::Shared:
	{
		const void *inA = type.LookInto(a), *inB = type.LookInto(b);
		return inA == inB || AreEqual(*type.Element, inA, inB);
	}
	}
	return false;
}

Result<ValueRef> FindValue(const Type& type, void* value, std::string_view path, const std::string& name)
{
	ValueRef at = {&type, value, nullptr};
	std::string soFar = name;
	while (!path.empty())
	{
		if (path[0] == '[')
		{
			const size_t end = path.find(']');
			const std::string_view inside = path.substr(1, end == std::string_view::npos ? 0 : end - 1);
			const std::optional<size_t> keyed = HasKeys(at) ? FindKey(at, inside) : std::nullopt,
										index = keyed ? keyed : ReadIndex(inside);
			if (!index && HasKeys(at) && !inside.empty())
				return Error{std::format("{} has no element with the {} '{}'", soFar, at.Limits->KeyedBy, inside)};
			if (!index)
				return Error{std::format("'{}' after {} is no index. An index looks like [2]", path, soFar)};
			if (at.ValueType->Kind != TypeKind::List)
				return Error{std::format("{} is not a list: it is {}", soFar, DescribeValid(*at.ValueType, at.Limits))};
			const size_t count = at.ValueType->ListCount(at.Value);
			if (*index >= count)
				return Error{
					std::format("{} has {} elements, so there is no [{}]. The first is [0]", soFar, count, *index)};
			at.Value = at.ValueType->ListAt(at.Value, *index);
			at.ValueType = at.ValueType->Element;
			soFar += std::format("[{}]", inside);
			path.remove_prefix(end + 1);
			if (path.starts_with('.') && path.size() > 1)
				path.remove_prefix(1);
			else if (!path.empty() && path[0] != '[')
				return Error{std::format("'{}' after {} is neither .Name nor [index]", path, soFar)};
			continue;
		}
		const size_t end = std::min(path.find_first_of(".["), path.size());
		const std::string_view part = path.substr(0, end);
		if (at.ValueType->Kind == TypeKind::Struct)
		{
			const Field* field = at.ValueType->FindField(part);
			if (!field)
			{
				const std::vector<std::string> known = NamesOf(at.ValueType->Fields);
				return Error{std::format("{} has no field '{}'.{} It has {}", soFar, part, Suggest(part, known),
					known.empty() ? "none" : JoinWords(known))};
			}
			at = {field->ValueType, static_cast<std::byte*>(at.Value) + field->Offset, field};
		}
		else if (at.ValueType->Kind == TypeKind::Vector)
		{
			const bool isColor = at.Limits && at.Limits->IsColor;
			const std::string_view letters = std::string_view(isColor ? "rgba" : "xyzw").substr(0, at.ValueType->Count);
			const size_t index = part.size() == 1 ? letters.find(part[0]) : std::string_view::npos;
			if (index == std::string_view::npos)
				return Error{std::format("{} has no part '{}'. Its parts are {}", soFar, part, letters)};
			at = {&TypeOf<float>(), static_cast<float*>(at.Value) + index, at.Limits};
		}
		else if (at.ValueType->Kind == TypeKind::Shared)
			return Error{std::format("{} can only be read and changed as a whole, so '{}' leads nowhere", soFar, part)};
		else
			return Error{
				std::format("{} has no part '{}': it is {}", soFar, part, DescribeValid(*at.ValueType, at.Limits))};
		soFar += std::format(".{}", part);
		path.remove_prefix(end);
		if (path == ".")
			return Error{std::format("the path ends after the '.' behind {}", soFar)};
		if (path.starts_with('.'))
			path.remove_prefix(1);
	}
	return at;
}

// Each element of it can be another one by itself.
static bool HasSeparateElements(const Field& field)
{
	if (field.IsWhole || !field.KeyedBy.empty() || field.ValueType->Kind != TypeKind::List)
		return false;
	const Type& element = *field.ValueType->Element;
	return (element.Kind == TypeKind::Struct && !element.IsRow) || element.Kind == TypeKind::String ||
		   element.Kind == TypeKind::Entity || element.Kind == TypeKind::Asset;
}

static void AddChanges(const Type& type, const void* before, const void* now, const std::string& path, Json& out);

// False: it can only be said of the whole list.
static bool AddKeyedChanges(const Field& field, const void* before, const void* now, const std::string& at, Json& out)
{
	const std::optional<std::vector<std::string>> were = KeysOf(field, before), are = KeysOf(field, now);
	if (!were || !are)
		return false;
	const auto isIn = [](const std::vector<std::string>& keys, const std::string& key)
	{ return std::ranges::find(keys, key) != keys.end(); };
	if (!field.IsSet)
	{
		// What SetFields makes of it has new ones at the end.
		std::vector<std::string> made = *were;
		std::erase_if(made, [&](const std::string& key) { return !isIn(*are, key); });
		std::ranges::copy_if(*are, std::back_inserter(made), [&](const std::string& key) { return !isIn(*were, key); });
		if (made != *are)
			return false;
	}
	const Type &list = *field.ValueType, &element = *list.Element;
	for (const std::string& key : *were)
		if (!isIn(*are, key))
			out.Set(std::format("{}[{}]", at, key), Json());
	for (size_t i = 0; i < are->size(); i++)
	{
		const std::string& key = (*are)[i];
		const void* const to = list.ListAt(const_cast<void*>(now), i);
		const size_t from = static_cast<size_t>(std::ranges::find(*were, key) - were->begin());
		const void* const was = from < were->size() ? list.ListAt(const_cast<void*>(before), from) : nullptr;
		if (was && AreEqual(element, was, to))
			continue;
		if (was && !field.IsSet)
			AddChanges(element, was, to, std::format("{}[{}].", at, key), out);
		else
			out.Set(std::format("{}[{}]", at, key), ToJson(element, to));
	}
	return true;
}

static void AddChanges(const Type& type, const void* before, const void* now, const std::string& path, Json& out)
{
	for (const Field& field : type.Fields)
	{
		const void* const was = static_cast<const std::byte*>(before) + field.Offset;
		const void* const is = static_cast<const std::byte*>(now) + field.Offset;
		const Type& inner = *field.ValueType;
		if (AreEqual(inner, was, is))
			continue;
		const std::string at = path + field.Name;
		if (inner.Kind == TypeKind::Struct && !inner.IsRow)
			AddChanges(inner, was, is, at + ".", out);
		else if (!field.KeyedBy.empty() && AddKeyedChanges(field, was, is, at, out))
			continue;
		else if (HasSeparateElements(field) && inner.ListCount(was) == inner.ListCount(is))
			for (size_t i = 0; i < inner.ListCount(is); i++)
			{
				const Type& element = *inner.Element;
				const void* const from = inner.ListAt(const_cast<void*>(was), i);
				const void* const to = inner.ListAt(const_cast<void*>(is), i);
				if (AreEqual(element, from, to))
					continue;
				if (element.Kind == TypeKind::Struct)
					AddChanges(element, from, to, std::format("{}[{}].", at, i), out);
				else
					out.Set(std::format("{}[{}]", at, i), ToJson(element, to));
			}
		else
			out.Set(at, ToJson(inner, is));
	}
}

Json FindChanges(const Type& type, const void* before, const void* now)
{
	assert(type.Kind == TypeKind::Struct);
	Json out = Json::MakeObject();
	AddChanges(type, before, now, {}, out);
	return out;
}

Result<Json> UpgradeChanges(const Type& type, int version, const Json& changes, const std::string& name)
{
	if (version == type.Version)
		return changes;
	if (!changes.IsObject())
		return changes.ErrorHere(std::format("{} has to be an object, not {}", name, changes.DescribeValue()));
	Json whole = Json::MakeObject(), paths = Json::MakeObject();
	for (const Json::Member& change : changes.AsObject())
		(change.Name.find_first_of(".[") == std::string::npos ? whole : paths).Set(change.Name, change.Value);
	const Result<Json> upgraded = Upgraded(type, version, whole, name);
	// What an upgrade adds to every value, even to one with nothing in it, was not changed by anybody.
	const Result<Json> nothing = Upgraded(type, version, Json::MakeObject(), name);
	if (!upgraded || !nothing)
		return upgraded ? nothing.GetError() : upgraded.GetError();
	Json out = Json::MakeObject();
	for (const Json::Member& change : upgraded->AsObject())
		if (const Json* added = nothing->Find(change.Name); !added || !(*added == change.Value))
			out.Set(change.Name, change.Value);
	for (const Json::Member& change : paths.AsObject())
		out.Set(change.Name, change.Value);
	return out;
}

bool Counts(const Type& type, const Field& field, const void* value)
{
	return std::ranges::all_of(field.GoesWith,
		[&](const FieldCondition& condition)
		{
			const Field& other = *type.FindField(condition.Field);
			if (!Counts(type, other, value))
				return false;
			const Json now = ToJson(*other.ValueType, static_cast<const std::byte*>(value) + other.Offset);
			const std::string text = now.IsBool() ? now.AsBool() ? "true" : "false" : now.AsString();
			return std::ranges::find(condition.Values, text) != condition.Values.end();
		});
}

bool CanNameEntities(const Type& type)
{
	switch (type.Kind)
	{
	case TypeKind::Entity:
		return true;
	case TypeKind::List:
		return CanNameEntities(*type.Element);
	case TypeKind::Struct:
		return std::ranges::any_of(type.Fields, [](const Field& field) { return CanNameEntities(*field.ValueType); });
	default:
		return false;
	}
}

void ForEachEntityId(const Type& type, void* value, const std::function<void(EntityId&)>& run)
{
	if (type.Kind == TypeKind::Entity)
		run(*static_cast<EntityId*>(value));
	else if (type.Kind == TypeKind::List && CanNameEntities(*type.Element)) // Not each of a map's thousands of tiles.
		for (size_t i = 0; i < type.ListCount(value); i++)
			ForEachEntityId(*type.Element, type.ListAt(value, i), run);
	else if (type.Kind == TypeKind::Struct)
		for (const Field& field : type.Fields)
			ForEachEntityId(*field.ValueType, static_cast<std::byte*>(value) + field.Offset, run);
}

Result<void> CheckAssets(const Type& type, const void* value,
	const std::function<Result<void>(AssetId id, const std::string& kind)>& check, const std::string& name,
	const Field* field)
{
	if (type.Kind == TypeKind::Asset)
	{
		const AssetId id = *static_cast<const AssetId*>(value);
		if (!id || !field)
			return {};
		const Result<void> good = check(id, field->AssetKind);
		return good ? good : Error{std::format("{}: {}", name, good.GetError().Message)};
	}
	if (type.Kind == TypeKind::List)
		for (size_t i = 0; i < type.ListCount(value); i++)
			if (const Result<void> good = CheckAssets(*type.Element, type.ListAt(const_cast<void*>(value), i), check,
					std::format("{}[{}]", name, i), field);
				!good)
				return good;
	if (type.Kind == TypeKind::Struct)
		for (const Field& each : type.Fields)
			if (const Result<void> good = CheckAssets(*each.ValueType,
					static_cast<const std::byte*>(value) + each.Offset, check, name + "." + each.Name, &each);
				!good)
				return good;
	return {};
}

AnyValue::AnyValue(const Type& type)
	: m_Type(&type),
	  m_Memory(static_cast<std::byte*>(::operator new(type.Size, std::align_val_t(type.Alignment))),
		  Free{std::align_val_t(type.Alignment)})
{
	type.Construct(m_Memory.get());
}

AnyValue::AnyValue(const Type& type, const void* copyFrom)
	: m_Type(&type),
	  m_Memory(static_cast<std::byte*>(::operator new(type.Size, std::align_val_t(type.Alignment))),
		  Free{std::align_val_t(type.Alignment)})
{
	type.CopyConstruct(m_Memory.get(), copyFrom);
}

AnyValue& AnyValue::operator=(AnyValue&& other)
{
	std::swap(m_Type, other.m_Type);
	std::swap(m_Memory, other.m_Memory);
	return *this;
}

AnyValue::~AnyValue()
{
	if (m_Memory)
		m_Type->Destroy(m_Memory.get());
}

} // namespace Engine
