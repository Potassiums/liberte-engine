#include "Engine/Reflect/Schema.h"

#include "Engine/Reflect/Value.h"

#include <cmath>
#include <format>

namespace Engine
{

namespace
{

void AddRange(Json& schema, double low, double high)
{
	if (std::isfinite(low))
		schema.Set("minimum", low);
	if (std::isfinite(high))
		schema.Set("maximum", high);
}

Json MakeStruct(const Type& type)
{
	const AnyValue defaults(type);
	Json properties = Json::MakeObject(), required = Json::MakeArray();
	for (const Field& field : type.Fields)
	{
		Json schema = MakeSchema(*field.ValueType, &field);
		if (field.IsRequired)
			required.Append(field.Name);
		else
			schema.Set(
				"default", ToJson(*field.ValueType, static_cast<const std::byte*>(defaults.Data()) + field.Offset));
		properties.Set(field.Name, std::move(schema));
	}
	Json out = Json::MakeObject({{"type", "object"}});
	if (!type.Note.empty())
		out.Set("description", type.Note);
	out.Set("properties", std::move(properties));
	if (!required.AsArray().empty())
		out.Set("required", std::move(required));
	out.Set("additionalProperties", false);
	return out;
}

Json MakeRow(const Type& type)
{
	Json items = Json::MakeArray();
	int required = 0;
	for (const Field& field : type.Fields)
	{
		Json schema = MakeSchema(*field.ValueType, &field);
		schema.Set("title", field.Name);
		items.Append(std::move(schema));
		required += field.IsRequired;
	}
	Json out = Json::MakeObject({{"type", "array"}});
	if (!type.Note.empty())
		out.Set("description", type.Note);
	out.Set("prefixItems", std::move(items));
	out.Set("items", false);
	out.Set("minItems", required);
	return out;
}

Json MakeWithoutNote(const Type& type, const Field* field)
{
	const double low = field ? field->Min : -std::numeric_limits<double>::infinity();
	const double high = field ? field->Max : std::numeric_limits<double>::infinity();
	switch (type.Kind)
	{
	case TypeKind::Bool:
		return Json::MakeObject({{"type", "boolean"}});
	case TypeKind::Integer:
	{
		Json out = Json::MakeObject({{"type", "integer"}});
		const auto [least, most] = IntegerRange(type);
		// The limits of 64 bits are no use to anybody and don't survive being read as a double.
		AddRange(out, type.Size == 8 && type.IsSigned ? low : std::max(low, static_cast<double>(least)),
			type.Size == 8 ? high : std::min(high, static_cast<double>(most)));
		return out;
	}
	case TypeKind::Real:
	{
		Json out = Json::MakeObject({{"type", "number"}});
		AddRange(out, low, high);
		return out;
	}
	case TypeKind::String:
		return Json::MakeObject({{"type", "string"}});
	case TypeKind::Vector:
	{
		Json number = Json::MakeObject({{"type", "number"}});
		AddRange(number, low, high);
		return Json::MakeObject(
			{{"type", "array"}, {"items", std::move(number)}, {"minItems", type.Count}, {"maxItems", type.Count}});
	}
	case TypeKind::Rotation:
		return Json::MakeObject(
			{{"type", "array"}, {"items", Json::MakeObject({{"type", "number"}})}, {"minItems", 3}, {"maxItems", 4}});
	case TypeKind::Entity:
	case TypeKind::Asset:
		return Json::MakeObject({{"type", Json::MakeArray({"string", "null"})}, {"pattern", "^[0-9a-fA-F]{16}$"}});
	case TypeKind::Any:
		return Json::MakeObject();
	case TypeKind::Enum:
	{
		Json names = Json::MakeArray();
		for (const EnumValue& value : type.Values)
			names.Append(value.Name);
		return Json::MakeObject({{"type", "string"}, {"enum", std::move(names)}});
	}
	case TypeKind::List:
		return Json::MakeObject({{"type", "array"}, {"items", MakeSchema(*type.Element, field)}});
	case TypeKind::Struct:
		return type.IsRow ? MakeRow(type) : MakeStruct(type);
	case TypeKind::Shared:
		return MakeSchema(*type.Element, field);
	}
	return {};
}

// "Counts only with Kind Hinge or Slider"
std::string DescribeConditions(const Field& field)
{
	std::string out;
	for (const FieldCondition& condition : field.GoesWith)
	{
		out += (out.empty() ? "Counts only with " : " and with ") + condition.Field;
		for (size_t i = 0; i < condition.Values.size(); i++)
			out += (i == 0 ? " " : i + 1 == condition.Values.size() ? " or " : ", ") + condition.Values[i];
	}
	return out;
}

// What the schema's own words don't say.
std::string DescribeMeaning(const Type& type, const Field* field)
{
	std::string out = field ? field->Note : "";
	const auto add = [&](std::string_view text)
	{ out += (out.empty() || text.empty() ? "" : ". ") + std::string(text); };
	if (type.Kind == TypeKind::Rotation)
		add("Three numbers are degrees around X, Y and Z, four a quaternion x, y, z, w");
	if (type.Kind == TypeKind::Entity)
		add(field && !field->Having.empty() ? std::format("The id of an entity with the component {}", field->Having)
											: "The id of an entity");
	if (type.Kind == TypeKind::Asset && field)
		add(field->AssetKind == AnyAssetKind ? "The id of an asset"
											 : std::format("The id of an asset of the kind {}", field->AssetKind));
	if (type.Kind == TypeKind::Vector && field && field->IsColor)
		add(type.Count == 4 ? "Linear red, green, blue and opacity" : "Linear red, green and blue");
	if (type.Kind == TypeKind::Enum)
		for (const EnumValue& value : type.Values)
			if (!value.Note.empty())
				add(std::format("{}: {}", value.Name, value.Note));
	if (field && !field->Unit.empty())
		add(std::format("In {}", field->Unit));
	if (field)
		add(DescribeConditions(*field));
	return out;
}

} // namespace

Json MakeSchema(const Type& type, const Field* field)
{
	Json out = MakeWithoutNote(type, field);
	// An element of a list is described where the list is.
	if (type.Kind != TypeKind::List && type.Kind != TypeKind::Struct && type.Kind != TypeKind::Shared)
	{
		if (std::string meaning = DescribeMeaning(type, field); !meaning.empty())
			out.Set("description", std::move(meaning));
	}
	else if (field)
	{
		const std::string when = DescribeConditions(*field);
		if (!field->Note.empty() || !when.empty())
			out.Set("description", field->Note + (field->Note.empty() || when.empty() ? "" : ". ") + when);
	}
	return out;
}

} // namespace Engine
