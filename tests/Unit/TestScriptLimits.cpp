// Scripts that mean harm, or that nobody has thought through: whatever they do, the program goes on, and says what was
// wrong.
#include "Engine/Core/Text.h"
#include "Engine/Script/ScriptBook.h"
#include "Engine/Script/ScriptState.h"
#include "ScriptFixture.h"

#include <chrono>

using namespace Engine;

namespace
{

std::string ProblemOf(const Scripted& stage, size_t index = 0)
{
	const std::vector<ScriptProblem>& problems = stage.Game->Scripts().Problems();
	return index < problems.size() ? problems[index].What.Describe() : "no problem";
}

double SecondsOf(const std::function<void()>& work)
{
	const auto began = std::chrono::steady_clock::now();
	work();
	return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
}

} // namespace

TEST_SUITE_BEGIN("ScriptLimits");

TEST_CASE("A metatable that refuses to be changed stops its script")
{
	Scripted stage;
	const char* text = "return setmetatable({}, setmetatable({}, { __newindex = function() error('boom') end }))";
	stage.PutText(text);
	stage.Play();
	stage.Step(2);
	stage.Write("Thing", std::string(text) + "\n");
	stage.Step(2);
	CHECK_EQ(stage.Run("1 + 1"), Json(2));
}

TEST_CASE("What Lua cannot tell anybody does not end the program")
{
	Scripted stage;
	const std::vector<ScriptFunction> none;
	ScriptState state(stage.Assets, nullptr, 1, none);
	lua_pushinteger(state.Lua(), 5);
	CHECK_THROWS_AS(lua_getfield(state.Lua(), -1, "Name"), ScriptBroken);
}

TEST_CASE("Nothing of a script runs while memory is cleaned up")
{
	Scripted stage;
	stage.Write("Thing", R"(local Thing = {}
function Thing:Create()
	if Shared.Once then return end
	Shared.Once = true
	Shared.Meta = getmetatable(self)
	if type(Shared.Meta) == "table" then
		Shared.Meta.__gc = function() Shared.HasRun = true end
	end
	World.Create("Other"):AddScript("Scripts/Thing.lua")
end
function Thing:Update() if self.Entity.Name == "Other" then self.Entity:Destroy() end end
return Thing)");
	stage.Write("Late", R"(local meta = { __index = {} }
local Late = setmetatable({}, meta)
meta.__gc = function() Shared.HasRun = true end
return Late)");
	stage.Put("Thing", {{.Script = stage.Assets.FindFile("Scripts/Thing.lua")->Id}});
	stage.Put("Late", {{.Script = stage.Assets.FindFile("Scripts/Late.lua")->Id}});
	stage.Play();
	stage.Step(3);
	stage.Write("Late", R"(local meta = { __index = {} }
local Late = setmetatable({}, meta)
meta.__gc = function() Shared.HasRun = true end
function Late:Update() end
return Late)");
	stage.Step(2);
	stage.Run("for i = 1, 200 do local all = {} for j = 1, 5000 do all[j] = { i } end end");
	stage.Step(2);
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("Shared.HasRun == nil"), Json(true));
	CHECK_EQ(stage.Run("type(Shared.Meta)"), Json("string"));
}

TEST_CASE("A table that holds itself a thousand times is not written out")
{
	Scripted stage;
	stage.Play();
	const std::string big = "local t = { 1 } for i = 1, 8 do t = { t, t, t, t, t, t, t, t, t, t } end ";
	CHECK_CONTAINS(stage.Refuse(big + "return t"), "is too large");
	CHECK_CONTAINS(stage.Refuse(big + "World.Create('A', { Transform = { Position = t } })"), "is too large");
	CHECK_CONTAINS(
		stage.Refuse("local s = string.rep('x', 1000000) local t = {} for i = 1, 1000 do t[i] = s end return t"),
		"is too large");
}

TEST_CASE("There is a most of entities")
{
	Scripted stage;
	stage.Play();
	World& world = stage.Game->Content();
	const Entity some = world.Create("Some");
	for (int i = 0; i < 9; i++)
		world.Create("One", some);
	while (world.Count() < 249'985)
		world.Create("Other");
	CHECK_EQ(stage.Run("World.Find('Some'):Copy().Name"), Json("Some"));
	CHECK_CONTAINS(stage.Refuse("World.Find('Some'):Copy()"), "249995 entities already");
	CHECK_CONTAINS(stage.Refuse("for i = 1, 10 do World.Create('a') end"), "250000 entities already");
	CHECK_EQ(world.Count(), 250'000);
}

TEST_CASE("Destroying may bring forth more to destroy without holding up the step")
{
	Scripted stage;
	stage.PutText(R"(local Thing = {}
function Thing:Destroy()
	Shared.Times = (Shared.Times or 0) + 1
	local next = World.Create("Next")
	next:AddScript("Scripts/Thing.lua")
	next:Destroy()
end
return Thing)");
	stage.Play();
	stage.Step();
	stage.Run("World.Find('Thing'):Destroy()");
	stage.Step(3);
	stage.ExpectNoProblems();
	CHECK_GT(stage.Run("Shared.Times").AsReal(), 3);
	CHECK_LT(stage.Run("Shared.Times").AsReal(), 200);
}

TEST_CASE("Reading a script's table gives it no chance to change the game")
{
	Scripted stage;
	const AssetId first = stage.Write("First", "return { Update = function() Shared.A = (Shared.A or 0) + 1 end }");
	stage.Write("Third", "return { Update = function() Shared.C = (Shared.C or 0) + 1 end }");
	const AssetId second = stage.Write("Second", R"(return setmetatable({}, { __index = function(_, name)
	if name == "Create" then World.Find("X"):AddScript("Scripts/Third.lua") end
end }))");
	stage.Put("X", {{.Script = first}, {.Script = second}});
	stage.Play();
	stage.Step(4);
	CHECK_CONTAINS(ProblemOf(stage), "works only while a game is played");
	CHECK_EQ(stage.Run("Shared.A"), Json(4));
	CHECK_EQ(stage.Run("Shared.C"), Json());
}

TEST_CASE("Memory that runs out while a script begins leaves nothing half made")
{
	Scripted stage;
	stage.Put("Other", {{.Script = stage.Write("Other", "return { Values = { {'Speed', 1} } }")}});
	const Entity thing = stage.PutText(R"(local Thing = {}
function Thing:Create()
	self.Parts = {}
	for _, size in ipairs{ 1000000, 10000, 100, 1 } do self.Parts[#self.Parts + 1] = string.rep("x", size) end
end
function Thing:Update()
	Shared.Steps = (Shared.Steps or 0) + 1
	if Shared.Steps > 1 then return end
	Shared.Failed = 0
	local last
	for _, part in ipairs(self.Parts) do
		pcall(function() while true do last = { last, part .. 1 } end end)
	end
	for i = 1, 5 do
		if not pcall(self.Entity.AddScript, self.Entity, "Scripts/Other.lua") then Shared.Failed = Shared.Failed + 1 end
	end
end
return Thing)");
	stage.Play();
	stage.Step(3);
	stage.ExpectNoProblems();
	CHECK_GT(stage.Run("Shared.Failed").AsReal(), 0);
	CHECK_EQ(stage.Run("Shared.Steps"), Json(3)); // Still once in each step.
	CHECK_EQ(stage.Run("#entity.Scripts.List", thing), Json(6));
	stage.Step();
	CHECK_EQ(stage.Game->Scripts().Counts().Running, 7);
	CHECK_EQ(stage.Run("entity:Script('Other') ~= nil", thing), Json(true));
}

TEST_CASE("Memory that is taken in many sizes one after another leaves room for the engine")
{
	Scripted stage;
	stage.PutText(R"(local Thing = {}
function Thing:Create() self.Part = string.rep("x", 100000) end
function Thing:Update()
	Shared.Steps = (Shared.Steps or 0) + 1
	if Shared.Steps > 4 then return end
	pcall(function() -- A block that comes back is only used for others of its size.
		local last, part, i = nil, self.Part, 0
		for i = 1, Shared.Steps do part = part .. part end
		while true do i = i + 1 last = { last, part .. i } end
	end)
	if Shared.Steps == 4 then -- And now whatever is left in the small sizes.
		pcall(function() while true do Shared.Kept = { Shared.Kept, A = 1, B = 2, C = 3, D = 4, E = 5 } end end)
		pcall(function() while true do Shared.Kept = { Shared.Kept, A = 1, B = 2, C = 3 } end end)
		pcall(function() while true do Shared.Kept = { Shared.Kept } end end)
	end
end
return Thing)");
	const AssetId small = stage.Write("Small", "return { Update = function() end }");
	stage.Put("Small", {{.Script = small}});
	stage.Play();
	stage.Step(6);
	for (int i = 0; i < 2000; i++)
	{
		World& world = stage.Game->Content();
		world.Add(world.Create("Late"), Scripts{{{.Script = small}}});
	}
	stage.Step(2);
	CHECK_EQ(stage.Game->Scripts().Counts().Stopped, 0);
	CHECK_EQ(stage.Game->Scripts().Counts().Running, 2002);
}

TEST_CASE("Where something lies in memory does not show")
{
	Scripted stage;
	std::string seen[2];
	std::unique_ptr<Simulation> before; // Both are there at once, so they lie in different places.
	for (std::string& each : seen)
	{
		stage.Play();
		each = WriteJson(stage.Run(R"(
local t = { tostring({}), string.format("%p", {}), tostring(function() end), tostring(coroutine.create(print)) }
return t)"),
			JsonStyle::Compact);
		before = std::move(stage.Game);
	}
	CHECK_EQ(seen[0], seen[1]);
}

TEST_CASE("Of a very long text only the beginning is told")
{
	Scripted stage;
	stage.PutText("return { Update = function() print(('x'):rep(10000000)) error(('y'):rep(10000000)) end }");
	stage.Play();
	const uint64_t before = Log::LastNumber();
	stage.Step();
	CHECK_LT(ProblemOf(stage).size(), 20'000);
	const std::vector<LogEntry> lines = Log::ReadAfter(before);
	REQUIRE_GE(lines.size(), 2);
	for (const LogEntry& line : lines)
		CHECK_LT(line.Message.size(), 20'000);
}

TEST_CASE("A thousand different mistakes are enough")
{
	Scripted stage;
	const AssetId script = stage.Write("Thing", "return { Update = function(self) error(self.Entity.Id) end }");
	for (int i = 0; i < 1100; i++)
		stage.Scene.Add(stage.Scene.Create("Thing"), Scripts{{{.Script = script}}});
	Log::SetEcho(false);
	stage.Play();
	stage.Step();
	Log::SetEcho(true);
	CHECK_EQ(stage.Game->Scripts().Problems().size(), 1000);
	CHECK_EQ(stage.Game->Scripts().Counts().Stopped, 1100);
}

TEST_CASE("Text that is none does not get into the game")
{
	Scripted stage;
	const Entity thing = stage.PutText("return { Update = function() error('bad \\xff text') end }");
	stage.Play();
	CHECK_CONTAINS(stage.Refuse("World.Create('\\xff')", thing), "UTF-8");
	CHECK_CONTAINS(stage.Refuse("entity.Name = '\\xff'", thing), "UTF-8");
	stage.Run("print('\\xff')");
	stage.Step();
	REQUIRE_EQ(stage.Game->Scripts().Problems().size(), 1);
	CHECK_FALSE(FindInvalidUtf8(ProblemOf(stage)).has_value());
	CHECK_CONTAINS(ProblemOf(stage), "text");
}

TEST_SUITE_END();

// These take their time, all of them, so they are a suite of their own.
TEST_SUITE_BEGIN("ScriptEnds");

TEST_CASE("One call of Lua's own functions comes to an end as well")
{
	const char* line = "";
	bool isGood = false;
	SUBCASE("repeating nothing")
	{
		line = "assert(('').rep('', 1e18 // 1 | 0) == '')";
		isGood = true;
	}
	SUBCASE("moving")
	{
		line = "table.move({}, 1, 10 ^ 15 // 1 | 0, 2)";
	}
	SUBCASE("inserting")
	{
		line = "table.insert(setmetatable({}, { __len = function() return 10 ^ 15 // 1 | 0 end }), 1, 0)";
	}
	SUBCASE("joining")
	{
		line = "table.concat(setmetatable({}, { __index = function() return '' end }), '', 1, 10 ^ 15 // 1 | 0)";
	}
	SUBCASE("finding")
	{
		line = "string.find(('a'):rep(1000), ('a-'):rep(20) .. 'b')";
	}
	SUBCASE("finding pairs")
	{
		line = "string.find(('('):rep(3000000), '%b()')";
	}
	SUBCASE("finding plain text")
	{
		line = "local s = ('a'):rep(20000000) string.find(s .. s, s .. 'b', 1, true)";
	}
	SUBCASE("coroutines")
	{
		line = "while true do coroutine.wrap(function() for i = 1, 90000 do end end)() end";
	}
	SUBCASE("coroutines that catch")
	{
		line = "while true do pcall(coroutine.wrap(function() while true do end end)) end";
	}
	SUBCASE("many small ones of the engine")
	{
		line = "for i = 1, 20000 do World.Create('a') end while true do World.Find('b') end";
	}
	CAPTURE(line);
	Scripted stage;
	stage.Play();
	ScriptWorld::Answer answer;
	const double seconds = SecondsOf([&] { answer = stage.Game->Scripts().Evaluate(line, {}); });
	REQUIRE_EQ(answer.Problem.empty(), isGood);
	if (!isGood)
		CHECK_CONTAINS(answer.Problem[0].What.Message, "does not come to an end");
	CHECK_LT(seconds, 30); // Three times what is given, because others work on this computer too.
	CHECK_EQ(stage.Run("1 + 1"), Json(2));
	CHECK_EQ(stage.Run("string.find('abc', 'b')"), Json(2));
}

TEST_CASE("What scripts write in their files is held to the same limits where nothing is played")
{
	Scripted stage;
	const ScriptPage page =
		ScriptBook(stage.Assets).Check("table.move({}, 1, 10 ^ 15 // 1 | 0, 2) return {}", "Now.lua");
	REQUIRE_EQ(page.Problem.size(), 1);
	CHECK_CONTAINS(page.Problem[0].What.Describe(), "does not come to an end");
}

TEST_SUITE_END();
