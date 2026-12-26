#include "Editor/Commands/PlayCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"

#include <format>

namespace Engine::Editor
{

namespace
{

struct StartArguments
{
	bool Paused = false;
	uint64_t Seed = 1;
};
void Describe(StructBuilder<StartArguments>& type)
{
	type.Name("StartArguments");
	type.Field("Paused", &StartArguments::Paused,
		{.Note = "True: nothing happens until Play.Step or Play.Resume, so that every run is the same"});
	type.Field("Seed", &StartArguments::Seed,
		{.Note = "Of all that is random in scripts: with the same one and the same keys the same game comes out. 0: "
				 "another one each time"});
}

struct StepArguments
{
	int Frames = 1;
};
void Describe(StructBuilder<StepArguments>& type)
{
	type.Name("StepArguments");
	type.Field("Frames", &StepArguments::Frames, {.Min = 1, .Max = 1'000'000});
}

struct ControlValue
{
	InputControl Control = InputControl::Space;
	float Value = 1;
};
void Describe(StructBuilder<ControlValue>& type)
{
	type.Name("ControlValue");
	type.Field("Control", &ControlValue::Control, {.IsRequired = true});
	type.Field("Value", &ControlValue::Value,
		{.Note = "Keys and buttons: 1 pressed, 0 let go. Sticks: -1 to 1, triggers: 0 to 1. MouseX, MouseY, WheelX and "
				 "WheelY: how far it is moved"});
}

struct PressArguments
{
	std::vector<ControlValue> Controls;
};
void Describe(StructBuilder<PressArguments>& type)
{
	type.Name("PressArguments");
	type.Field("Controls", &PressArguments::Controls, {.Note = "In the order in which it happens", .IsRequired = true});
}

struct PointerArguments
{
	vec2 Position{0.0f};
};
void Describe(StructBuilder<PointerArguments>& type)
{
	type.Name("PointerArguments");
	type.Field("Position", &PointerArguments::Position,
		{.Note = "From the upper left corner of the game's picture, whose size Play.Read says",
			.Unit = "pixels",
			.IsRequired = true});
}

struct ClickArguments
{
	EntityId Entity;
};
void Describe(StructBuilder<ClickArguments>& type)
{
	type.Name("ClickArguments");
	type.Field("Entity", &ClickArguments::Entity, {.Note = "With a Button", .IsRequired = true});
}

struct ParameterArguments
{
	EntityId Entity;
	std::string Name;
	Json Value;
};
void Describe(StructBuilder<ParameterArguments>& type)
{
	type.Name("ParameterArguments");
	type.Field("Entity", &ParameterArguments::Entity, {.IsRequired = true});
	type.Field("Name", &ParameterArguments::Name, {.Note = "Of a parameter of its graph", .IsRequired = true});
	type.Field("Value", &ParameterArguments::Value,
		{.Note = "A number, or true and false. A trigger that is set to true is on for one step", .IsRequired = true});
}

Result<Json> ReadGame(const Session& session)
{
	const Simulation* game = session.Game();
	Json out = Json::MakeObject({{"State", !game ? "Stopped" : session.IsPaused() ? "Paused" : "Playing"}});
	if (!game)
		return out;
	Json actions = Json::MakeObject();
	for (const InputAction& action : game->Input().Map().Actions)
	{
		const ActionState& state = *game->Input().Find(action.Name);
		actions.Set(action.Name,
			Json::MakeObject({{"Value", action.Kind == ActionKind::Vector ? ToJson(state.Value) : Json(state.Value.x)},
				{"IsDown", state.IsDown}, {"WasPressed", state.WasPressed}, {"WasReleased", state.WasReleased}}));
	}
	out.Set("Step", game->StepCount());
	out.Set("Seconds", game->Seconds());
	out.Set("Picture", ToJson(game->Interface().Pixels()));
	out.Set("Pointer", ToJson(game->Input().Pointer()));
	out.Set("Actions", std::move(actions));
	out.Set("Scene", TextOrNull(game->Scripts().Scene()));
	const ScriptCounts scripts = game->Scripts().Counts();
	out.Set("Scripts", Json::MakeObject({{"Running", scripts.Running}, {"Stopped", scripts.Stopped}}));
	out.Set("HasEnded", game->WantsToQuit());
	return out;
}

} // namespace

void AddPlayCommands(CommandRegistry& commands, Session& session)
{
	commands.AddAction<StartArguments>(
		{"Play.Start", "Play",
			"Plays the open scene, as it is now, in a copy: Play.Stop leaves the scene exactly as it was. The scene "
			"cannot be edited meanwhile."},
		[&](const StartArguments& arguments) { return EmptyOr(session.StartGame(arguments.Paused, arguments.Seed)); });
	commands.AddAction<NoArguments>({"Play.Stop", "Stop", "Ends the game. The scene is as it was before Play.Start."},
		[&](const NoArguments&) { return EmptyOr(session.StopGame()); });
	commands.AddAction<NoArguments>({"Play.Pause", "Pause", "Holds the game."},
		[&](const NoArguments&) { return EmptyOr(session.PauseGame(true)); });
	commands.AddAction<NoArguments>({"Play.Resume", "Resume", "Lets a paused game run on."},
		[&](const NoArguments&) { return EmptyOr(session.PauseGame(false)); });
	commands.AddAction<StepArguments>(
		{"Play.Step", "Step",
			"Pauses the game and advances it by exactly so many frames, each one step of the simulation (the project's "
			"StepsPerSecond, 60 unless changed). Returns how many steps it has taken since it began, how many scripts "
			"were stopped by a mistake (Script.Problems tells which), and whether the game has ended itself."},
		[&](const StepArguments& arguments) -> Result<Json>
		{
			if (const Result<void> good = session.StepGame(arguments.Frames); !good)
				return good.GetError();
			const Simulation& game = *session.Game();
			return Json::MakeObject({{"Step", game.StepCount()}, {"StoppedScripts", game.Scripts().Counts().Stopped},
				{"HasEnded", game.WantsToQuit()}});
		});
	commands.AddAction<PressArguments>(
		{"Play.Press", "Press keys",
			"Presses and lets go of keys and buttons, tilts sticks and moves the mouse, as a person would. The next "
			"step sees it. What is pressed stays pressed until it is let go."},
		[&](const PressArguments& arguments)
		{
			std::vector<InputEvent> events;
			for (const ControlValue& control : arguments.Controls)
				events.push_back({control.Control, control.Value});
			return EmptyOr(session.SendInput(events));
		});
	commands.AddAction<PointerArguments>(
		{"Play.MovePointer", "Move the pointer", "Moves the mouse pointer to a place."},
		[&](const PointerArguments& arguments) { return EmptyOr(session.MovePointer(arguments.Position)); });
	commands.AddAction<ClickArguments>(
		{"Play.Click", "Click a button",
			"Clicks a Button of the game's interface, as the mouse or Enter would, wherever it is on the screen. The "
			"next step sees it. An error if a player could not click it now, and why. Interface.Read lists them."},
		[&](const ClickArguments& arguments) { return EmptyOr(session.ClickInGame(arguments.Entity)); });
	commands.AddAction<ParameterArguments>(
		{"Play.SetParameter", "Set an animation parameter",
			"Sets a parameter of the animation graph that a character in the game plays, as the game's own code would. "
			"The next step sees it. Animator.Read tells what came of it."},
		[&](const ParameterArguments& arguments) -> Result<Json>
		{
			if (!arguments.Value.IsBool() && !arguments.Value.IsNumber())
				return Error{
					std::format("Value has to be a number, true or false, not {}", arguments.Value.DescribeValue())};
			const float value = arguments.Value.IsBool() ? float(arguments.Value.AsBool())
														 : static_cast<float>(arguments.Value.AsReal());
			return EmptyOr(session.SetGameParameter(arguments.Entity, arguments.Name, value));
		});
	commands.AddQuery<NoArguments>(
		{"Play.Read", "State of the game",
			"Whether a game is played or paused, how many steps it has taken, and what the project's input actions "
			"were in the last step. Picture is how large the picture is that the player sees, in pixels. Scene is the "
			"one it is in: scripts can go to another. Entity.Read reads its "
			"entities."},
		[&](const NoArguments&) { return ReadGame(session); });
}

} // namespace Engine::Editor
