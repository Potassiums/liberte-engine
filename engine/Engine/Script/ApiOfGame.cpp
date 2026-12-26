// The player's input, the game's time, the log, assets, and what every script has.
#include "Engine/Core/Log.h"
#include "Engine/Core/Text.h"
#include "Engine/Interface/InterfacePlay.h"
#include "Engine/Script/ScriptBind.h"
#include "Engine/Script/ScriptEvents.h"

#include <algorithm>
#include <format>

namespace Engine
{

namespace
{

const ActionState& ActionNamed(ScriptCall& call, const std::string& name)
{
	const InputReader& input = call.Game().Input();
	if (const ActionState* action = input.Find(name))
		return *action;
	std::vector<std::string> known;
	for (const InputAction& action : input.Map().Actions)
		known.push_back(action.Name);
	FailScript(std::format("there is no action \"{}\" in the project's Input.{}{}", name, Suggest(name, known),
		known.empty() ? " There are none yet" : " There are " + JoinWords(known)));
}

void WriteLog(ScriptCall& call, LogLevel level, LuaAnything what)
{
	size_t length = 0;
	const char* text = luaL_tolstring(call.L, what.Index, &length);
	Log::Write(level, "Script", ShownText({text, length}));
}

} // namespace

void AddGameApi(ApiBuilder& api)
{
	api.Table("Input", "What the player does, by the names of the project's actions");
	api.Function("IsDown", {"action"}, "Whether it is held.",
		[](ScriptCall& call, const std::string& action) { return ActionNamed(call, action).IsDown; });
	api.Function("WasPressed", {"action"}, "Whether it was pressed since the last step.",
		[](ScriptCall& call, const std::string& action) { return ActionNamed(call, action).WasPressed; });
	api.Function("WasReleased", {"action"}, "Whether it was let go since the last step.",
		[](ScriptCall& call, const std::string& action) { return ActionNamed(call, action).WasReleased; });
	api.Function("Value", {"action"}, "Of an action of the kind Axis: from -1 to 1.",
		[](ScriptCall& call, const std::string& action) { return ActionNamed(call, action).Value.x; });
	api.Function("Vector", {"action"}, "Of an action of the kind Vector: x to the right and y up, no longer than 1.",
		[](ScriptCall& call, const std::string& action) { return ActionNamed(call, action).Value; });
	api.Function("Control", {"control"},
		"A key, button or stick itself, whatever the actions say: Input.Control(\"Space\") is 1 while it is held.",
		[](ScriptCall& call, const std::string& control)
		{
			const Type& type = TypeOf<InputControl>();
			const auto found = std::ranges::find(type.Values, control, &EnumValue::Name);
			if (found == type.Values.end())
			{
				std::vector<std::string> known;
				for (const EnumValue& value : type.Values)
					known.push_back(value.Name);
				FailScript(std::format("there is no control \"{}\".{}", control, Suggest(control, known)));
			}
			return call.Game().Input().ValueOf(static_cast<InputControl>(found->Value));
		});
	api.Function("Pointer", {}, "Where the mouse pointer is, in pixels from the upper left corner of the picture.",
		[](ScriptCall& call) { return call.Game().Input().Pointer(); });

	api.Table("Game", "The game as a whole");
	api.Function("Seconds", {}, "How long it has been played, in its own time.",
		[](ScriptCall& call) { return static_cast<double>(call.Game().StepNumber()) * call.Game().SecondsPerStep(); });
	api.Function("Step", {}, "Which step this is, from 1.", [](ScriptCall& call) { return call.Game().StepNumber(); });
	api.Function("StepSeconds", {}, "How long a step is. It is always the same.",
		[](ScriptCall& call) { return call.Game().SecondsPerStep(); });
	api.Function("IsPaused", {},
		"Whether it stands still because a Canvas with the Purpose PauseMenu is open. Until that is closed only the "
		"scripts on the open menu go on, and all others hear of nothing but clicks.",
		[](ScriptCall& call) { return call.Game().Interface().IsPaused(); });
	api.Function("Quit", {}, "Ends the game after this step.", [](ScriptCall& call) { call.Game().Quit(); });

	api.Table("Log", "Lines for the Output Log. print(...) writes there too");
	api.Function("Info", {"what"}, "Any value; a table is not looked into.",
		[](ScriptCall& call, LuaAnything what) { WriteLog(call, LogLevel::Info, what); });
	api.Function("Warning", {"what"}, "The same as a warning.",
		[](ScriptCall& call, LuaAnything what) { WriteLog(call, LogLevel::Warning, what); });
	api.Function("Error", {"what"}, "Only a line. error(\"...\") is what stops the script.",
		[](ScriptCall& call, LuaAnything what) { WriteLog(call, LogLevel::Error, what); });

	api.Table("Plugins",
		"What the plugins of the project have for scripts, by their ids: "
		"Plugins[\"example.wind\"].Blow{ Strength = 3 }. Each function takes one table with names, of which any may be "
		"left out, and gives back one or nothing. Which there are is told by the plugins, by Script.Api and by the "
		"text editor.");
	api.Open("Shared",
		"A table for what all scripts know together: Shared.Score = 3. It stays when another scene begins, "
		"and goes when the game ends");

	api.Object("Asset", "A mesh, a sound, a texture or another asset. Wherever one is wanted its path does as well");
	api.Field("Path", "Of its file, from the project's folder.",
		[](ScriptCall& call, AssetId self)
		{
			const AssetEntry* entry = call.State().Assets().Find(self);
			return entry ? entry->Path : std::string();
		});
	api.Field("Name", "Of its file without the ending, or of the part in it.",
		[](ScriptCall& call, AssetId self)
		{
			const AssetEntry* entry = call.State().Assets().Find(self);
			return entry ? entry->Name : std::string();
		});
	api.Field("Kind", "\"Mesh\", \"Sound\", ...",
		[](ScriptCall& call, AssetId self)
		{
			const AssetEntry* entry = call.State().Assets().Find(self);
			return entry ? entry->Kind : std::string();
		});
	api.Field("Id", "Stays the same when its file is moved, as 16 digits.", [](AssetId self) { return self.ToText(); });

	api.Table("Assets", "What the project has");
	api.Function("Get", {"path", "kind"},
		"The asset with this path, \"Models/Crate.glb\", or a part of a file, \"Models/Crate.glb/Lid\". With a kind, "
		"\"Mesh\", also the only one of that kind in a file. The engine's own have a name: \"Cube\".",
		[](ScriptCall& call, const std::string& path, const std::optional<std::string>& kind)
		{ return FindAsset(call.State().Assets(), path, kind.value_or("")); });
	api.Function("All", {"kind"}, "A list of all assets, or of those of one kind.",
		[](ScriptCall& call, const std::optional<std::string>& kind)
		{
			std::vector<AssetId> found;
			for (const AssetEntry* entry : call.State().Assets().All())
				if (!kind || entry->Kind == *kind)
					found.push_back(entry->Id);
			return found;
		});
}

void AddScriptApi(ApiBuilder& api)
{
	api.Script("Script",
		"What a script has as self. Its file returns a table, and what is in that every entity with the script can do. "
		"self is that of one entity: what the script remembers goes in there");
	api.Constant("Entity", "Entity", "The entity it is on.");
	api.Constant("Values", "table",
		"In the script's table: what can be set for each entity, as { {\"Speed\", 4, Min = 0, Unit = \"m/s\"} }. Each "
		"is there as self.Speed. A start value may be a number, true or false, a text, a vector, a Rotation, a Color "
		"or "
		"an asset. Besides Min, Max, Unit and Note there are Whole = true for whole numbers, Choices = {\"Easy\", "
		"\"Hard\"} for texts, and Kind = \"Entity\" or a kind of asset for what has no start value.");
	api.Function("After", {"seconds", "run"}, "Calls run(self) once, after this time.",
		[](ScriptCall& call, LuaTable self, double seconds, LuaFunction run)
		{ return call.Game().AddTimer(call.L, self.Index, seconds, run.Index, false); });
	api.Function("Every", {"seconds", "run"}, "Calls run(self) again and again, for the first time after this time.",
		[](ScriptCall& call, LuaTable self, double seconds, LuaFunction run)
		{ return call.Game().AddTimer(call.L, self.Index, seconds, run.Index, true); });
	api.Function("Run", {"run"},
		"Begins run(self) as something that takes time: in it Wait(seconds) and WaitUntil(function) let the game go "
		"on.",
		[](ScriptCall& call, LuaTable self, LuaFunction run) { call.Game().RunThread(call.L, self.Index, run.Index); });

	api.Callback(ScriptCallback::Create, {}, "Once, when the game begins or the script comes to its entity.");
	const ApiParameter seconds{"seconds", "number"};
	api.Callback(ScriptCallback::FixedUpdate, {seconds},
		"In every step, before anything is moved: where bodies and characters are steered. seconds: how long a step "
		"is.");
	api.Callback(
		ScriptCallback::Update, {seconds}, "In every step, after everything has moved and all callbacks were called.");
	const ApiParameter touch{"touch", "Touch", false, &TypeOf<ScriptTouch>()};
	api.Callback(ScriptCallback::OnTouch, {touch}, "Its entity, or the body it belongs to, begins to touch something.");
	api.Callback(ScriptCallback::OnTouchEnd, {touch}, "It does not touch that any more.");
	api.Callback(ScriptCallback::OnJointBreak, {{"how", "JointBreak", false, &TypeOf<ScriptBreak>()}},
		"The Joint of its entity had to hold too much.");
	api.Callback(ScriptCallback::OnEvent, {{"event", "AnimationEvent", false, &TypeOf<ScriptEvent>()}},
		"A clip told something: that a foot touches the ground. It comes from its entity's Animator, or from one below "
		"it.");
	api.Callback(ScriptCallback::OnClick, {{"button", "Entity"}},
		"A Button was clicked, on its entity or on one anywhere below it: a script at the top of a menu gets those of "
		"all its buttons, and button.Name says which it is.");
	api.Callback(
		ScriptCallback::OnReload, {}, "The script's file was changed while the game is played. self is as it was.");
	api.Callback(ScriptCallback::Destroy, {},
		"The entity or the script goes away. Everything is still there. Not when the game ends.");

	api.Object("Timer", "What After and Every give back");
	api.Function(
		"Stop", {}, "It is not called any more.", [](ScriptCall& call, LuaTimer self) { call.Game().StopTimer(self); });
	api.Function("IsWaiting", {}, "Whether it will be called.",
		[](ScriptCall& call, LuaTimer self) { return call.Game().IsWaiting(self); });

	api.Globals();
	api.Function("Wait", {"seconds"}, "In a function begun with self:Run: goes on after this time.",
		[](ScriptCall& call, std::optional<double> seconds) -> Results
		{
			call.Game().Wait(call.L, seconds.value_or(0), 0);
			lua_yield(call.L, 0); // Does not come back.
			return {};
		});
	api.Function("WaitUntil", {"isTrue"}, "In a function begun with self:Run: goes on when isTrue() is true.",
		[](ScriptCall& call, LuaFunction isTrue) -> Results
		{
			call.Game().Wait(call.L, 0, isTrue.Index);
			lua_yield(call.L, 0);
			return {};
		});
}

} // namespace Engine
