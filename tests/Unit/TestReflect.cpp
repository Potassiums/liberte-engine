#include "Engine/Reflect/Schema.h"
#include "Engine/Reflect/Value.h"
#include "Unit/SampleComponents.h"

using namespace Engine;
using namespace Engine::Samples;

namespace
{

std::string FailureOf(std::string_view text)
{
	const Result<Everything> value = FromJson<Everything>(*ReadJson(text), "Everything");
	if (value)
		return "no error";
	Error error = value.GetError();
	error.File = "A";
	return error.Describe();
}

std::string PathFailure(std::string_view path)
{
	Everything value;
	value.Keys.resize(2);
	const Result<ValueRef> found = FindValue(TypeOf<Everything>(), &value, path, "Everything");
	return found ? "no error" : found.GetError().Message;
}

struct Twice
{
	int A = 0;
};
void Describe(StructBuilder<Twice>& type)
{
	type.Name("Twice").Field("A", &Twice::A).Field("A", &Twice::A);
}
struct Setting
{
	std::string Name;
	int Amount = 0;
};
void Describe(StructBuilder<Setting>& type)
{
	type.Name("Setting").Field("Name", &Setting::Name, {.IsRequired = true}).Field("Amount", &Setting::Amount);
}
struct Tool
{
	AssetId Picture;
	bool IsOn = true;
	std::vector<Setting> Settings;
};
void Describe(StructBuilder<Tool>& type)
{
	type.Name("Tool").Field("Picture", &Tool::Picture, {.AssetKind = "Texture"}).Field("IsOn", &Tool::IsOn);
	type.Field("Settings", &Tool::Settings, {.KeyedBy = "Name", .IsSet = true});
}
struct Belt
{
	std::vector<Tool> Tools;
};
void Describe(StructBuilder<Belt>& type)
{
	type.Name("Belt").Field("Tools", &Belt::Tools, {.KeyedBy = "Picture"});
}
struct NoKind
{
	AssetId Picture;
};
void Describe(StructBuilder<NoKind>& type)
{
	type.Name("NoKind").Field("Picture", &NoKind::Picture);
}
struct Borrowed
{
	std::string From;
};
void Describe(StructBuilder<Borrowed>& type)
{
	type.Name("Borrowed").Field("From", &Borrowed::From, {.Having = "Transform"});
}
struct Dot
{
	float At = 0;
	int Size = 1;
	std::string Name;
};
void Describe(StructBuilder<Dot>& type)
{
	type.Name("Dot").Row();
	type.Field("At", &Dot::At, {.IsRequired = true}).Field("Size", &Dot::Size, {.Min = 0}).Field("Name", &Dot::Name);
}
enum class Sense
{
	Sight,
	Smell,
	Taste,
};
void Describe(EnumBuilder<Sense>& type)
{
	type.Name("Sense").Value("Sight", Sense::Sight).Value("Smell", Sense::Smell).Value("Taste", Sense::Taste);
}
struct Dependent
{
	Sense Way = Sense::Sight;
	float Strength = 0;
	bool HasEnd = false;
	float End = 0;
	float Beyond = 0;
	int Always = 0;
};
void Describe(StructBuilder<Dependent>& type)
{
	type.Name("Dependent").Field("Way", &Dependent::Way);
	type.Field("Strength", &Dependent::Strength, {.Note = "How much of it", .GoesWith = "Way: Taste, Smell"});
	type.Field("HasEnd", &Dependent::HasEnd);
	type.Field("End", &Dependent::End, {.GoesWith = "Way: Taste; HasEnd: true"});
	type.Field("Beyond", &Dependent::Beyond, {.GoesWith = "Way: Taste; HasEnd: true"});
	type.Field("Always", &Dependent::Always);
}
struct LooksDown
{
	float Size = 0;
	Sense Kind = Sense::Sight;
};
void Describe(StructBuilder<LooksDown>& type)
{
	type.Name("LooksDown").Field("Size", &LooksDown::Size, {.GoesWith = "Kind: Taste"}).Field("Kind", &LooksDown::Kind);
}
struct LooksWrong
{
	Sense Kind = Sense::Sight;
	float Size = 0;
};
void Describe(StructBuilder<LooksWrong>& type)
{
	type.Name("LooksWrong").Field("Kind", &LooksWrong::Kind);
	type.Field("Size", &LooksWrong::Size, {.GoesWith = "Kind: Taste, Touch"});
}
struct WrongRow
{
	std::vector<int> All;
};
void Describe(StructBuilder<WrongRow>& type)
{
	type.Name("WrongRow").Row().Field("All", &WrongRow::All);
}
struct Crowd
{
	std::vector<Dot> Dots;
	std::array<float, 2> Pair{1, 2};
};
void Describe(StructBuilder<Crowd>& type)
{
	type.Name("Crowd").Field("Dots", &Crowd::Dots);
	type.Field("First", &Crowd::Pair, 0).Field("Second", &Crowd::Pair, 1, {.Max = 10});
}
struct Holder
{
	Shared<Crowd> Held;
};
void Describe(StructBuilder<Holder>& type)
{
	type.Name("Holder").Field("Held", &Holder::Held, {.Note = "A crowd"});
}
struct Secretive // What it names inside would be missed.
{
	Shared<NoKind> Held;
};
void Describe(StructBuilder<Secretive>& type)
{
	type.Name("Secretive").Field("Held", &Secretive::Held);
}
struct Unnamed
{
};
void Describe(StructBuilder<Unnamed>&) {}
struct NoWayUp
{
};
void Describe(StructBuilder<NoWayUp>& type)
{
	type.Name("NoWayUp").Version(3).Upgrade(1, [](Json&) {});
}

} // namespace

TEST_SUITE_BEGIN("Reflect");

TEST_CASE("A value goes to JSON and comes back the same")
{
	Everything value;
	value.IsOn = false;
	value.Number = -3;
	value.Small = 255;
	value.Real = 1.0f / 3;
	value.Precise = 1.0 / 3;
	value.Text = "Ärger";
	value.Turn = FromEulerDegrees({10, 20, 30});
	value.Target = EntityId::Make();
	value.Picture = AssetId::Make();
	value.Pictures = {AssetId::Make(), {}};
	value.Extra = Json::MakeObject({{"a", 1}});
	value.Feeling = Mood::Sleepy;
	value.Keys = {{0.5f, {1, 2}}, {1.5f, {3, 4}}};
	value.Words = {"one", "two"};
	const Json json = ToJson(value);
	CHECK_EQ(json.AsObject().size(), 16);
	CHECK_EQ(json.Find("Feeling")->AsString(), "Sleepy");
	const Result<Everything> back = FromJson<Everything>(*ReadJson(WriteJson(json)), "Everything");
	REQUIRE_MESSAGE(back.IsOk(), back.GetError().Describe());
	CHECK(AreEqual(TypeOf<Everything>(), &value, &*back));
	CHECK_EQ(ToJson(*back), json);
	CHECK_FALSE(AreEqual(TypeOf<Everything>(), &value, AnyValue(TypeOf<Everything>()).Data()));
}

TEST_CASE("Fields that are not mentioned get their default")
{
	const Result<Everything> value = FromJson<Everything>(*ReadJson(R"({"Number": 3})"), "Everything");
	REQUIRE(value.IsOk());
	CHECK_EQ(value->Number, 3);
	CHECK_EQ(value->Text, "hello");
	CHECK_EQ(value->Turn.w, 1);
}

TEST_CASE("A rotation may be written in degrees")
{
	const Result<Everything> value = FromJson<Everything>(*ReadJson(R"({"Turn": [0, 90, 0]})"), "Everything");
	REQUIRE(value.IsOk());
	const vec3 ahead = value->Turn * vec3(0, 0, -1);
	CHECK_EQ(ahead.x, doctest::Approx(-1)); // Counter-clockwise seen from above: from ahead to the left.
	CHECK_EQ(glm::length(FromJson<Everything>(*ReadJson(R"({"Turn": [0, 0, 3, 4]})"), "Everything")->Turn),
		doctest::Approx(1));
	CHECK_EQ(FailureOf(R"({"Turn": [0, 0, 0, 0]})"),
		"A:1:10: Everything.Turn is no rotation: all four numbers are 0. No rotation is [0, 0, 0, 1]");
}

TEST_CASE("Wrong values are refused with what would be valid")
{
	CHECK_EQ(FailureOf("3"),
		"A:1:1: Everything has to be an object with IsOn, Number, Small, Real, Precise, Text, "
		"Tint, Four, Turn, Target, Picture, Pictures, Extra, Feeling, Keys and Words, not the number 3");
	CHECK_EQ(FailureOf(R"({"IsOn": 1})"), "A:1:10: Everything.IsOn has to be true or false, not the number 1");
	CHECK_EQ(FailureOf(R"({"Number": 11})"),
		"A:1:12: Everything.Number has to be a whole number from -10 to 10, not the number 11");
	CHECK_EQ(FailureOf(R"({"Number": 1.5})"),
		"A:1:12: Everything.Number has to be a whole number from -10 to 10, not the number 1.5");
	CHECK_EQ(FailureOf(R"({"Small": 256})"),
		"A:1:11: Everything.Small has to be a whole number from 0 to 255, not the number 256");
	CHECK_EQ(FailureOf(R"({"Real": -1})"),
		"A:1:10: Everything.Real has to be a number of at least 0 (m), not the number -1");
	CHECK_EQ(FailureOf(R"({"Real": 1e300})"),
		"A:1:10: Everything.Real has to be a number of at least 0 (m), not the number 1e+300");
	CHECK_EQ(FailureOf(R"({"Text": null})"), "A:1:10: Everything.Text has to be a text, not null");
	CHECK_EQ(FailureOf(R"({"Tint": [1, 1]})"), "A:1:10: Everything.Tint has to be a list of 3 numbers (red, green, "
											   "blue), each of at least 0, not a list of 2");
	CHECK_EQ(FailureOf(R"({"Tint": [1, -1, 0]})"), "A:1:14: Everything.Tint has to be a list of 3 numbers (red, green, "
												   "blue), each of at least 0, but its number 2 is the number -1");
	CHECK_EQ(FailureOf(R"({"Target": "me"})"),
		"A:1:12: Everything.Target has to be the id of an entity (16 hexadecimal digits) or null, not the text \"me\"");
	CHECK_EQ(FailureOf(R"({"Pictures": [null, 3]})"),
		"A:1:21: Everything.Pictures[1] has to be the id of an asset of the kind Texture (16 hexadecimal digits) or "
		"null, not the number 3");
	CHECK_EQ(FailureOf(R"({"Feeling": "angri"})"), "A:1:13: Everything.Feeling has to be one of Calm, Angry or Sleepy, "
												   "not the text \"angri\". Did you mean 'Angry'?");
	CHECK_EQ(FailureOf(R"({"Keys": [{"Time": 1}, {"Time": -1}]})"),
		"A:1:33: Everything.Keys[1].Time has to be a number of at least 0, not the number -1");
	CHECK_EQ(FailureOf(R"({"Txet": "a"})"),
		"A:1:10: Everything has no field 'Txet'. Did you mean 'Text'? It has IsOn, Number, Small, Real, Precise, Text, "
		"Tint, Four, Turn, Target, Picture, Pictures, Extra, Feeling, Keys and Words");
	CHECK_EQ(FromJson<Health>(*ReadJson(R"({"Points": 5, "Most": 4})"), "Health").GetError().Message,
		"Health: Points must not be above Most");
}

TEST_CASE("A value that is refused changes nothing")
{
	Everything value;
	value.Number = 5;
	const Json bad = *ReadJson(R"({"Number": 6, "Text": 1})");
	CHECK_FALSE(FromJson(TypeOf<Everything>(), &value, bad, "Everything").IsOk());
	CHECK_EQ(value.Number, 5);
	value.Keys.resize(1);
	CHECK_FALSE(FromJson(TypeOf<std::vector<Key>>(), &value.Keys, *ReadJson(R"([{}, {}, 3])"), "Keys").IsOk());
	CHECK_EQ(value.Keys.size(), 1);
}

TEST_CASE("Assets are asked about with the kind that is wanted and the place that names them")
{
	Everything value;
	const auto check = [&]
	{
		const Result<void> good = CheckAssets(
			TypeOf<Everything>(), &value,
			[](AssetId id, const std::string& kind) -> Result<void>
			{
				if (id.Value == 7)
					return Error{"no " + kind};
				return {};
			},
			"Everything");
		return good ? std::string("good") : good.GetError().Message;
	};
	value.Picture = {8};
	value.Pictures = {{}, {9}};
	CHECK_EQ(check(), "good");
	value.Pictures.push_back({7});
	CHECK_EQ(check(), "Everything.Pictures[2]: no Texture");
	value.Picture = {7};
	CHECK_EQ(check(), "Everything.Picture: no Texture");
}

TEST_CASE("Parts are found by their path")
{
	Everything value;
	value.Keys.resize(3);
	const auto find = [&](std::string_view path)
	{
		const Result<ValueRef> found = FindValue(TypeOf<Everything>(), &value, path, "Everything");
		REQUIRE_MESSAGE(found.IsOk(), found.GetError().Message);
		return *found;
	};
	CHECK_EQ(find("Number").Value, &value.Number);
	CHECK_EQ(find("Tint.g").Value, &value.Tint.y);
	CHECK_EQ(find("Tint.g").Limits->Min, 0);
	CHECK_EQ(find("Four.w").Value, &value.Four.w);
	CHECK_EQ(find("Keys[2].Value.y").Value, &value.Keys[2].Value.y);
	CHECK_EQ(find("Keys[2]").ValueType, &TypeOf<Key>());
	CHECK_EQ(find("").Value, &value);

	CHECK_EQ(PathFailure("Nmuber").substr(0, 60), "Everything has no field 'Nmuber'. Did you mean 'Number'? It ");
	CHECK_EQ(PathFailure("Keys[2]"), "Everything.Keys has 2 elements, so there is no [2]. The first is [0]");
	CHECK_EQ(PathFailure("Keys[x]"), "'[x]' after Everything.Keys is no index. An index looks like [2]");
	CHECK_EQ(PathFailure("Keys[1"), "'[1' after Everything.Keys is no index. An index looks like [2]");
	CHECK_EQ(PathFailure("Keys[1]Time"), "'Time' after Everything.Keys[1] is neither .Name nor [index]");
	CHECK_EQ(PathFailure("Number[0]"), "Everything.Number is not a list: it is a whole number from -10 to 10");
	CHECK_EQ(PathFailure("Tint.x"), "Everything.Tint has no part 'x'. Its parts are rgb");
	CHECK_EQ(PathFailure("Number.x"), "Everything.Number has no part 'x': it is a whole number from -10 to 10");
	CHECK_EQ(PathFailure("Number."), "the path ends after the '.' behind Everything.Number");
}

TEST_CASE("Descriptions that make no sense are refused")
{
	CHECK(CheckType(TypeOf<Everything>()).IsOk());
	CHECK_EQ(CheckType(TypeOf<Twice>()).GetError().Message, "Twice has 'A' twice");
	CHECK_EQ(CheckType(TypeOf<NoKind>()).GetError().Message,
		"NoKind.Picture has to name a kind of asset, and only a field for assets may");
	CHECK_EQ(
		CheckType(TypeOf<Borrowed>()).GetError().Message, "Borrowed.From is no entity, so it cannot have a component");
	CHECK_EQ(CheckType(TypeOf<Unnamed>()).GetError().Message,
		"'' is no name for a type: it takes letters and digits, a letter first");
	CHECK_EQ(CheckType(TypeOf<NoWayUp>()).GetError().Message,
		"NoWayUp is at version 3, but there is not exactly one upgrade from version 2");
	CHECK_EQ(CheckType(TypeOf<LooksDown>()).GetError().Message,
		"LooksDown.Size goes with 'Kind', which is no field above it");
	CHECK_EQ(
		CheckType(TypeOf<LooksWrong>()).GetError().Message, "LooksWrong.Size goes with a value that Kind cannot have");
}

TEST_CASE("Some fields count only while others are set to something")
{
	const Type& type = TypeOf<Dependent>();
	REQUIRE(CheckType(type).IsOk());
	const auto counting = [&](const Dependent& value)
	{
		std::string out;
		for (const Field& field : type.Fields)
			if (Counts(type, field, &value))
				out += field.Name + " ";
		return out;
	};
	CHECK_EQ(counting({}), "Way HasEnd Always ");
	CHECK_EQ(counting({.Way = Sense::Taste}), "Way Strength HasEnd Always ");
	CHECK_EQ(counting({.Way = Sense::Taste, .HasEnd = true}), "Way Strength HasEnd End Beyond Always ");
	CHECK_EQ(counting({.Way = Sense::Smell, .HasEnd = true}), "Way Strength HasEnd Always ");
	CHECK_EQ(counting({.HasEnd = true}), "Way HasEnd Always ");

	const Json schema = MakeSchema(type);
	const auto noteOf = [&](const char* field)
	{ return schema.Find("properties")->Find(field)->Find("description")->AsString(); };
	CHECK_EQ(noteOf("Strength"), "How much of it. Counts only with Way Taste or Smell");
	CHECK_EQ(noteOf("End"), "Counts only with Way Taste and with HasEnd true");
}

TEST_CASE("Rows are written as lists, without what has its default at their end")
{
	const std::vector<Dot> dots = {{0.5f, 1, ""}, {2, 7, ""}, {3, 1, "Last"}};
	const Json json = ToJson(dots);
	CHECK_EQ(WriteJson(json, JsonStyle::Compact), R"([[0.5],[2,7],[3,1,"Last"]])");
	const auto back = FromJson<std::vector<Dot>>(json, "Dots");
	REQUIRE(back.IsOk());
	CHECK(AreEqual(TypeOf<std::vector<Dot>>(), &dots, &*back));
	CHECK_EQ(FromJson<Dot>(*ReadJson(R"({"At": 4, "Name": "A"})"), "Dot")->Name, "A");

	const auto failure = [](const char* text) { return FromJson<Dot>(*ReadJson(text), "Dot").GetError().Message; };
	CHECK_EQ(failure("[]"),
		"Dot has 0 values. It has to be a list with At, Size and Name, in this order; those at its end "
		"may be left out");
	CHECK_NE(failure("[1, 2, \"A\", 4]").find("has 4 values"), std::string::npos);
	CHECK_EQ(failure("[1, -2]"), "Dot.Size has to be a whole number of at least 0, not the number -2");
	CHECK_FALSE(CheckType(TypeOf<WrongRow>()).IsOk());
	CHECK(CheckType(TypeOf<Dot>()).IsOk());
	CHECK_EQ(MakeSchema(TypeOf<Dot>()).Find("prefixItems")->AsArray().size(), 3);
}

TEST_CASE("What is shared is written as what is in it, and changed as a whole")
{
	Holder holder;
	CHECK_EQ(WriteJson(ToJson(holder), JsonStyle::Compact), R"({"Held":{"Dots":[],"First":1,"Second":2}})");
	holder.Held = Crowd{{{0.5f, 1, ""}}, {3, 4}};
	const Holder copy = holder;
	CHECK_EQ(copy.Held.Pointer(), holder.Held.Pointer());

	const Json json = ToJson(holder);
	CHECK_EQ(WriteJson(json, JsonStyle::Compact), R"({"Held":{"Dots":[[0.5]],"First":3,"Second":4}})");
	Result<Holder> back = FromJson<Holder>(json, "Holder");
	REQUIRE(back.IsOk());
	CHECK_NE(back->Held.Pointer(), holder.Held.Pointer());
	CHECK(AreEqual(TypeOf<Holder>(), &*back, &holder));
	CHECK(SetFields(TypeOf<Holder>(), &*back, *ReadJson(R"({"Held": {"First": 7}})"), "Holder").IsOk());
	CHECK_EQ(back->Held->Pair[0], 7);
	CHECK_EQ(copy.Held->Pair[0], 3);
	CHECK_FALSE(AreEqual(TypeOf<Holder>(), &*back, &holder));

	CHECK_EQ(FromJson<Holder>(*ReadJson(R"({"Held": {"Second": 11}})"), "Holder").GetError().Message,
		"Holder.Held.Second has to be a number of at most 10, not the number 11");
	CHECK_EQ(FindValue(TypeOf<Holder>(), &holder, "Held.First", "Holder").GetError().Message,
		"Holder.Held can only be read and changed as a whole, so 'First' leads nowhere");
	CHECK(CheckType(TypeOf<Holder>()).IsOk());
	CHECK_EQ(CheckType(TypeOf<Secretive>()).GetError().Message,
		"NoKind is shared, so it may name neither entities nor assets");
	const Json schema = MakeSchema(TypeOf<Holder>());
	const Json* held = schema.Find("properties")->Find("Held");
	CHECK_EQ(held->Find("description")->AsString(), "A crowd");
	CHECK(held->Find("properties")->Find("Dots"));

	Holder moved = std::move(holder);
	CHECK_EQ(moved.Held->Dots.size(), 1);
	CHECK_EQ(holder.Held->Dots.size(), 0); // NOLINT(bugprone-use-after-move): what is left behind is a sound one.
}

TEST_CASE("What is different about a value can be found and set again")
{
	Everything before;
	before.Keys = {{1, {2, 3}}, {4, {5, 6}}};
	before.Words = {"a", "b"};
	before.Pictures = {{1}, {2}};
	const auto changes = [&](const Everything& now)
	{ return WriteJson(FindChanges(TypeOf<Everything>(), &before, &now), JsonStyle::Compact); };
	Everything now = before;
	CHECK_EQ(changes(now), "{}");
	now.Tint.y = 0.25f;
	now.Keys[1].Value.x = 7;
	now.Words[0] = "c";
	now.Pictures[1] = {3};
	CHECK_EQ(
		changes(now), R"({"Tint":[1,0.25,0],"Pictures[1]":"0000000000000003","Keys[1].Value":[7,6],"Words[0]":"c"})");
	now.Words.push_back("d"); // Another number of them: the whole list.
	CHECK_NE(changes(now).find(R"("Words":["c","b","d"])"), std::string::npos);
	REQUIRE(SetFields(TypeOf<Everything>(), &before, FindChanges(TypeOf<Everything>(), &before, &now), "Sample"));
	CHECK(AreEqual(TypeOf<Everything>(), &before, &now));
}

TEST_CASE("Elements with keys are found, made and taken away by them, and compared by themselves")
{
	const AssetId a{0xa}, b{0xb}, c{0xc};
	const Belt before{{{a, true, {{"Depth", 1}, {"Rate", 2}}}, {b, true, {}}}};
	Belt now = before;
	const auto changes = [&] { return WriteJson(FindChanges(TypeOf<Belt>(), &before, &now), JsonStyle::Compact); };
	const auto isMadeAgain = [&]
	{
		Belt made = before;
		REQUIRE(SetFields(TypeOf<Belt>(), &made, FindChanges(TypeOf<Belt>(), &before, &now), "Belt"));
		return AreEqual(TypeOf<Belt>(), &made, &now);
	};
	// Values in a set are each one thing, and those that are not different do not show.
	now.Tools[0].Settings = {{"Edge", 5}, {"Rate", 3}};
	CHECK_EQ(changes(), R"({"Tools[000000000000000a].Settings[Depth]":null,)"
						R"("Tools[000000000000000a].Settings[Edge]":{"Name":"Edge","Amount":5},)"
						R"("Tools[000000000000000a].Settings[Rate]":{"Name":"Rate","Amount":3}})");
	CHECK(isMadeAgain());
	std::ranges::reverse(now.Tools[0].Settings); // Their order means nothing.
	CHECK_NE(changes(), "{}");
	now.Tools[0].Settings = {{"Rate", 2}, {"Depth", 1}};
	CHECK_EQ(changes(), "{}");

	// Elsewhere it does. A new one at the end and one less are still things for themselves.
	now = before;
	now.Tools[1].IsOn = false;
	now.Tools.push_back({c, true, {}});
	now.Tools.erase(now.Tools.begin());
	CHECK_EQ(changes(), R"({"Tools[000000000000000a]":null,"Tools[000000000000000b].IsOn":false,)"
						R"("Tools[000000000000000c]":{"Picture":"000000000000000c","IsOn":true,"Settings":[]}})");
	CHECK(isMadeAgain());
	now = {{before.Tools[1], before.Tools[0]}};
	CHECK(changes().starts_with(R"({"Tools":[)"));
	CHECK(isMadeAgain());
	now = {{before.Tools[0], before.Tools[0]}}; // No path could tell them apart.
	CHECK(changes().starts_with(R"({"Tools":[)"));
	CHECK(isMadeAgain());
	for (const char* const name : {"", "a]b", "[", "12"})
	{
		now = before;
		now.Tools[0].Settings.push_back({name, 1});
		std::ranges::sort(now.Tools[0].Settings, {}, &Setting::Name); // As they are kept.
		CHECK(changes().starts_with(R"({"Tools[000000000000000a].Settings":[)"));
		CHECK(isMadeAgain());
	}

	const auto set = [&](std::string_view values)
	{
		const Result<void> good = SetFields(TypeOf<Belt>(), &now, *ReadJson(values), "Belt");
		return good ? "" : good.GetError().Message;
	};
	now = before;
	CHECK_EQ(set(R"({"Tools[000000000000000b].Settings[New].Amount": 3})"),
		"Belt.Tools[000000000000000b].Settings has no element with the Name 'New'");
	CHECK_EQ(set(R"({"Tools[000000000000000c].IsOn": false})"),
		"Belt.Tools has no element with the Picture '000000000000000c'");
	CHECK_EQ(set(R"({"Tools[0].Settings[New]": {"Name": "Old"}})"),
		"Belt.Tools[0].Settings[New] has 'Old' as its Name, which has to be 'New'");
	CHECK_EQ(set(R"({"Tools[0].Settings[New]": 3})"),
		"Belt.Tools[0].Settings[New] has to be an object with Name and Amount, not the number 3");
	CHECK_EQ(set(R"({"Tools[5]": {}})"), "Belt.Tools has 2 elements, so there is no [5]. The first is [0]");
	CHECK_EQ(changes(), "{}");
	CHECK_EQ(set(R"({"Tools[0].Settings[New]": {"Name": "New"}, "Tools[0].Settings[New].Amount": 4,
		"Tools[0].Settings[Depth].Amount": 7, "Tools[0].Settings[None]": null, "Tools[1].IsOn": false})"),
		"");
	CHECK_EQ(WriteJson(ToJson(now.Tools[0].Settings[1]), JsonStyle::Compact), R"({"Name":"New","Amount":4})");
	CHECK_EQ(now.Tools[0].Settings[0].Amount, 7);
	CHECK_EQ(now.Tools[0].Settings.size(), 3);
	CHECK_FALSE(now.Tools[1].IsOn);

	// However it is written, it is kept in the order of the names.
	CHECK_EQ(set(R"({"Tools[0].Settings": [{"Name": "Rate", "Amount": 2}, {"Name": "Depth", "Amount": 1}]})"), "");
	CHECK(AreEqual(TypeOf<std::vector<Setting>>(), &now.Tools[0].Settings, &before.Tools[0].Settings));
}

TEST_CASE("Changes of an older version become those of the present one")
{
	const auto upgrade = [](std::string_view changes, int version)
	{
		const Result<Json> now = UpgradeChanges(TypeOf<Health>(), version, *ReadJson(changes), "Health");
		return now ? WriteJson(*now, JsonStyle::Compact) : now.GetError().Message;
	};
	CHECK_EQ(upgrade(R"({"Points": 5})", 3), R"({"Points":5})");
	CHECK_EQ(upgrade(R"({"Amount": 5})", 1), R"({"Points":5,"Most":5})");
	CHECK_EQ(upgrade("{}", 1), "{}"); // What the upgrade gives to all was not changed here.
	CHECK_EQ(upgrade(R"({"List[0].Name": 5})", 2), R"({"List[0].Name":5})");
	CHECK_EQ(upgrade("5", 2), "Health has to be an object, not the number 5");
	CHECK_EQ(upgrade("{}", 4), "Health was written by a newer version (4; this program knows up to 3)");
}

TEST_SUITE_END();
