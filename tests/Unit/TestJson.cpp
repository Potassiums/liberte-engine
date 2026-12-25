#include "Engine/Core/File.h"
#include "Engine/Core/Id.h"
#include "Engine/Core/Json.h"
#include "Engine/Core/Text.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <limits>
#include <set>

using namespace Engine;

namespace
{

Json Read(std::string_view text)
{
	Result<Json> json = ReadJson(text);
	REQUIRE_MESSAGE(json.IsOk(), json.GetError().Describe());
	return json.Take();
}

std::string FailureOf(std::string_view text)
{
	const Result<Json> json = ReadJson(text, "A.json");
	return json ? "no error" : json.GetError().Describe();
}

std::string Compact(const Json& json)
{
	return WriteJson(json, JsonStyle::Compact);
}

} // namespace

TEST_SUITE_BEGIN("Json");

TEST_CASE("Every kind of value is read")
{
	const Json json =
		Read(R"( {"a": null, "b": [true, false], "c": -12, "d": 2.5e-1, "e": "x\"\\\/\b\f\n\r\tö", "f": {}} )");
	REQUIRE(json.IsObject());
	CHECK(json.Find("a")->IsNull());
	CHECK_EQ(json.Find("b")->AsArray().size(), 2);
	CHECK(json.Find("b")->AsArray()[0].AsBool());
	CHECK_EQ(json.Find("c")->AsInteger(), -12);
	CHECK_EQ(json.Find("d")->AsReal(), 0.25);
	CHECK_EQ(json.Find("e")->AsString(), "x\"\\/\b\f\n\r\tö");
	CHECK(json.Find("f")->AsObject().empty());
	CHECK_EQ(json.Find("g"), nullptr);
	CHECK_EQ(Read("\xEF\xBB\xBF 1").AsInteger(), 1);
	constexpr auto escaped = R"("\u00e9\u20AC\ud83d\ude00")";
	CHECK_EQ(Read(escaped).AsString(), "é€😀");
}

TEST_CASE("Values know where they were read")
{
	const Json json = Read("{\n\t\"ü\": 1, \"b\": [\n\t\t2,\n\t\t  3]\n}");
	CHECK_EQ(json.Find("ü")->Line(), 2);
	CHECK_EQ(json.Find("ü")->Column(), 7);
	const Json& last = json.Find("b")->AsArray()[1];
	CHECK_EQ(last.ErrorHere("bad", "A.json").Describe(), "A.json:4:5: bad");
}

TEST_CASE("Mistakes are described with their place")
{
	CHECK_EQ(FailureOf(""), "A.json:1:1: expected a value, found the end of the text");
	CHECK_EQ(FailureOf("{\n  \"a\" 1}"), "A.json:2:7: expected ':' after \"a\", found '1'");
	CHECK_EQ(FailureOf("{\"a\": 1\n\"b\": 2}"), "A.json:2:1: expected ',' or '}', found '\"'");
	CHECK_EQ(FailureOf("{\"a\": 1, \"a\": 2}"), "A.json:1:10: \"a\" is in here twice");
	CHECK_EQ(FailureOf("{a: 1}"), "A.json:1:2: expected a name in quotation marks, found 'a'");
	CHECK_EQ(FailureOf("{\"a\": 1,}"), "A.json:1:9: a ',' before the closing '}'");
	CHECK_EQ(FailureOf("[1, 2,]"), "A.json:1:7: a ',' before the closing ']'");
	CHECK_EQ(FailureOf("[1 2]"), "A.json:1:4: expected ',' or ']', found '2'");
	CHECK_EQ(FailureOf("[1"), "A.json:1:3: expected ',' or ']', found the end of the text");
	CHECK_EQ(FailureOf("1 2"), "A.json:1:3: more text after the end of the value");
	CHECK_EQ(FailureOf("yes"),
		"A.json:1:1: 'yes' is not a value. Text needs quotation marks; the words are true, false and null");
	CHECK_EQ(FailureOf("\"abc"), "A.json:1:5: the text ends without its closing quotation mark");
	CHECK_EQ(FailureOf("\"a\\q\""), "A.json:1:4: \\ before 'q' means nothing. A backslash itself is written \\\\");
	CHECK_EQ(FailureOf("\"a\nb\""),
		"A.json:1:3: a line break or control character inside a text. It is written \\n, \\t or \\u00..");
	CHECK_EQ(FailureOf("\"\\ud800x\""), "A.json:1:8: the second half of a \\u pair is missing");
	CHECK_EQ(FailureOf("\"\\udc00\""), "A.json:1:8: the first half of a \\u pair is missing");
	CHECK_EQ(FailureOf("\"\\u12g4\""), "A.json:1:6: \\u needs four hexadecimal digits");
	CHECK_EQ(FailureOf("1e999"), "A.json:1:1: 1e999 is too large or too small");
	CHECK_EQ(FailureOf("9223372036854775808"), "A.json:1:1: 9223372036854775808 is too large for a whole number");
	CHECK_EQ(FailureOf("{\"a\": \"\xFF\"}"), "A.json:1:8: this is not UTF-8 text");
	for (const std::string_view number : {"01", "-", "1.", ".5", "1e", "+1", "-01"})
		CHECK_NE(FailureOf(number), "no error");
	CHECK_EQ(FailureOf(std::string(100000, '[')), "A.json:1:201: nested deeper than 200 levels");
}

TEST_CASE("What is written reads back as the same, and writes the same text again")
{
	Json json = Json::MakeObject(
		{{"name", "Crate \"7\"\n\x01"}, {"empty", Json::MakeArray()}, {"nothing", Json::MakeObject()}});
	json.Set("place", Json::MakeArray({1.5f, 0, -0.1f}));
	json.Set("nested", Json::MakeArray({Json::MakeArray({1, 2}), Json::MakeObject({{"on", true}, {"off", nullptr}})}));
	const std::string text = WriteJson(json);
	constexpr auto expected = R"({
	"name": "Crate \"7\"\n\u0001",
	"empty": [],
	"nothing": {},
	"place": [1.5, 0, -0.1],
	"nested": [
		[1, 2],
		{
			"on": true,
			"off": null
		}
	]
}
)";
	CHECK_EQ(text, expected);
	CHECK_EQ(Read(text), json);
	CHECK_EQ(WriteJson(Read(text)), text);
	constexpr auto compact =
		R"({"name":"Crate \"7\"\n\u0001","empty":[],"nothing":{},"place":[1.5,0,-0.1],"nested":[[1,2],{"on":true,"off":null}]})";
	CHECK_EQ(Compact(json), compact);
	CHECK_EQ(Read(Compact(json)), json);
}

TEST_CASE("A long list of plain values is wrapped, and only then")
{
	Json::Array numbers;
	for (int i = 0; i < 100; i++)
		numbers.push_back(1000 + i);
	const std::string text = WriteJson(Json::MakeObject({{"numbers", numbers}}));
	size_t longest = 0, lines = 0;
	for (size_t start = 0; start < text.size(); lines++)
	{
		const size_t end = text.find('\n', start);
		longest = std::max(longest, end - start);
		start = end + 1;
	}
	CHECK_LE(longest, 120);
	CHECK_EQ(lines, 10);
	CHECK_EQ(Read(text).Find("numbers")->AsArray(), numbers);
}

TEST_CASE("A row of values with small lists among them stays on a line")
{
	const char* text = "{\n\t\"Rows\": [\n\t\t[1, [0.5, 2], [], \"a\"],\n\t\t[2, null]\n\t],\n\t\"Lists\": [\n\t\t"
					   "[1, 2],\n\t\t3\n\t],\n\t\"Deep\": [\n\t\t1,\n\t\t[\n\t\t\t[2]\n\t\t]\n\t]\n}\n";
	const Result<Json> read = ReadJson(text);
	REQUIRE(read.IsOk());
	CHECK_EQ(WriteJson(*read), text);
}

TEST_CASE("Numbers survive being written exactly")
{
	CHECK_EQ(Compact(0.1f), "0.1");
	CHECK_EQ(Compact(0.1), "0.1");
	CHECK_EQ(Compact(3.0f), "3");
	CHECK_EQ(Compact(-0.0f), "-0");
	CHECK(std::signbit(Read("-0").AsReal()));
	CHECK_EQ(Compact(std::numeric_limits<int64_t>::min()), "-9223372036854775808");
	CHECK_EQ(Read("-9223372036854775808").AsInteger(), std::numeric_limits<int64_t>::min());
	CHECK(Json(std::numeric_limits<double>::infinity()).IsNull());
	CHECK(Json(std::numeric_limits<float>::quiet_NaN()).IsNull());

	const auto survives = [](uint32_t bits)
	{
		const float value = std::bit_cast<float>(bits);
		const Result<Json> back = ReadJson(Compact(value));
		return !std::isfinite(value) || (back && std::bit_cast<uint32_t>(static_cast<float>(back->AsReal())) == bits);
	};
	// A run over all 2^32 floats found that these two did not.
	CHECK(survives(0x15AE43FD));
	CHECK(survives(0x95AE43FD));
	// Steps through all exponents and signs.
	size_t wrong = 0;
	for (uint64_t bits = 0; bits < 1ull << 32; bits += 65521)
		wrong += !survives(static_cast<uint32_t>(bits));
	CHECK_EQ(wrong, 0);
}

TEST_CASE("Equal means the same content")
{
	CHECK_EQ(Read(R"({"a": 1, "b": 2})"), Read(R"({"b": 2.0, "a": 1})"));
	CHECK_NE(Read(R"({"a": 1})"), Read(R"({"a": 1, "b": null})"));
	CHECK_NE(Read("[1, 2]"), Read("[2, 1]"));
	CHECK_NE(Read("0"), Read("false"));
}

TEST_CASE("Members are replaced in place and removed")
{
	Json json = Read(R"({"a": 1, "b": 2})");
	json.Set("a", 3);
	json.Set("c", 4);
	CHECK_EQ(Compact(json), R"({"a":3,"b":2,"c":4})");
	CHECK(json.Remove("b"));
	CHECK_FALSE(json.Remove("b"));
	CHECK_EQ(Compact(json), R"({"a":3,"c":4})");
}

TEST_CASE("Files that are missing or broken are named")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path path = folder / "EngineTestJson.json";
	REQUIRE(WriteJsonFile(path, Json::MakeObject({{"a", 1}})).IsOk());
	const Result<Json> back = ReadJsonFile(path);
	REQUIRE(back.IsOk());
	CHECK_EQ(back->Find("a")->AsInteger(), 1);
	REQUIRE(WriteTextFile(path, "{\n").IsOk());
	CHECK(ReadJsonFile(path).GetError().Describe().ends_with(
		"EngineTestJson.json:2:1: expected a name in quotation marks, found the end of the text"));
	std::filesystem::remove(path);
	CHECK(ReadJsonFile(path).GetError().Describe().find("EngineTestJson.json") != std::string::npos);
}

TEST_CASE("Text that is not UTF-8 is found")
{
	CHECK_FALSE(FindInvalidUtf8("aé€😀").has_value());
	CHECK_EQ(FindInvalidUtf8("a\x80"), 1);            // A later byte without a first.
	CHECK_EQ(FindInvalidUtf8("ab\xC3"), 2);           // Cut off.
	CHECK_EQ(FindInvalidUtf8("\xC0\xAF"), 0);         // Longer than needed.
	CHECK_EQ(FindInvalidUtf8("\xE0\x80\xAF"), 0);     // Longer than needed.
	CHECK_EQ(FindInvalidUtf8("\xED\xA0\x80"), 0);     // Half a UTF-16 pair.
	CHECK_EQ(FindInvalidUtf8("\xF4\x90\x80\x80"), 0); // Beyond the last character.
}

TEST_CASE("A misspelled name gets a suggestion")
{
	const std::vector<std::string> known = {"Color", "Intensity", "Range"};
	CHECK_EQ(Suggest("Rnage", known), " Did you mean 'Range'?");
	CHECK_EQ(Suggest("range", known), " Did you mean 'Range'?");
	CHECK_EQ(Suggest("Colour", known), " Did you mean 'Color'?");
	CHECK_EQ(Suggest("Shadow", known), "");
	CHECK_EQ(JoinWords(known), "Color, Intensity and Range");
	CHECK_EQ(JoinWords(std::vector<std::string>{"One"}), "One");
}

TEST_CASE("Ids are unlike each other and survive as text")
{
	std::set<EntityId> ids;
	for (int i = 0; i < 1000; i++)
		ids.insert(EntityId::Make());
	CHECK_EQ(ids.size(), 1000);
	const EntityId id = {0x00ab12};
	CHECK_EQ(id.ToText(), "000000000000ab12");
	CHECK_EQ(EntityId::Parse("000000000000ab12"), id);
	CHECK_FALSE(EntityId::Parse("ab12").has_value());
	CHECK_FALSE(EntityId::Parse("000000000000ab1x").has_value());
	CHECK_FALSE(EntityId::Parse("-00000000000ab12").has_value());
}

TEST_SUITE_END();
