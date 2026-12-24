#include "Engine/Animation/Formula.h"

#include <doctest/doctest.h>

using namespace Engine;

TEST_SUITE_BEGIN("Formula");

static const std::vector<FormulaName> s_Names = {
	{"Speed"}, {"Turn"}, {"Crouching", FormulaSort::Switch}, {"OnGround", FormulaSort::Switch}};
static const std::vector<float> s_Values = {3, -90, 0, 1};

static float ResultOf(const char* text)
{
	CAPTURE(text);
	const Result<Formula> formula = Formula::Read(text, s_Names);
	REQUIRE_MESSAGE(formula.IsOk(), formula.GetError().Message);
	return formula->Run(s_Values);
}

static std::string MistakeIn(const std::string& text)
{
	CAPTURE(text);
	const Result<Formula> formula = Formula::Read(text, s_Names);
	REQUIRE_FALSE(formula.IsOk());
	return formula.GetError().Message;
}

TEST_CASE("Formulas are worked out as one expects")
{
	for (const auto& [text, value] : std::initializer_list<std::pair<const char*, double>>{{"1 + 2 * 3", 7},
			 {"(1 + 2) * 3", 9}, {"2 - 3 - 4", -5}, {"-2 ^ 2", -4}, {"2 ^ 3 ^ 2", 512}, {"2 ^ -1", 0.5}, {"7 % 4", 3},
			 {"-1 % 4", 3}, {".5 * 4", 2}, {"Speed * 2", 6}, {"speed + TURN", -87}, {"- -Speed", 3}, {"abs(Turn)", 90},
			 {"min(Speed, 2)", 2}, {"max(1, 5, 3)", 5}, {"clamp(Speed, 0, 1)", 1}, {"lerp(10, 20, 0.25)", 12.5},
			 {"round(2.6) + floor(2.6) + ceil(2.2)", 8}, {"sign(Turn)", -1}, {"sin(90)", 1}, {"cos(180)", -1},
			 {"atan2(1, 1)", 45}, {"sqrt(16) + exp(0) + log(1)", 5}, {"pi", 3.14159265},
			 {"if Speed > 2 then 10 else 20", 10}, {"if Crouching then 1 elseif OnGround then 2 else 3", 2},
			 {"(if true then 2 else 3) * 2", 4}})
		CHECK_EQ(ResultOf(text), doctest::Approx(value));
	for (const auto& [text, isOn] :
		std::initializer_list<std::pair<const char*, bool>>{{"Speed > 2", true}, {"Speed >= 3 and Speed <= 3", true},
			{"Speed < 3 or Speed ~= 3", false}, {"Speed != 3", false}, {"Speed == 3", true}, {"not Crouching", true},
			{"!Crouching && OnGround", true}, {"Crouching || not OnGround", false},
			{"not Crouching and not OnGround", false}, {"Crouching == OnGround", false}, {"Crouching ~= true", true},
			{"true or true and false", true}, {"if OnGround then Speed > 1 else false", true}})
	{
		CHECK_EQ(ResultOf(text), float(isOn));
		CHECK(Formula::Read(text, s_Names)->Gives() == FormulaSort::Switch);
	}
	// Never infinite, never "not a number".
	for (const char* text : {"1 / 0", "Speed % 0", "sqrt(-1)", "log(0)", "10 ^ 100", "tan(90) * 0"})
		CHECK_EQ(ResultOf(text), 0);
	const Formula both = Formula::Read("Speed > 1 and OnGround", s_Names).Take();
	CHECK(both.Uses(0));
	CHECK_FALSE(both.Uses(1));
}

TEST_CASE("A mistake in a formula is said with its place")
{
	for (const auto& [text, message] : std::initializer_list<std::pair<const char*, const char*>>{
			 {"", "nothing is written here"}, {"   ", "nothing is written here"},
			 {"Sped > 1", "there is no parameter 'Sped'. Did you mean 'Speed'? (at character 1)"},
			 {"1 + Height", "there is no parameter 'Height' (at character 5)"},
			 {"Speed = 1", "to compare two things takes == (at character 7)"},
			 {"Speed + ", "something is missing at the end (at character 9)"},
			 {"(Speed", "this ( has no ) (at character 1)"}, {"Speed)", "there is a ) without its ( (at character 6)"},
			 {"Speed 2", "'2' cannot follow here (at character 7)"},
			 {"* 2", "something is missing before '*' (at character 1)"},
			 {"1.2.3", "'1.2.3' is no number (at character 1)"},
			 {"Speed # 2", "'#' means nothing here (at character 7)"},
			 {"min 2", "min needs brackets: min(a, b) (at character 1)"},
			 {"min(2)", "min takes min(a, b), not 1 of them (at character 1)"},
			 {"if Speed > 1 then 2",
				 "an if needs an else: what it is when the condition does not hold (at character 20)"},
			 {"1 < Speed < 3", "only two things can be compared at a time: write a < b and b < c (at character 11)"}})
		CHECK_EQ(MistakeIn(text), message);
	CHECK_NE(MistakeIn("Speed and OnGround").find("compare it, as in Speed > 0"), std::string::npos);
	CHECK_NE(MistakeIn("OnGround * 2").find("if ... then 1 else 0"), std::string::npos);
	CHECK_NE(MistakeIn("if OnGround then 1 else false").find("has to be that too"), std::string::npos);
	CHECK_NE(MistakeIn("Speed == OnGround").find("is compared with"), std::string::npos);
	CHECK_NE(MistakeIn("Geschwindigkeit \xC3\xA4").find("no parameter"), std::string::npos);
	CHECK_NE(MistakeIn("\xC3\xA4").find("this letter means nothing here"), std::string::npos);

	// However deep, it is a message and not a crash.
	for (const char* piece : {"(", "-", "not ", "if ", "2 ^ ", "abs("})
	{
		std::string deep;
		for (int i = 0; i < 100000; i++)
			deep += piece;
		CHECK_FALSE(MistakeIn(deep).empty());
	}
	std::string wide = "1";
	for (int i = 0; i < 1000; i++)
		wide += " + (2 * (3 - 1))";
	CHECK_EQ(ResultOf(wide.c_str()), 4001);
	std::string open;
	for (int i = 0; i < 90; i++)
		open += "1 + (";
	CHECK_EQ(ResultOf((open + "1" + std::string(90, ')')).c_str()), 91); // Needs more room than the usual.
}

TEST_CASE("Names in formulas")
{
	for (const char* good : {"Speed", "speed_2", "_x", "Angle"})
		CHECK(CheckFormulaName(good));
	for (const char* bad : {"", "2nd", "On Ground", "a-b", "and", "Pi", "MIN",
			 "Gr\xC3\xB6\xC3\x9F"
			 "e"})
		CHECK_FALSE(CheckFormulaName(bad));
	CHECK_EQ(RenameInFormula("Speed > 1 and speed < SpeedMax", "Speed", "Pace"), "Pace > 1 and Pace < SpeedMax");
	CHECK_EQ(RenameInFormula("x+xx*x", "x", "y"), "y+xx*y");
	CHECK_EQ(RenameInFormula("", "x", "y"), "");
}

TEST_SUITE_END();
