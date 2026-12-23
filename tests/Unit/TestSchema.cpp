#include "Engine/Reflect/Schema.h"
#include "Engine/Reflect/Value.h"
#include "Unit/SampleComponents.h"

#include <random>
#include <regex>

using namespace Engine;
using namespace Engine::Samples;

TEST_SUITE_BEGIN("Reflect");

namespace
{

// Reads a schema as an agent's program does. Knows the words MakeSchema uses; one it does not know is a mistake.
bool Allows(const Json& schema, const Json& value)
{
	const auto isOfType = [&](const std::string& type)
	{
		return (type == "null" && value.IsNull()) || (type == "boolean" && value.IsBool()) ||
			   (type == "integer" && value.IsNumber() && value.AsReal() == std::floor(value.AsReal())) ||
			   (type == "number" && value.IsNumber()) || (type == "string" && value.IsString()) ||
			   (type == "array" && value.IsArray()) || (type == "object" && value.IsObject());
	};
	for (const auto& [word, rule] : schema.AsObject())
	{
		if (word == "type")
		{
			if (rule.IsString() && !isOfType(rule.AsString()))
				return false;
			if (rule.IsArray() &&
				std::ranges::none_of(rule.AsArray(), [&](const Json& type) { return isOfType(type.AsString()); }))
				return false;
		}
		else if (word == "minimum" || word == "maximum")
		{
			if (value.IsNumber() &&
				(word == "minimum" ? value.AsReal() < rule.AsReal() : value.AsReal() > rule.AsReal()))
				return false;
		}
		else if (word == "minItems" || word == "maxItems")
		{
			const auto count = value.IsArray() ? static_cast<int64_t>(value.AsArray().size()) : rule.AsInteger();
			if (word == "minItems" ? count < rule.AsInteger() : count > rule.AsInteger())
				return false;
		}
		else if (word == "items")
		{
			if (value.IsArray() &&
				!std::ranges::all_of(value.AsArray(), [&](const Json& item) { return Allows(rule, item); }))
				return false;
		}
		else if (word == "pattern")
		{
			if (value.IsString() && !std::regex_search(value.AsString(), std::regex(rule.AsString())))
				return false;
		}
		else if (word == "enum")
		{
			if (std::ranges::find(rule.AsArray(), value) == rule.AsArray().end())
				return false;
		}
		else if (word == "properties")
		{
			if (value.IsObject())
				for (const auto& [name, member] : value.AsObject())
					if (const Json* property = rule.Find(name); property && !Allows(*property, member))
						return false;
		}
		else if (word == "required")
		{
			if (value.IsObject() && !std::ranges::all_of(rule.AsArray(),
										[&](const Json& name) { return value.Find(name.AsString()) != nullptr; }))
				return false;
		}
		else if (word == "additionalProperties")
		{
			REQUIRE_EQ(rule, Json(false));
			if (value.IsObject() && !std::ranges::all_of(value.AsObject(), [&](const Json::Member& member)
										{ return schema.Find("properties")->Find(member.Name); }))
				return false;
		}
		else
			REQUIRE_MESSAGE((word == "description" || word == "default"), word);
	}
	return true;
}

struct Asked
{
	int Count = 3;
	std::string Name;
	uint64_t Large = 0;
	vec3 Direction{0.0f};
};
void Describe(StructBuilder<Asked>& type)
{
	type.Name("Asked").Note("Has to be told its name");
	type.Field("Count", &Asked::Count, {.Note = "How many", .Unit = "m", .Min = 1, .Max = 5});
	type.Field("Name", &Asked::Name, {.IsRequired = true});
	type.Field("Large", &Asked::Large);
	type.Field("Direction", &Asked::Direction, {.Min = -1, .Max = 1});
}

} // namespace

TEST_CASE("A schema says all that is known of a field")
{
	CHECK_EQ(WriteJson(MakeSchema(TypeOf<Asked>()), JsonStyle::Compact),
		R"({"type":"object","description":"Has to be told its name","properties":{)"
		R"("Count":{"type":"integer","minimum":1,"maximum":5,"description":"How many. In m","default":3},)"
		R"("Name":{"type":"string"},)"
		R"("Large":{"type":"integer","minimum":0,"default":0},)"
		R"("Direction":{"type":"array","items":{"type":"number","minimum":-1,"maximum":1},"minItems":3,"maxItems":3,)"
		R"("default":[0,0,0]}},)"
		R"("required":["Name"],"additionalProperties":false})");
	const Json everything = MakeSchema(TypeOf<Everything>());
	const Json& fields = *everything.Find("properties");
	CHECK_EQ(*fields.Find("Small")->Find("maximum"), Json(255));
	CHECK_EQ(WriteJson(*fields.Find("Feeling")->Find("enum"), JsonStyle::Compact), R"(["Calm","Angry","Sleepy"])");
	CHECK_EQ(fields.Find("Tint")->Find("description")->AsString(), "Linear red, green and blue");
	CHECK(fields.Find("Turn")->Find("description")->AsString().find("degrees") != std::string::npos);
	CHECK_EQ(fields.Find("Keys")->Find("items")->Find("properties")->Find("Time")->Find("minimum")->AsReal(), 0);
}

TEST_CASE("What a schema allows is what can be read, and nothing else")
{
	const Type& type = TypeOf<Everything>();
	const Json schema = MakeSchema(type);
	const Json good = ToJson(Everything{.Keys = {{1, vec2(2, 3)}}, .Words = {"a"}});
	REQUIRE(Allows(schema, good));

	// Values that are right in one place and wrong in most others.
	const std::vector<Json> values = {nullptr, true, 0, 7, -3, 11, 255, 256, 0.5, -0.5, 1e300, "", "Calm", "calm",
		"0123456789abcdef", "0123456789abcdeg", "0123456789abcdef0", Json::MakeArray(), Json::MakeArray({1, 2}),
		Json::MakeArray({1, 2, 3}), Json::MakeArray({0, 0, 0, 1}), Json::MakeArray({1, -1, 1}),
		Json::MakeArray({1, 2, 3, 4, 5}), Json::MakeArray({"a", "b"}), Json::MakeArray({1, "b", 3}), Json::MakeObject(),
		Json::MakeObject({{"Time", 1}}), Json::MakeArray({Json::MakeObject({{"Time", 1}})}),
		Json::MakeArray({Json::MakeObject({{"Time", -1}})}), Json::MakeArray({Json::MakeObject({{"Tine", 1}})})};
	int accepted = 0, refused = 0;
	for (const Field& field : type.Fields)
		for (const Json& value : values)
		{
			Json changed = good;
			changed.Set(field.Name, value);
			const bool isRead = FromJson<Everything>(changed, "Everything").IsOk();
			// Too large for a float: JSON Schema has no word for what a float can hold.
			if (value == Json(1e300) && !isRead)
				continue;
			CHECK_MESSAGE(Allows(schema, changed) == isRead, field.Name, " = ", WriteJson(value, JsonStyle::Compact));
			(isRead ? accepted : refused)++;
		}
	CHECK_GT(accepted, 50);
	CHECK_GT(refused, 200);

	Json unknown = good;
	unknown.Set("Nothing", 1);
	CHECK_FALSE(Allows(schema, unknown));
	CHECK_FALSE(Allows(MakeSchema(TypeOf<Asked>()), Json::MakeObject()));
}

TEST_CASE("Fields are set all or none, and structs inside are checked as well")
{
	Everything value;
	const auto set = [&](const char* values)
	{
		const Result<void> good = SetFields(TypeOf<Everything>(), &value, *ReadJson(values), "It");
		return good ? "" : good.GetError().Describe();
	};
	CHECK_EQ(set(R"({"Tint.g": 0.25, "Number": 3})"), "");
	CHECK_EQ(value.Tint, vec3(1, 0.25f, 0));
	CHECK_EQ(value.Number, 3);
	CHECK_EQ(set(R"({"Number": 4, "Tint.g": -1})"), "It.Tint.g has to be a number of at least 0, not the number -1");
	CHECK_EQ(value.Number, 3);
	CHECK_EQ(set("[1]"), "the new values of It have to be an object with paths and values, not a list of 1");
	CHECK_EQ(set(R"({"Nunber": 4})").substr(0, 38), "It has no field 'Nunber'. Did you mean");
}

TEST_SUITE_END();
