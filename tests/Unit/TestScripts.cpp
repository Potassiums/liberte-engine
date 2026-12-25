// When scripts are called, and what happens to them.
#include "Engine/Script/ScriptBook.h"
#include "Engine/World/Scene.h"
#include "Unit/PhysicsFixture.h"
#include "Unit/ScriptFixture.h"

#include <algorithm>
#include <format>

TEST_SUITE_BEGIN("Scripts");

namespace Engine
{

static std::string ProblemOf(Scripted& stage)
{
	const std::vector<ScriptProblem>& problems = stage.Game->Scripts().Problems();
	REQUIRE_EQ(problems.size(), 1);
	return problems.front().What.Describe();
}

TEST_CASE("A script is created once and then called in every step, before and after the physics")
{
	Scripted stage;
	const Entity thing = stage.PutText(R"(
local Thing = {}
function Thing:Create() self.Said = "Create" end
function Thing:FixedUpdate(seconds) self.Said = self.Said .. " Fixed" .. Game.Step() end
function Thing:Update(seconds)
	self.Said = self.Said .. " Update" .. Game.Step()
	self.Seconds = seconds
end
return Thing
)");
	stage.Play();
	CHECK_EQ(stage.Game->Scripts().Counts().Running, 0);
	stage.Step(2);
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.Said", thing), Json("Create Fixed1 Update1 Fixed2 Update2"));
	CHECK_EQ(stage.Run("self.Seconds", thing), Json(1.0 / 60));
	CHECK_EQ(stage.Run("Game.Seconds()"), Json(2.0 / 60));
	CHECK_EQ(stage.Game->Scripts().Counts().Running, 1);
	CHECK_GT(stage.Game->Scripts().Counts().Bytes, 1000);
}

TEST_CASE("Every entity has a self of its own, and what the script's table has is there for all")
{
	Scripted stage;
	const AssetId script = stage.Write("Counter", R"(
local Counter = { Together = 0 }
Counter.Values = { {"Step", 1} }
function Counter:Create() self.Count = 0 end
function Counter:Update()
	self.Count = self.Count + self.Step
	Counter.Together = Counter.Together + self.Step
end
return Counter
)");
	const Entity first = stage.Put("First", {{.Script = script}});
	const Entity second = stage.Put("Second", {{.Script = script, .Values = {{.Name = "Step", .Value = 10}}}});
	stage.Play();
	stage.Step(3);
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.Count", first), Json(3));
	CHECK_EQ(stage.Run("self.Count", second), Json(30));
	CHECK_EQ(stage.Run("self.Together", second), Json(33));
}

TEST_CASE("Create runs in the order of the outliner, when all of them have their values")
{
	Scripted stage;
	const AssetId script = stage.Write("Named", R"(
local Named = {}
Named.Values = { {"Friend", Kind = "Entity"} }
function Named:Create()
	Shared.Order = (Shared.Order or "") .. self.Entity.Name
	if self.Friend then
		self.Sees = self.Friend:Script("Named").Entity.Name
	end
end
return Named
)");
	const Entity a = stage.Put("A", {{.Script = script}});
	stage.Put("B", {{.Script = script}}, a);
	const Entity c = stage.Put("C", {{.Script = script}});
	stage.Scene.TryGet<Scripts>(a)->List[0].Values = {{.Name = "Friend", .Entity = stage.Scene.IdOf(c)}};
	stage.Play();
	stage.Step();
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("Shared.Order"), Json("ABC"));
	CHECK_EQ(stage.Run("self.Sees", a), Json("C"));
	CHECK(stage.Run("self.Friend", c).IsNull());
}

TEST_CASE("A mistake names the file, the line and how it came there, and stops only that script")
{
	Scripted stage;
	const Entity broken = stage.PutText(R"(local Thing = {}
local function Deep(what)
	return what.Missing.Name
end
function Thing:Update()
	self.Times = (self.Times or 0) + 1
	Deep({})
end
return Thing
)");
	const Entity good = stage.Put("Good", {{.Script = stage.Write("Good", R"(
local Good = {}
function Good:Update() self.Times = (self.Times or 0) + 1 end
return Good
)")}});
	const uint64_t before = Log::LastNumber();
	stage.Play();
	stage.Step(5);
	const ScriptProblem problem = stage.Game->Scripts().Problems().at(0);
	CHECK_EQ(problem.What.What.File, "Scripts/Thing.lua");
	CHECK_EQ(problem.What.What.Line, 3);
	CHECK_CONTAINS(problem.What.What.Message, "attempt to index a nil value (field 'Missing')");
	REQUIRE_GE(problem.What.Trace.size(), 2);
	CHECK_EQ(problem.What.Trace[0].Line, 3);
	CHECK_EQ(problem.What.Trace[1].Line, 7);
	CHECK_EQ(problem.What.Trace[1].File, "Scripts/Thing.lua");
	CHECK_EQ(problem.What.Trace[0].Function, "Deep");
	CHECK_EQ(problem.What.Trace[1].Function, "Update");
	CHECK_EQ(problem.Function, "Update");
	CHECK_EQ(problem.EntityName, "Thing");
	CHECK_EQ(problem.Entity, stage.Scene.IdOf(broken));
	CHECK_EQ(problem.Step, 1);
	CHECK_EQ(stage.Run("self.Times", broken), Json(1)); // Not called again.
	CHECK_EQ(stage.Run("self.Times", good), Json(5));
	CHECK_EQ(stage.Game->Scripts().Counts().Stopped, 1);
	int lines = 0;
	for (const LogEntry& entry : Log::ReadAfter(before))
		lines += entry.Level == LogLevel::Error && entry.Source == "Script";
	CHECK_EQ(lines, 1);
}

TEST_CASE("The same mistake of many is one problem")
{
	Scripted stage;
	const AssetId script = stage.Write("Bad", "local Bad = {}\nfunction Bad:Update() error('no') end\nreturn Bad\n");
	for (int i = 0; i < 20; i++)
		stage.Put("Bad", {{.Script = script}});
	stage.Play();
	stage.Step();
	REQUIRE_EQ(stage.Game->Scripts().Problems().size(), 1);
	CHECK_EQ(stage.Game->Scripts().Problems()[0].Times, 20);
	CHECK_EQ(stage.Game->Scripts().Counts().Stopped, 20);
}

TEST_CASE("A file that cannot be used says so once, and the rest plays on")
{
	const char* texts[][2] = {
		{"local Thing = {}\nfunction Thing:Update( end\nreturn Thing", "Scripts/Thing.lua:2:"},
		{"local Thing = {}\nfunction Thing:Update() end", "return Player"},
		{"return 5", "has to return a table, not the number 5"},
		{"return { Update = 5 }", "'Update' has to be a function"},
		{"local x = Input.IsDown('Jump')\nreturn {}", "works only while a game is played"},
		{"Speed = 4\nreturn {}", "Write 'local Speed'"},
		{"local a = Spede\nreturn {}", "there is nothing called 'Spede'"},
		{"return { Values = { Speed = 4 } }", "{ {\"Speed\", 4} } instead of { Speed = 4 }"},
		{"return { Values = { {\"Speed\", 4, Mni = 3} } }", "Did you mean 'Min'?"},
		{"return { Values = { {\"Speed\", 4, Min = 5} } }", "at least 5"},
		{"return { Values = { {\"Speed\"} } }", "needs a start value"},
		{"return { Values = { {\"Shot\", Kind = \"Sond\"} } }", "Did you mean 'Sound'?"},
		{"return { Values = { {\"Entity\", 4} } }", "every script has something called 'Entity' already"},
		{"return { Values = { {\"Go\", 4} }, Go = print }", "the script has something else called 'Go'"},
		{"return { Values = { {\"How\", \"Fast\", Choices = {\"Slow\", \"Quick\"}} } }", "one of Slow or Quick"},
	};
	for (const auto& [text, message] : texts)
	{
		Scripted stage;
		stage.PutText(text);
		stage.Play();
		stage.Step(3);
		INFO(text);
		CHECK_CONTAINS(ProblemOf(stage), message);
		CHECK_CONTAINS(ProblemOf(stage), "Scripts/Thing.lua");
		CHECK_EQ(stage.Game->Scripts().Problems()[0].Times, 1);
	}
}

TEST_CASE("What does not end is stopped, also inside of pcall")
{
	Scripted stage;
	const Entity thing = stage.PutText(R"(local Thing = {}
function Thing:Create() self.Left = "no" end
function Thing:Update()
	pcall(function() while true do end end)
	self.Left = "yes"
	while true do end
end
return Thing
)");
	const Entity other = stage.Put("Other", {{.Script = stage.Write("Other", R"(
local Other = {}
function Other:Update() self.Sum = 0; for i = 1, 200000 do self.Sum = self.Sum + 1 end end
return Other
)")}});
	stage.Play();
	stage.Step(2);
	CHECK_CONTAINS(ProblemOf(stage), "does not come to an end");
	CHECK_EQ(stage.Run("self.Left", thing), Json("no"));
	CHECK_EQ(stage.Run("self.Sum", other), Json(200000)); // The next one may begin to count anew.
}

TEST_CASE("A script that wants too much memory is stopped, and the memory comes back")
{
	Scripted stage;
	const Entity thing = stage.PutText(R"(local Thing = {}
function Thing:Update()
	if not self.Done then
		self.Done = true
		local all = {}
		for i = 1, 100000 do all[i] = string.rep("x", 100000) .. i end
	end
end
return Thing
)");
	stage.Play();
	stage.Step();
	CHECK_CONTAINS(ProblemOf(stage), "512 MB");
	CHECK_EQ(stage.Run("1 + 1", thing), Json(2));
}

TEST_CASE("When all memory is gone the engine still gets what it needs itself")
{
	Scripted stage;
	// It keeps what it could get, down to the last small piece.
	stage.PutText(R"(local Thing = {}
function Thing:Update()
	local all = {}
	Shared.All = Shared.All or all
	for _, size in ipairs{ 1000000, 10000, 100, 1 } do
		pcall(function()
			while true do
				local more = { all = Shared.All.last, text = string.rep("x", size) .. #Shared.All }
				Shared.All.last = more
			end
		end)
	end
end
return Thing
)");
	const AssetId small = stage.Write("Small", "return { Update = function(self) self.List = {} end }");
	for (int i = 0; i < 200; i++)
		stage.Put("Small", {{.Script = small}});
	stage.Play();
	stage.Step(2);
	for (int i = 0; i < 200; i++) // More comes to it while there is nothing left.
	{
		World& world = stage.Game->Content();
		world.Add(world.Create("Late"), Scripts{{{.Script = small}}});
	}
	stage.Step(2);
	CHECK_FALSE(stage.Game->Scripts().Problems().empty());
}

TEST_CASE("Tables that resist being read are a mistake of the script, not the end of the program")
{
	Scripted stage;
	const char* resists = "{ __index = function(_, name) error('asked for ' .. tostring(name)) end, "
						  "__len = function() error('asked how long') end, __pairs = function() error('no') end }";
	SUBCASE("a script itself")
	{
		stage.PutText(std::format("return setmetatable({{}}, {})", resists));
		stage.Play();
		stage.Step();
		CHECK_CONTAINS(ProblemOf(stage), "Scripts/Thing.lua:1: asked for Create");
		CHECK_CONTAINS(ScriptBook(stage.Assets)
						   .Check(std::format("return setmetatable({{}}, {})", resists), "Now.lua")
						   .Problem.at(0)
						   .What.Describe(),
			"asked for Create");
	}
	SUBCASE("a script that is read without an end")
	{
		stage.PutText("return setmetatable({}, { __index = function() while true do end end })");
		stage.Play();
		stage.Step();
		CHECK_CONTAINS(ProblemOf(stage), "does not come to an end");
	}
	SUBCASE("its values")
	{
		stage.PutText(std::format("return {{ Values = {{ setmetatable({{}}, {}) }} }}", resists));
		stage.Play();
		stage.Step();
		CHECK_CONTAINS(ProblemOf(stage), "asked for");
	}
	SUBCASE("an answer")
	{
		stage.Play();
		stage.Step();
		CHECK_EQ(WriteJson(stage.Run(std::format("return setmetatable({{}}, {})", resists)), JsonStyle::Compact), "{}");
		CHECK_EQ(WriteJson(stage.Run("return setmetatable({}, { __len = function() return 1e15 // 1 | 0 end })"),
					 JsonStyle::Compact),
			"{}");
	}
	SUBCASE("a mistake that cannot be told")
	{
		const std::string fails = "error(setmetatable({}, { __tostring = function() error('again') end }))";
		stage.PutText(std::format("return {{ Update = function() {} end }}", fails));
		stage.Put("Other", {{.Script = stage.Write("Other",
								 std::format("return {{ Create = function(self) self:Run(function() Wait(0) {} end) "
											 "end }}",
									 fails))}});
		stage.Play();
		stage.Step(3);
		CHECK_EQ(stage.Game->Scripts().Problems().size(), 2);
		for (const ScriptProblem& problem : stage.Game->Scripts().Problems())
			CHECK_FALSE(problem.What.What.Message.empty());
	}
	SUBCASE("what would run when nobody can stop it")
	{
		stage.Play();
		CHECK_CONTAINS(
			stage.Refuse("setmetatable({}, { __gc = function() while true do end end })"), "'__gc' is not there");
		CHECK_EQ(stage.Run("return getmetatable(setmetatable({}, { __name = 'Own' })).__name"), Json("Own"));
		CHECK_CONTAINS(stage.Refuse("setmetatable(3, {})"), "table");
	}
	CHECK_EQ(stage.Run("1 + 1"), Json(2));
}

TEST_CASE("Time passes in steps: after, again and again, and in the middle of a function")
{
	Scripted stage;
	const Entity thing = stage.PutText(R"(
local Thing = {}
function Thing:Create()
	self.Said = {}
	local function say(what) self.Said[#self.Said + 1] = what .. "@" .. Game.Step() end
	self:After(0.1, function(me) say(me == self and "after" or "wrong") end)
	self.Again = self:Every(0.05, function() say("every") end)
	self:After(0.12, function() self.Again:Stop() end)
	self.Never = self:After(1, function() say("never") end)
	self:Run(function()
		say("begin")
		Wait(0.2)
		say("waited")
		WaitUntil(function() return Game.Step() >= 20 end)
		say("until")
		Wait()
		say("end")
	end)
end
return Thing
)");
	stage.Play();
	stage.Step(5);
	CHECK_EQ(stage.Run("self.Never:IsWaiting()", thing), Json(true));
	stage.Run("self.Never:Stop()", thing);
	CHECK_EQ(stage.Run("self.Never:IsWaiting()", thing), Json(false));
	stage.Step(75);
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("table.concat(self.Said, ' ')", thing),
		Json("begin@1 every@4 after@7 every@7 waited@13 until@20 end@21"));
}

TEST_CASE("A mistake in a timer or in the middle of a function is told as any other")
{
	for (const char* begin :
		{"self:After(0, function() error('here') end)", "self:Every(0.1, function() error('here') end)",
			"self:Run(function() Wait(0.1) error('here') end)", "self:Run(function() error('here') end)",
			"self:Run(function() WaitUntil(function() error('here') end) end)"})
	{
		Scripted stage;
		stage.PutText(std::format("local Thing = {{}}\nfunction Thing:Create()\n{}\nend\nfunction Thing:Update() "
								  "self.Runs = Game.Step() end\n"
								  "return Thing",
			begin));
		stage.Play();
		stage.Step(10);
		INFO(begin);
		CHECK_CONTAINS(ProblemOf(stage), "Scripts/Thing.lua:3: here");
		CHECK_EQ(stage.Game->Scripts().Counts().Stopped, 1);
	}
}

TEST_CASE("What is destroyed is there until all had their turn, and hears of it")
{
	Scripted stage;
	const AssetId script = stage.Write("Mortal", R"(
local Mortal = {}
function Mortal:Update()
	if self.Entity.Name == "Killer" and Game.Step() == 2 then
		local victim = World.Find("Victim")
		victim:Destroy()
		victim:Destroy()
		self.Alive = victim:IsAlive()
		self.Name = victim.Name
		self.Found = World.Find("Victim")
		self.Victim = victim
	end
end
function Mortal:Destroy()
	Shared.Last = (Shared.Last or "") .. self.Entity.Name .. " "
end
return Mortal
)");
	const Entity killer = stage.Put("Killer", {{.Script = script}});
	const Entity victim = stage.Put("Victim", {{.Script = script}});
	stage.Put("Child", {{.Script = script}}, victim);
	stage.Play();
	stage.Step(2);
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.Alive", killer), Json(false));
	CHECK_EQ(stage.Run("self.Name", killer), Json("Victim"));
	CHECK(stage.Run("self.Found", killer).IsNull());
	CHECK_EQ(stage.Run("Shared.Last", killer), Json("Victim Child "));
	CHECK_EQ(stage.Playing(victim), Entity::None);
	CHECK_EQ(stage.Run("self.Victim:IsAlive()", killer), Json(false));
	CHECK_CONTAINS(stage.Refuse("self.Victim.Name", killer), "not there any more");
	CHECK_EQ(stage.Game->Scripts().Counts().Running, 1);
}

TEST_CASE("Entities that a script makes have theirs at once, and are the same in every run")
{
	Scripted stage;
	stage.Write("Coin", R"(
local Coin = {}
Coin.Values = { {"Worth", 1, Min = 0, Whole = true} }
function Coin:Create() self.IsReady = true end
return Coin
)");
	const Entity thing = stage.PutText(R"(
local Thing = {}
function Thing:Update()
	if Game.Step() ~= 1 then return end
	local coin = World.Create("Coin", { Transform = { Position = Vec3(1, 2, 3) }, Body = { Mass = 2 } }, self.Entity)
	local script = coin:AddScript("Scripts/Coin.lua", { Worth = 5 })
	self.Ready = script.IsReady
	self.Worth = script.Worth
	self.Copy = coin:Copy()
	self.Coin = coin
end
return Thing
)");
	std::vector<Json> ids;
	for (int run = 0; run < 2; run++)
	{
		stage.Play();
		stage.Step(2);
		stage.ExpectNoProblems();
		CHECK_EQ(stage.Run("self.Ready", thing), Json(true));
		CHECK_EQ(stage.Run("self.Worth", thing), Json(5));
		CHECK_EQ(stage.Run("self.Coin.Parent == self.Entity", thing), Json(true));
		CHECK_EQ(stage.Run("self.Copy ~= self.Coin", thing), Json(true));
		CHECK_EQ(stage.Run("self.Copy:Script('Coin').Worth", thing), Json(5));
		CHECK_EQ(stage.Run("self.Copy.Body.Mass", thing), Json(2));
		CHECK_EQ(stage.Run("#World.FindAll('Co*')", thing), Json(2));
		CHECK_CONTAINS(
			stage.Refuse("self.Coin:AddScript('Scripts/Coin.lua', { Worht = 5 })", thing), "Did you mean 'Worth'?");
		CHECK_CONTAINS(stage.Refuse("self.Coin:AddScript('Scripts/Coin.lua', { Worth = -5 })", thing), "at least 0");
		CHECK_CONTAINS(
			stage.Refuse("self.Coin:AddScript('Scripts/Cion.lua')", thing), "Did you mean 'Scripts/Coin.lua'?");
		ids.push_back(stage.Run("self.Copy.Id", thing));
	}
	CHECK_EQ(ids[0], ids[1]);
}

TEST_CASE("Prefabs are values of scripts, and what is spawned is the same in every run")
{
	Scripted stage;
	const AssetId count = stage.Write("Count", R"(
local Count = {}
function Count:Create() Shared.Begun = (Shared.Begun or 0) + 1 end
function Count:Destroy() Shared.Ended = (Shared.Ended or 0) + 1 end
return Count
)");
	const AssetId script = stage.Write("Gun", R"(
local Gun = {}
Gun.Values = { {"Shot", Kind = "Prefab"} }
function Gun:Update()
	if self.Last then self.Last:Destroy() end
	self.Last = World.Spawn(self.Shot, Vec3(math.random(0, 9), 0, 0))
	self.Ids = (self.Ids or "") .. self.Last.Id .. tostring(self.Last.WorldPosition.x)
end
return Gun
)");
	World content(stage.Registry);
	const Entity shot = content.Create("Shot");
	content.Add(shot, Transform());
	content.Add(content.Create("Tip", shot), Scripts{{{.Script = count}}});
	const AssetId prefab = stage.WritePrefab("Shot", content);
	const Entity gun = stage.Put("Gun", {{.Script = script, .Values = {{.Name = "Shot", .Asset = prefab}}}});
	std::vector<Json> ids;
	for (int run = 0; run < 2; run++)
	{
		stage.Play({.Seed = 3});
		stage.Step(5);
		stage.ExpectNoProblems();
		CHECK_EQ(stage.Run("#World.FindAll('Shot')"), Json(1));
		CHECK_EQ(stage.Run("Shared.Begun"), Json(5));
		CHECK_EQ(stage.Run("Shared.Ended"), Json(4));
		ids.push_back(stage.Run("self.Ids", gun));
	}
	CHECK_EQ(ids[0], ids[1]);
}

TEST_CASE("Copies of prefabs in a scene are ordinary entities once it is played")
{
	Scripted stage;
	World content(stage.Registry);
	const Entity lamp = content.Create("Lamp");
	content.Add(lamp, Transform());
	content.Add(content.Create("Bulb", lamp), Transform());
	const AssetId prefab = stage.WritePrefab("Lamp", content);
	PrefabBook prefabs(stage.Registry, stage.Assets);
	const auto place = [&](World& world)
	{
		const Entity copy = world.Create("Copy");
		REQUIRE(MakeCopy(world, copy, {prefab, world.IdOf(copy), nullptr, {}}, *prefabs.Get(prefab)));
	};
	place(stage.Scene);
	{
		World next(stage.Registry);
		place(next);
		REQUIRE(SaveSceneFile(stage.Folder / "Scenes/Next.scene", next));
	}
	stage.Play();
	stage.Step();
	CHECK(stage.Game->Content().Links().empty());
	CHECK_FALSE(stage.Scene.Links().empty()); // The edited one is another.
	CHECK_EQ(stage.Run("World.Find('Copy'):Find('Bulb') ~= nil"), Json(true));
	stage.Run("World.Load('Scenes/Next.scene')");
	stage.Step();
	CHECK_EQ(stage.Game->Scripts().Scene(), "Scenes/Next.scene");
	CHECK_EQ(stage.Run("World.Find('Copy'):Find('Bulb') ~= nil"), Json(true));
	CHECK(stage.Game->Content().Links().empty());
	stage.ExpectNoProblems();
}

TEST_CASE("Things that touch are told of it, triggers too")
{
	Scripted stage;
	const AssetId script = stage.Write("Feeler", R"(
local Feeler = {}
function Feeler:Create() self.Said = "" end
function Feeler:OnTouch(touch)
	self.Said = self.Said .. "+" .. touch.Other.Name .. (touch.IsTrigger and "!" or "")
	self.Speed = touch.Speed
	self.Many = #self.Entity:Touches()
end
function Feeler:OnTouchEnd(touch) self.Said = self.Said .. "-" .. (touch.Other and touch.Other.Name or "gone") end
return Feeler
)");
	const Entity ball = stage.Put("Ball", {{.Script = script}});
	stage.Scene.TryGet<Transform>(ball)->Position = {0, 3, 0};
	stage.Scene.Add(ball, Collider{.Shape = ColliderShape::Sphere});
	stage.Scene.Add(ball, Body{});
	const Entity floor = stage.Put("Floor", {{.Script = script}});
	stage.Scene.TryGet<Transform>(floor)->Position = {0, -0.5f, 0};
	stage.Scene.Add(floor, Collider{.Size = {10, 1, 10}});
	const Entity gate = stage.Put("Gate", {{.Script = script}});
	stage.Scene.TryGet<Transform>(gate)->Position = {0, 1.8f, 0};
	stage.Scene.Add(gate, Collider{.Size = {1, 0.2f, 1}, .IsTrigger = true});
	stage.Play();
	stage.Step(90);
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.Said", ball), Json("+Gate!-Gate+Floor"));
	CHECK_EQ(stage.Run("self.Said", floor), Json("+Ball"));
	CHECK_EQ(stage.Run("self.Said", gate), Json("+Ball!-Ball"));
	CHECK_GT(stage.Run("self.Speed", floor).AsReal(), 5);
	CHECK_EQ(stage.Run("self.Many", floor), Json(1));
}

TEST_CASE("Another scene begins with nothing but what is Shared")
{
	Scripted stage;
	const AssetId script = stage.Write("Level", R"(
local Level = {}
function Level:Create()
	Shared.Visits = (Shared.Visits or 0) + 1
	self.Entity.Name = "Level " .. Shared.Visits
end
function Level:Update()
	if Shared.Visits == 1 then World.Load("Scenes/Next.scene") end
	if Shared.Visits == 2 and Game.Step() == 5 then World.Reload() end
end
function Level:Destroy() Shared.Ended = (Shared.Ended or 0) + 1 end
return Level
)");
	stage.Put("Level", {{.Script = script}});
	{
		World next(stage.Registry);
		next.Add(next.Create("Level"), Scripts{{{.Script = script}}});
		next.Create("Only here");
		REQUIRE(SaveSceneFile(stage.Folder / "Scenes/Next.scene", next));
	}
	stage.Play({.Scene = "Scenes/First.scene"});
	stage.Step(1);
	CHECK_EQ(stage.Game->Scripts().Scene(), "Scenes/Next.scene");
	stage.Step(7);
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("Shared.Visits"), Json(3));
	CHECK_EQ(stage.Run("Shared.Ended"), Json(2));
	CHECK_EQ(stage.Run("World.Scene()"), Json("Scenes/Next.scene"));
	CHECK_EQ(stage.Run("World.Find('Only here') ~= nil and World.Find('Level 3') ~= nil"), Json(true));
	CHECK_EQ(stage.Run("#World.Roots()"), Json(2));
	CHECK_CONTAINS(stage.Refuse("World.Load('Scenes/Nxt.scene')"), "Scenes/Nxt.scene");
}

TEST_CASE("Whoever is destroyed by a change of scene has no say in it any more")
{
	Scripted stage;
	const AssetId script = stage.Write("Level", R"(
local Level = {}
function Level:Update() if Game.Step() == 1 then World.Load("Scenes/Menu.scene") end end
function Level:Destroy()
	if not self.Entity.Name:find("Menu") then
		World.Load("Scenes/Win.scene")
		World.Create("Left"):AddScript("Scripts/Level.lua")
	end
end
return Level
)");
	stage.Put("Level", {{.Script = script}});
	for (const char* name : {"Menu", "Win"})
	{
		World next(stage.Registry);
		next.Add(next.Create(name), Scripts{{{.Script = script}}});
		REQUIRE(SaveSceneFile(stage.Folder / std::format("Scenes/{}.scene", name), next));
	}
	stage.Play({.Scene = "Scenes/First.scene"});
	stage.Step(4);
	CHECK_EQ(stage.Run("World.Scene()"), Json("Scenes/Menu.scene"));
	CHECK_EQ(stage.Run("World.Roots()[1].Name"), Json("Menu"));
	CHECK_EQ(stage.Run("#World.Roots()"), Json(1));
	CHECK_EQ(stage.Game->Scripts().Counts().Running, 1);
}

TEST_CASE("Nobody is destroyed who was not created")
{
	Scripted stage;
	stage.Put("First", {{.Script = stage.Write("First", R"(
return { Create = function() World.Find("Second"):Destroy() end })")}});
	stage.Put("Second", {{.Script = stage.Write("Second", R"(
local Second = {}
function Second:Create() self.List = {} end
function Second:Destroy() Shared.Count = #self.List end
return Second)")}});
	stage.Play();
	stage.Step(2);
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("Shared.Count"), Json());
	CHECK_EQ(stage.Run("World.Find('Second')"), Json());
}

TEST_CASE("A Wait that was refused does not count for the next one")
{
	Scripted stage;
	const Entity thing = stage.PutText(R"(
local Thing = {}
function Thing:Create()
	self:Run(function()
		self.IsGood, self.Why = pcall(function() table.sort({ 2, 1 }, function() Wait(100) end) end)
		coroutine.yield()
		self.WentOn = Game.Step()
	end)
end
return Thing)");
	stage.Play();
	stage.Step(3);
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.IsGood", thing), Json(false));
	CHECK_CONTAINS(stage.Run("self.Why", thing).AsString(), "cannot wait");
	CHECK_EQ(stage.Run("self.WentOn", thing), Json(2));
}

TEST_CASE("The game can end itself")
{
	Scripted stage;
	stage.PutText("local T = {}\nfunction T:Update() if Game.Step() == 3 then Game.Quit() end end\nreturn T");
	stage.Play();
	stage.Step(2);
	CHECK_FALSE(stage.Game->WantsToQuit());
	stage.Game->Advance(0.2);
	CHECK(stage.Game->WantsToQuit());
	CHECK_EQ(stage.Game->StepCount(), 3);
}

TEST_CASE("Scripts use each other's files")
{
	Scripted stage;
	stage.Write("Tools/Numbers",
		"local N = { Read = 0 }\nN.Read = N.Read + 1\nfunction N.Double(x) return 2 * x end\nreturn N");
	const Entity thing = stage.PutText(R"(
local Numbers = require "Scripts/Tools/Numbers"
local Same = require "Scripts.Tools.Numbers"
local Thing = {}
function Thing:Create() self.Four = Numbers.Double(2); self.Same = Numbers == Same end
return Thing
)");
	stage.Play();
	stage.Step();
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.Four", thing), Json(4));
	CHECK_EQ(stage.Run("self.Same", thing), Json(true));
	CHECK_CONTAINS(stage.Refuse("require 'Scripts/Tools/Nmbers'"), "Did you mean 'Scripts/Tools/Numbers.lua'?");

	SUBCASE("A mistake in one is told with its own line")
	{
		stage.Write("Broken", "local B = {}\nB.x.y = 1\nreturn B");
		CHECK_CONTAINS(stage.Refuse("require 'Scripts/Broken'"), "Scripts/Broken.lua:2");
	}
	SUBCASE("Two that need each other are told")
	{
		stage.Write("A", "require 'Scripts/B'\nreturn {}");
		stage.Write("B", "require 'Scripts/A'\nreturn {}");
		CHECK_CONTAINS(stage.Refuse("require 'Scripts/A'"), "require each other");
	}
	SUBCASE("One script can be built on another")
	{
		stage.Write("Enemy", R"(
local Enemy = {}
Enemy.Values = { {"Health", 10} }
function Enemy:Hurt(much) self.Health = self.Health - much; self:After(0, function() self.Felt = true end) end
return Enemy
)");
		const Entity boss = stage.Put("Boss", {{.Script = stage.Write("Boss", R"(
local Enemy = require "Scripts/Enemy"
local Boss = setmetatable({}, { __index = Enemy })
Boss.Values = { {"Health", 100} }
function Boss:Create() self:Hurt(1) end
return Boss
)")}});
		stage.Play();
		stage.Step(2);
		stage.ExpectNoProblems();
		CHECK_EQ(stage.Run("self.Health", boss), Json(99));
		CHECK_EQ(stage.Run("self.Felt", boss), Json(true));
	}
}

TEST_CASE("Scripts reach nothing outside of the game")
{
	Scripted stage;
	stage.Play();
	for (const char* name :
		{"os", "io", "debug", "package", "load", "loadfile", "dofile", "loadstring", "collectgarbage", "_G"})
		CHECK_CONTAINS(stage.Refuse(std::string("return ") + name), std::format("there is nothing called '{}'", name));
	CHECK_CONTAINS(stage.Refuse("string.dump(print)"), "has no 'dump'");
	CHECK_CONTAINS(stage.Refuse("getmetatable('').__index.rep = nil"), "has no '__index'");
	CHECK_CONTAINS(stage.Refuse("string.rep = nil"), "belongs to the engine");
	CHECK_CONTAINS(stage.Refuse("Input.IsDown = nil"), "belongs to the engine");
	CHECK_CONTAINS(stage.Refuse("print = nil"), "would be there for all scripts");
	CHECK_CONTAINS(stage.Refuse("setmetatable(Shared, nil).x = Input.IsDwn"), "Did you mean 'IsDown'?");
	CHECK_EQ(stage.Run("('x'):rep(3)"), Json("xxx"));
}

TEST_CASE("The same seed gives the same game, another one another")
{
	Scripted stage;
	const Entity thing = stage.PutText(R"(
local Thing = {}
function Thing:Create()
	local keys = {}
	for i = 1, 50 do keys[{}] = i; keys[function() end] = -i end
	local order = {}
	for _, i in pairs(keys) do order[#order + 1] = i end
	local words = {}
	for i = 1, 50 do words["word" .. i] = i end
	for _, i in pairs(words) do order[#order + 1] = i end
	self.Order = table.concat(order, " ")
	self.Chance = math.random(1, 1000000) .. " " .. math.random()
end
return Thing
)");
	std::vector<std::string> orders, chances;
	for (const uint64_t seed : {1, 1, 2})
	{
		stage.Play({.Seed = seed});
		stage.Step();
		stage.ExpectNoProblems();
		orders.push_back(stage.Run("self.Order", thing).AsString());
		chances.push_back(stage.Run("self.Chance", thing).AsString());
	}
	CHECK_EQ(orders[0], orders[1]);
	CHECK_EQ(chances[0], chances[1]);
	CHECK_NE(chances[0], chances[2]);
}

TEST_CASE("A changed file is taken over while the game goes on")
{
	Scripted stage;
	const Entity thing = stage.PutText(R"(
local Thing = {}
Thing.Values = { {"Speed", 1} }
function Thing:Create() self.Way = 0 end
function Thing:Update() self.Way = self.Way + self.Speed end
return Thing
)");
	stage.Play();
	stage.Step(3);
	CHECK_EQ(stage.Run("self.Way", thing), Json(3));

	stage.Write("Thing", R"(
local Thing = {}
Thing.Values = { {"Speed", 1}, {"Extra", 100} }
function Thing:Create() self.Way = -1000 end
function Thing:Update() self.Way = self.Way + self.Speed + self.Extra end
function Thing:OnReload() self.Reloaded = true end
return Thing
)");
	stage.Step();
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.Way", thing), Json(104)); // It remembers, and has what is new.
	CHECK_EQ(stage.Run("self.Reloaded", thing), Json(true));

	stage.Write("Thing", "local Thing = {}\nfunction Thing:Update( end\nreturn Thing");
	stage.Step();
	CHECK_CONTAINS(ProblemOf(stage), "Scripts/Thing.lua:2");
	CHECK_EQ(stage.Run("self.Way", thing), Json(205)); // The good one goes on.

	stage.Write("Thing", "local Thing = {}\nfunction Thing:Update()\nself.Way = self.Way + nil end\nreturn Thing");
	stage.Step(2);
	CHECK_CONTAINS(ProblemOf(stage), "Scripts/Thing.lua:3");
	CHECK_EQ(stage.Game->Scripts().Counts().Stopped, 1);

	stage.Write("Thing", "local Thing = {}\nfunction Thing:Update() self.Way = 7 end\nreturn Thing");
	stage.Step();
	stage.ExpectNoProblems(); // It was mended, so it goes on.
	CHECK_EQ(stage.Run("self.Way", thing), Json(7));
}

TEST_CASE("A file that gives back a table which is there already can be changed as well")
{
	Scripted stage;
	stage.Write("Base", "local Base = {}\nfunction Base:Update() self.Way = (self.Way or 0) + 1 end\nreturn Base");
	const Entity same = stage.Put("Same", {{.Script = stage.Write("Same", "return require 'Scripts/Base'")}});
	const Entity kept = stage.Put("Kept", {{.Script = stage.Write("Kept", R"(Shared.Door = Shared.Door or {}
local Door = Shared.Door
function Door:Update() self.Way = 1 end
return Door)")}});
	stage.Play();
	stage.Step(2);
	stage.Write("Same", "return require 'Scripts/Base' -- as before");
	stage.Write("Kept", R"(Shared.Door = Shared.Door or {}
local Door = Shared.Door
function Door:Update() self.Way = 2 end
return Door)");
	stage.Step(2);
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.Way", same), Json(4));
	CHECK_EQ(stage.Run("self.Way", kept), Json(2));
}

TEST_CASE("A file whose values are wrong changes nothing until it is mended")
{
	Scripted stage;
	const auto text = [&](const char* value, int step)
	{
		return std::format("local Thing = {{}}\nThing.Values = {{ {{\"Range\"{}}} }}\n"
						   "function Thing:Create() self:Every(0.01, function() self.Way = (self.Way or 0) + {} end) "
						   "end\nfunction Thing:Update() self:After(1, print) self.Step = {} end\nreturn Thing",
			value, step, step);
	};
	const Entity thing = stage.PutText(text(", 1", 1));
	stage.Play();
	stage.Step(2);
	stage.Write("Thing", text("", 5));
	stage.Step(2);
	REQUIRE_EQ(stage.Game->Scripts().Problems().size(), 1);
	CHECK_CONTAINS(ProblemOf(stage), "needs a start value");
	CHECK_EQ(stage.Game->Scripts().Counts().Stopped, 0);
	CHECK_EQ(stage.Run("self.Step", thing), Json(1)); // The one from before goes on.
	stage.Write("Thing", text(", 2", 5));
	stage.Step(2);
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.Step", thing), Json(5));
}

TEST_CASE("An entity that is kept never becomes another one")
{
	Scripted stage;
	stage.Play();
	CHECK_EQ(stage.Run(R"(
local kept = World.Create("Target")
kept:Destroy()
Shared.Kept = kept
)"),
		Json());
	for (int i = 0; i < 70; i++)
	{
		World& world = stage.Game->Content();
		for (int j = 0; j < 100; j++) // More often than a small number of rounds can be told apart.
			world.Destroy(world.Create("Bullet"));
		world.Create("Bullet " + std::to_string(i));
		CHECK_EQ(stage.Run("Shared.Kept:IsAlive()"), Json(false));
	}
}

TEST_CASE("A script that never could be read begins when it is mended")
{
	Scripted stage;
	const Entity thing = stage.PutText("return 5");
	stage.Play();
	stage.Step(2);
	CHECK_EQ(stage.Game->Scripts().Counts().Running, 0);
	CHECK_CONTAINS(stage.Refuse("local five = 5 return five.Run"), "attempt to index a number"); // As before.
	stage.Write("Thing", "local T = {}\nfunction T:Create() self.Began = Game.Step() end\nreturn T");
	stage.Step();
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.Began", thing), Json(3));
}

TEST_CASE("Create that failed is done again when it is mended")
{
	Scripted stage;
	const Entity thing = stage.PutText("local T = {}\nfunction T:Create() self.x.y = 1 end\nreturn T");
	stage.Play();
	stage.Step(2);
	CHECK_EQ(stage.Game->Scripts().Counts().Stopped, 1);
	stage.Write("Thing", "local T = {}\nfunction T:Create() self.x = Game.Step() end\nreturn T");
	stage.Step();
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.x", thing), Json(3));
}

TEST_CASE("Another file that is changed does not hide what is wrong")
{
	Scripted stage;
	const std::string goodText = "local G = {}\nfunction G:Update() end\nreturn G";
	stage.Put("Good", {{.Script = stage.Write("Good", goodText)}});
	stage.Put("Broken", {{.Script = stage.Write("Broken", goodText)}});
	stage.Put("Waits", {{.Script = stage.Write("Waits", R"(
local Waits = {}
function Waits:Create() self:Run(function() Wait(0.01) error("in the middle") end) end
return Waits
)")}});
	stage.Put("Runs", {{.Script = stage.Write("Runs", R"(
local Runs = {}
function Runs:Update() if Shared.IsBad then error("while it runs") end end
return Runs
)")}});
	stage.Play();
	stage.Run("Shared.IsBad = true");
	stage.Step(3);
	const auto problems = [&]
	{
		std::string all;
		for (const ScriptProblem& problem : stage.Game->Scripts().Problems())
			all += problem.Path + " ";
		return all;
	};
	CHECK_EQ(problems(), "Scripts/Waits.lua Scripts/Runs.lua ");

	// What is called again would say so again. What waited does not go on, so its mistake stays told.
	stage.Run("Shared.IsBad = false");
	stage.Write("Broken", "return {"); // Both at once.
	stage.Write("Good", goodText + "\n");
	stage.Step(3);
	CHECK_EQ(problems(), "Scripts/Waits.lua Scripts/Broken.lua ");
	stage.Write("Good", goodText + "\n\n");
	stage.Step(3);
	CHECK_EQ(problems(), "Scripts/Waits.lua Scripts/Broken.lua ");

	stage.Write("Waits", "return { Update = function() end }");
	stage.Write("Broken", goodText);
	stage.Step(3);
	stage.ExpectNoProblems();
}

TEST_CASE("A changed file is taken over by those that require it")
{
	Scripted stage;
	stage.Write("Tools", "local T = {}\nfunction T.Say() return 'old' end\nreturn T");
	const Entity thing = stage.PutText(R"(
local Tools = require "Scripts/Tools"
local Thing = {}
function Thing:Update() self.Said = Tools.Say() end
return Thing
)");
	stage.Play();
	stage.Step();
	CHECK_EQ(stage.Run("self.Said", thing), Json("old"));
	stage.Write("Tools", "local T = {}\nfunction T.Say() return 'new' end\nreturn T");
	stage.Step();
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("self.Said", thing), Json("new"));
}

TEST_CASE("Scripts come and go while the game is played")
{
	Scripted stage;
	const AssetId script = stage.Write("Sleeper", R"(
local Sleeper = {}
function Sleeper:Create() Shared.Made = (Shared.Made or 0) + 1 end
function Sleeper:Update() self.Runs = (self.Runs or 0) + 1 end
function Sleeper:Destroy() Shared.Gone = (Shared.Gone or 0) + 1 end
return Sleeper
)");
	const Entity thing = stage.Put("Thing", {{.Script = script}, {.Script = script}});
	stage.Play();
	stage.Step(2);
	CHECK_EQ(stage.Run("Shared.Made"), Json(2));
	stage.Run("entity.Scripts.List[1].IsOn = false", thing);
	stage.Step(2);
	CHECK_EQ(stage.Run("Shared.Gone"), Json(1));
	CHECK_EQ(stage.Game->Scripts().Counts().Running, 1);
	stage.Run("entity.Scripts.List[1].IsOn = true", thing);
	stage.Step();
	CHECK_EQ(stage.Run("Shared.Made"), Json(3));
	stage.Run("entity:RemoveScript('Sleeper')", thing);
	stage.Step();
	CHECK_EQ(stage.Game->Scripts().Counts().Running, 1);
	stage.Run("entity:Remove('Scripts')", thing);
	stage.Step();
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Game->Scripts().Counts().Running, 0);
	CHECK_EQ(stage.Run("Shared.Gone"), Json(3));
}

// Measured by hand: TestStarter UnitTests --test-case="What scripts cost" --no-skip
TEST_CASE("What scripts cost" * doctest::skip())
{
	const auto measure = [](const std::string& what, int count, const std::string& text)
	{
		Scripted stage;
		const AssetId script = text.empty() ? AssetId() : stage.Write("Thing", text);
		for (int i = 0; i < count; i++)
			stage.Put("Thing", text.empty() ? std::vector<ScriptUse>() : std::vector<ScriptUse>{{.Script = script}});
		const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
		stage.Play();
		stage.Step();
		MESSAGE("the first step: ",
			std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), " ms");
		Measure(what, 1200, [&] { stage.Step(); });
		MESSAGE("they hold ", stage.Game->Scripts().Counts().Bytes / 1024, " KiB");
		stage.ExpectNoProblems();
	};
	measure("1000 entities without scripts, a step", 1000, "");
	measure("1000 whose Update does nothing", 1000, "return { Update = function(self, seconds) end }");
	measure("1000 that move on a circle", 1000, R"(
local Thing = {}
function Thing:Create() self.Age = 0 end
function Thing:Update(seconds)
	self.Age = self.Age + seconds
	self.Entity.Transform.Position = Vec3(math.cos(self.Age), 0, math.sin(self.Age)) * 3
end
return Thing)");
	measure("1000 that go after another one, and turn to it", 1000, R"(
local Thing = {}
function Thing:Create() self.Goal = World.Find("Thing") end
function Thing:Update(seconds)
	local here, there = self.Entity.WorldPosition, self.Goal.WorldPosition + Vec3(1, 0, 0)
	if here:Distance(there) > 0.5 then
		self.Entity.WorldPosition = here:Towards(there, 2 * seconds)
		self.Entity:LookAt(there)
	end
end
return Thing)");
	measure("1000 timers of a tenth of a second", 1000, R"(
local Thing = {}
function Thing:Create() self.Count = 0 self:Every(0.1, function() self.Count = self.Count + 1 end) end
return Thing)");
	measure("one that adds up a million numbers", 1, R"(
return { Update = function(self) local sum = 0 for i = 1, 1000000 do sum = sum + i % 7 end self.Sum = sum end })");
}

} // namespace Engine
