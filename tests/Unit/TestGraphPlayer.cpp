#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Core/Log.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Game/Simulation.h"
#include "Unit/GltfMaker.h"
#include "Unit/GraphMaker.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <format>

using namespace Engine;

TEST_SUITE_BEGIN("GraphPlayer");

namespace
{

using Values = std::initializer_list<std::pair<const char*, Json>>;

// The arm of the glTF tests, and clips that lift its lower joint evenly from one height to another.
struct Stage : Tests::Opened
{
	Stage()
		: Opened(Tests::Arm().AsBinary()),
		  Player(Assets)
	{
		Log::SetEcho(false);
		AddEngineComponents(Components);
		Character.Skeleton = Find("Skeleton", "Skeleton");
	}

	AssetId MakeClip(const std::string& name, float seconds, float from, float to, std::vector<AnimationEvent> events)
	{
		AnimationCurves curves{.Skeleton = Character.Skeleton, .Seconds = seconds, .Events = std::move(events)};
		JointCurves& moved = curves.Joints.emplace_back();
		moved.Joint = "Lower";
		moved.Position.Y = {{0, from}, {seconds, to}};
		const std::string path = name + ".animation";
		const Result<AssetId> made = Assets.Create(path, AnyValue(*Assets.ImporterFor(path)->Content, &curves));
		REQUIRE_MESSAGE(made.IsOk(), made.GetError().Describe());
		return *made;
	}
	uint32_t Clip(const std::string& name, float seconds, float from, float to, const Values& values = {},
		uint32_t state = 0, std::vector<AnimationEvent> events = {})
	{
		const uint32_t id = Make.Add(GraphNodeKind::Clip, values, "", state);
		Make.Graph.Find(id)->Clip = MakeClip(name, seconds, from, to, std::move(events));
		return id;
	}
	// A state with one clip.
	uint32_t State(uint32_t machine, const char* name, float seconds, float from, float to, const Values& values = {},
		std::vector<AnimationEvent> events = {})
	{
		const uint32_t state = Make.State(machine, name);
		Into(Clip(name, seconds, from, to, values, state, std::move(events)), Make.Graph.OutputOf(state)->Id);
		return state;
	}
	void Into(uint32_t from, uint32_t to = 1, const char* input = "Pose") { Make.Wire(from, to, input); }

	// Has the character play the graph as it is now: the first time from its beginning.
	void Use()
	{
		const Result<void> good = CheckAnimationGraph(Make.Graph);
		REQUIRE_MESSAGE(good.IsOk(), good.GetError().Message);
		if (!Character.Graph)
		{
			const Result<AssetId> made =
				Assets.Create("Test.animationgraph", AnyValue(TypeOf<AnimationGraph>(), &Make.Graph));
			REQUIRE_MESSAGE(made.IsOk(), made.GetError().Describe());
			Character.Graph = *made;
		}
		else
			REQUIRE(Assets.WriteValues(Character.Graph, AnyValue(TypeOf<AnimationGraph>(), &Make.Graph)).IsOk());
	}
	double Height() // Of the lower joint.
	{
		std::vector<mat4> places;
		REQUIRE(Player.PlaceJoints(Character, places));
		return places[1][3].y;
	}
	double After(float seconds)
	{
		Player.Advance(Character, seconds, ++Step);
		float sum = 0;
		for (const GraphClipPlay& clip : Character.InGraph.Clips)
			sum += clip.Weight;
		CHECK_EQ(sum, doctest::Approx(1));
		return Height();
	}
	std::string StateOf(uint32_t machine) const
	{
		const GraphMachinePlay* play = Character.InGraph.FindMachine(machine);
		REQUIRE(play);
		REQUIRE_FALSE(play->Stays.empty());
		return Make.Graph.FindState(play->Stays.back().State)->Name;
	}
	std::string TakeEvents()
	{
		std::string out;
		for (const MotionEvent& event : Character.Events)
			out += (out.empty() ? "" : " ") + event.Motion + ":" + event.Name;
		Character.Events.clear();
		return out;
	}

	AnimationPlayer Player;
	Animator Character;
	Tests::GraphMaker Make;
	ComponentRegistry Components;
	uint64_t Step = 0;
	uint64_t FirstEntry = Log::LastNumber();
};

using Near = doctest::Approx;

} // namespace

TEST_CASE_FIXTURE(Stage, "A clip is played round and round, or once")
{
	const uint32_t clip = Clip("Lift", 2, 0, 4);
	Into(clip);
	Use();
	CHECK_EQ(Height(), 0);
	CHECK_EQ(After(0.5f), Near(1));
	CHECK_EQ(After(1), Near(3));
	CHECK_EQ(After(1), Near(1));
	Character.Speed = 2;
	CHECK_EQ(After(0.25f), Near(2));
	Character.Speed = 1;
	Make.Graph.Find(clip)->Values.Set("Play", "Once");
	Use(); // Changed while it is played: it goes on where it was.
	CHECK_EQ(After(0.5f), Near(3));
	CHECK_EQ(After(10), Near(4));
	Make.Graph.Find(clip)->Values.Set("Speed", -1);
	Use();
	CHECK_EQ(After(0.5f), Near(3)); // Backwards.
	CHECK_EQ(After(10), Near(0));

	Character.InGraph = {};
	CHECK_EQ(Height(), Near(4)); // One that goes backwards begins at its end.
	Make.Graph.Find(clip)->Values.Set("Speed", 1);
	Make.Graph.Find(clip)->Values.Set("Offset", 0.25);
	Use();
	CHECK_EQ(Height(), Near(1));
	Character.Start = 0.5f;
	CHECK_EQ(Height(), Near(2));    // Seen before the game is played,
	CHECK_EQ(After(0.5f), Near(3)); // and played on from there.
}

TEST_CASE_FIXTURE(Stage, "A blend by a number keeps its clips in step")
{
	// Three clips of different lengths that all rise to their height at the end of a round.
	const uint32_t blend = Make.Add(GraphNodeKind::Blend1D), stand = Clip("Stand", 4, 0, 0),
				   walk = Clip("Walk", 2, 0, 4), run = Clip("Run", 1, 0, 8);
	Make.Graph.Find(blend)->Points = {{6, 0}, {0, 0}, {2, 0}}; // In whatever order.
	Into(run, blend, "1");
	Into(stand, blend, "2");
	Into(walk, blend, "3");
	Make.Number("Speed", 4);
	Into(Make.Reads("Speed"), blend, "Position");
	Into(blend);
	Use();
	CHECK_EQ(After(0.75f), Near(3)); // Half a round of 1.5 s, for both of them.
	Character.Set("Speed", 1.0f);
	CHECK_EQ(After(0), Near(1)); // Another place changes the speed, not how far through the round it is.
	After(0.3f);
	CHECK_EQ(Character.InGraph.Find(blend)->Phase, Near(0.6));
	CHECK_EQ(Character.InGraph.Find(blend)->Shares, std::vector<float>{0, 0.5f, 0.5f});
	CHECK_EQ(Character.InGraph.Find(run)->Weight, 0);
	Character.Set("speed", 100.0f); // Beyond the last there is nothing to blend with. The case does not matter.
	CHECK_EQ(After(0.1f), Near(8 * 0.7));

	Make.Graph.Find(blend)->Values.Set("Phase", "Free");
	Use();
	Character.InGraph = {};
	Character.Parameters = {{"Speed", 4}};
	CHECK_EQ(After(0.5f), Near(2.5)); // A quarter of the one and half of the other.
	Make.Graph.Parameters[0].Max = 2;
	Use();
	CHECK_EQ(After(0), Near(1)); // The limit holds what is set.
}

TEST_CASE_FIXTURE(Stage, "A blend on a plane counts what is near")
{
	const uint32_t blend = Make.Add(GraphNodeKind::Blend2D);
	const float heights[] = {0, 1, 2, 4, 8};
	for (int i = 0; i < 5; i++)
		Into(
			Clip(std::string("Clip") + char('0' + i), 1, heights[i], heights[i]), blend, std::to_string(i + 1).c_str());
	Make.Number("X");
	Make.Number("Y");
	Into(Make.Reads("X"), blend, "X");
	Into(Make.Reads("Y"), blend, "Y");
	Into(blend);
	Use();
	const auto at = [&](float x, float y)
	{
		Character.Set("X", x);
		Character.Set("Y", y);
		return After(0.01f);
	};
	CHECK_EQ(at(0, 0), Near(0));
	CHECK_EQ(at(0, 1), Near(1));
	CHECK_EQ(at(1, 0), Near(2));
	CHECK_EQ(at(0, -1), Near(4));
	CHECK_EQ(at(-1, 0), Near(8));
	CHECK_EQ(at(0, 0.5f), Near(0.5));
	CHECK_EQ(at(5, 0), Near(2));         // Beyond them.
	CHECK_EQ(at(0.5f, 0.5f), Near(1.5)); // Between two sides.
	double before = at(-1.5f, -1.2f);
	for (int i = 1; i <= 300; i++) // It goes smoothly everywhere.
	{
		const double now = at(-1.5f + float(i) * 0.01f, -1.2f + float(i) * 0.008f);
		CHECK_LT(std::abs(now - before), 0.2);
		before = now;
	}
	Make.Graph.Find(blend)->Points = {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}};
	Use();
	CHECK_EQ(at(3, 3), Near(0)); // All at one place: the first.
}

TEST_CASE_FIXTURE(Stage, "A state is left when a condition holds, and the next one fades in")
{
	const uint32_t machine = Make.Add(GraphNodeKind::StateMachine), low = State(machine, "Low", 1, 0, 0),
				   high = State(machine, "High", 1, 8, 8), middle = State(machine, "Middle", 1, 4, 4);
	Make.Number("Speed");
	Make.Trigger("Jump");
	Make.Change(machine, low, high, "Speed > 1", 0.4f);
	Make.Change(machine, high, low, "Speed < 1 and time > 0.5", 0);
	const uint32_t jump = Make.Change(machine, 0, middle, "Jump", 0);
	Make.Change(machine, middle, low, "true", 0);
	Into(machine);
	Use();
	CHECK_EQ(After(0.1f), Near(0));
	CHECK_EQ(StateOf(machine), "Low");
	Character.Set("Speed", 2.0f);
	for (const double share : {0.25, 0.5, 0.75, 1.0})
		CHECK_EQ(After(0.1f), Near(8 * share));
	CHECK_EQ(Character.InGraph.Machines[0].Stays.size(), 1);
	Character.Set("Speed", 0.0f);
	After(0.05f);
	CHECK_EQ(StateOf(machine), "High"); // Not half a second yet.
	After(0.2f);
	CHECK_EQ(After(0.1f), Near(0));
	CHECK_EQ(StateOf(machine), "Low");

	Character.Fire("Jump"); // From whichever state it is in.
	CHECK_EQ(After(0.1f), Near(4));
	CHECK_EQ(Character.InGraph.Machines[0].Stays.back().Transition, jump);
	CHECK_EQ(After(0.1f), Near(0)); // And it has gone off by itself, or it would jump again.
	CHECK_EQ(After(0.1f), Near(0));
	Make.Graph.FindTransition(jump)->IsOff = true;
	Use();
	Character.Fire("Jump");
	CHECK_EQ(After(0.1f), Near(0));
}

TEST_CASE_FIXTURE(Stage, "Of several transitions the one that comes first is taken")
{
	const uint32_t machine = Make.Add(GraphNodeKind::StateMachine), a = State(machine, "A", 1, 0, 0),
				   b = State(machine, "B", 1, 1, 1), c = State(machine, "C", 1, 2, 2);
	Make.Change(machine, 0, b, "true");
	const uint32_t own = Make.Change(machine, a, c, "true");
	Into(machine);
	Use();
	After(0.1f);                     // It is in A for one step at least.
	CHECK_EQ(StateOf(machine), "C"); // The state's own before those from anywhere.
	Make.Graph.FindTransition(own)->Priority = 2;
	Use();
	Character.InGraph = {};
	After(0.1f);
	CHECK_EQ(StateOf(machine), "B");
	After(0.1f);
	CHECK_EQ(StateOf(machine), "B"); // From anywhere, but not from where it leads.
}

TEST_CASE_FIXTURE(Stage, "A state that is finished goes on")
{
	const uint32_t machine = Make.Add(GraphNodeKind::StateMachine),
				   strike = State(machine, "Strike", 1, 0, 4, {{"Play", "Once"}}),
				   rest = State(machine, "Rest", 1, 8, 8), change = Make.Change(machine, strike, rest, "", 0.5f);
	Into(machine);
	Use();
	CHECK_EQ(After(0.4f), Near(1.6));
	CHECK_EQ(StateOf(machine), "Strike");
	After(0.1f);
	After(0.25f);
	CHECK_EQ(StateOf(machine), "Rest"); // Half a second before its end, so that the change is complete when it ends.
	CHECK_EQ(After(0), Near(0.5 * 3 + 0.5 * 8));
	Make.Graph.FindTransition(change)->When = TransitionMoment::AtTheEnd;
	Use();
	Character.InGraph = {};
	After(0.9f);
	CHECK_EQ(After(0.1f), Near(4)); // It is seen to its last moment.
	CHECK_EQ(StateOf(machine), "Strike");
	After(0.1f);
	CHECK_EQ(StateOf(machine), "Rest");

	// A loop is finished at the end of its round.
	Make.Graph
		.Nodes[static_cast<size_t>(
				   std::ranges::find(Make.Graph.Nodes, strike, &GraphNode::State) - Make.Graph.Nodes.begin()) +
			   1]
		.Values.Set("Play", "Loop");
	Use();
	Character.InGraph = {};
	for (int i = 0; i < 9; i++)
		After(0.11f);
	CHECK_EQ(StateOf(machine), "Strike");
	After(0.11f); // Here the round is over,
	After(0.11f); // and here it goes on.
	CHECK_EQ(StateOf(machine), "Rest");
}

TEST_CASE_FIXTURE(Stage, "However often the state changes, nothing jumps")
{
	const uint32_t machine = Make.Add(GraphNodeKind::StateMachine), a = State(machine, "A", 3, 0, 1),
				   b = State(machine, "B", 2, 6, 5), c = State(machine, "C", 1, 3, 3);
	Make.Number("To");
	const char* conditions[] = {"To == 1", "To == 2", "To == 3"};
	const uint32_t states[] = {a, b, c};
	for (int i = 0; i < 3; i++)
		Make.Change(machine, 0, states[i], conditions[i], 0.5f);
	for (GraphTransition& each : Make.Graph.Transitions)
		each.Curve = TransitionCurve::Smooth;
	Into(machine);
	Use();
	After(1);
	double before = Height();
	uint32_t chance = 7;
	for (int i = 0; i < 2000; i++)
	{
		chance = chance * 1664525 + 1013904223;
		if (chance >> 29 == 0) // Also back into one that still fades out.
			Character.Set("To", float(1 + (chance >> 8) % 3));
		const double now = After(1.0f / 60);
		// A clip that begins its round again jumps by at most 1, and nothing else may.
		CHECK_LT(std::abs(now - before), 1.4);
		CHECK_LE(Character.InGraph.Machines[0].Stays.size(), 4);
		before = now;
	}
	Character.Set("To", 3.0f);
	for (int i = 0; i < 40; i++)
		After(1.0f / 60);
	CHECK_EQ(Height(), Near(3));
}

TEST_CASE_FIXTURE(Stage, "A state begins anew or goes on where it was")
{
	const uint32_t machine = Make.Add(GraphNodeKind::StateMachine), lift = State(machine, "Lift", 10, 0, 10),
				   rest = State(machine, "Rest", 1, 0, 0);
	Make.Switch("Rests");
	Make.Change(machine, lift, rest, "Rests");
	Make.Change(machine, rest, lift, "not Rests");
	Into(machine);
	Use();
	const auto returned = [&]
	{
		Character.InGraph = {};
		After(3);
		Character.Set("Rests", true);
		After(0.5f);
		CHECK_EQ(StateOf(machine), "Rest");
		After(0.5f);
		Character.Set("Rests", false);
		return After(1);
	};
	CHECK_EQ(returned(), Near(1));
	Make.Graph.FindState(lift)->StartsAgain = false;
	Use();
	CHECK_EQ(returned(), Near(4));
}

TEST_CASE_FIXTURE(Stage, "Machines lie in states of machines")
{
	const uint32_t outer = Make.Add(GraphNodeKind::StateMachine), ground = Make.State(outer, "Ground"),
				   air = State(outer, "Air", 1, 9, 9), inner = Make.Add(GraphNodeKind::StateMachine, {}, "", ground),
				   stand = State(inner, "Stand", 1, 0, 0), walk = State(inner, "Walk", 1, 2, 2);
	Into(inner, Make.Graph.OutputOf(ground)->Id);
	Into(outer);
	Make.Switch("Falls");
	Make.Switch("Moves");
	Make.Change(outer, ground, air, "Falls");
	Make.Change(outer, air, ground, "not Falls");
	Make.Change(inner, stand, walk, "Moves");
	Use();
	CHECK_EQ(After(0.1f), Near(0));
	Character.Set("Moves", true);
	CHECK_EQ(After(0.1f), Near(2));
	Character.Set("Falls", true);
	CHECK_EQ(After(0.1f), Near(9));
	Character.Set("Moves", false);
	Character.Set("Falls", false);
	CHECK_EQ(After(0.1f), Near(0)); // On the ground again it begins as the inner machine begins.
	Make.Graph.FindState(ground)->StartsAgain = false;
	Use();
	Character.Set("Moves", true);
	After(0.1f);
	Character.Set("Falls", true);
	Character.Set("Moves", false);
	After(0.1f);
	Character.Set("Falls", false);
	CHECK_EQ(After(0.1f), Near(2)); // Now it still walks.
	CHECK_EQ(StateOf(inner), "Walk");
}

TEST_CASE_FIXTURE(Stage, "A switch, and something that is played once in between")
{
	const uint32_t change = Make.Add(GraphNodeKind::Switch, {{"Fade", 0.4}}), low = Clip("Low", 1, 0, 0),
				   high = Clip("High", 1, 4, 4),
				   shot = Make.Add(GraphNodeKind::OneShot, {{"FadeIn", 0}, {"FadeOut", 0.5}}),
				   strike = Clip("Strike", 2, 8, 12, {{"Play", "Once"}});
	Make.Switch("Up");
	Make.Trigger("Strike");
	Into(low, change, "Off");
	Into(high, change, "On");
	Into(Make.Reads("Up"), change, "Switch");
	Into(change, shot, "Pose");
	Into(strike, shot, "Once");
	Into(Make.Reads("Strike"), shot, "Trigger");
	Into(shot);
	Use();
	CHECK_EQ(After(0.1f), Near(0));
	Character.Set("Up", true);
	CHECK_EQ(After(0.2f), Near(2));
	CHECK_EQ(After(0.2f), Near(4));

	for (int i = 0; i < 2; i++) // As often as it is told.
	{
		Character.Fire("Strike");
		CHECK_EQ(After(0.5f), Near(9));
		CHECK_EQ(After(0.5f), Near(10));
		After(0.5f);
		CHECK_EQ(After(0.25f), Near((11.5 + 4) / 2)); // Halfway back, a quarter of a second before its end.
		CHECK_EQ(After(0.25f), Near(4));
		CHECK_EQ(After(1), Near(4));
	}
	Character.Fire("Strike");
	After(1);
	Character.Set("Strike", false);
	After(0);
	Character.Fire("Strike"); // Again, in the middle of it.
	CHECK_EQ(After(0.5f), Near(9));
}

TEST_CASE_FIXTURE(Stage, "Poses one after the other")
{
	const uint32_t sequence = Make.Add(GraphNodeKind::Sequence, {{"Count", 3}, {"Fade", 0}});
	const uint32_t clips[] = {Clip("One", 1, 1, 1), Clip("Two", 1, 2, 2), Clip("Three", 1, 3, 3)};
	for (int i = 0; i < 3; i++)
		Into(clips[i], sequence, std::to_string(i + 1).c_str());
	Into(sequence);
	Use();
	const auto rounds = [&]
	{
		Character.InGraph = {};
		std::string out;
		for (int i = 0; i < 24; i++)
			if (const char now = static_cast<char>('0' + std::lround(After(0.25f))); i % 4 == 1)
				out += now;
		return out;
	};
	CHECK_EQ(rounds(), "123123");
	Make.Graph.Find(sequence)->Values.Set("AfterTheLast", "Hold");
	Use();
	CHECK_EQ(rounds(), "123333");
	Make.Graph.Find(sequence)->Values.Set("Order", "AtRandom");
	Use();
	const std::string first = rounds();
	CHECK_EQ(first, rounds()); // The same game goes the same way,
	for (size_t i = 1; i < first.size(); i++)
		CHECK_NE(first[i], first[i - 1]); // never the same twice in a row,
	bool isOther = false;
	for (int i = 1; i <= 8; i++) // and not for the whole crowd alike.
	{
		Character.Start = float(i) * 0.01f;
		isOther |= rounds() != first;
	}
	CHECK(isOther);

	Character.Start = 0;
	Character.InGraph = {};
	Make.Graph.Find(sequence)->Values.Set("Order", "InTurn");
	Make.Graph.Find(sequence)->Values.Set("Fade", 0.5);
	Use();
	After(0.5f);
	CHECK_EQ(After(0.25f), Near(1.5)); // Half a second before the end of the first one the second comes in.
}

TEST_CASE_FIXTURE(Stage, "Expressions and speeds")
{
	const uint32_t clip = Clip("Lift", 10, 0, 10), speed = Make.Add(GraphNodeKind::Speed),
				   sum = Make.Add(GraphNodeKind::Expression, {}, "if Fast then Pace * 2 else 1");
	Make.Number("Pace", 1.5f);
	Make.Switch("Fast");
	Into(sum, speed, "Factor");
	Into(clip, speed, "Pose");
	Into(speed);
	Use();
	CHECK_EQ(After(1), Near(1));
	Character.Set("Fast", true);
	CHECK_EQ(After(1), Near(4));
	CHECK_EQ(Character.InGraph.Find(sum)->Value, 3);
	Make.Graph.Find(sum)->Code = "Pace +"; // A mistake: it gives 0, and the rest goes on.
	Use();
	CHECK_EQ(After(1), Near(4));
}

TEST_CASE_FIXTURE(Stage, "Events are told by what the character does now")
{
	const uint32_t machine = Make.Add(GraphNodeKind::StateMachine),
				   walk = State(machine, "Walk", 1, 0, 1, {}, {{0.25f, "Step"}}),
				   strike = State(machine, "Strike", 1, 0, 1, {{"Play", "Once"}}, {{0, "Swing"}, {1, "Landed"}});
	Make.Trigger("Hit");
	Make.Change(machine, walk, strike, "Hit", 10);
	Make.Change(machine, strike, walk, "Hit", 0);
	Into(machine);
	Use();
	After(0.5f);
	CHECK_EQ(TakeEvents(), "Walk:Step");
	After(0.5f);
	CHECK_EQ(TakeEvents(), "");
	Character.Fire("Hit");
	After(0.5f); // Walking fades out and tells no more.
	CHECK_EQ(TakeEvents(), "Strike:Swing");
	After(0.5f);
	CHECK_EQ(TakeEvents(), "Strike:Landed");
	After(0.5f);
	CHECK_EQ(TakeEvents(), "");
	Character.Fire("Hit");
	After(3.5f); // A step longer than the clip.
	CHECK_EQ(TakeEvents(), "Walk:Step Walk:Step Walk:Step Walk:Step");

	Tests::GraphMaker other; // Of what is blended the heavier one tells, by the clip's name.
	std::swap(Make, other);
	const uint32_t blend = Make.Add(GraphNodeKind::Blend1D), slow = Clip("Slow", 2, 0, 1, {}, 0, {{1, "Foot"}}),
				   fast = Clip("Fast", 1, 0, 1, {}, 0, {{0.5f, "Foot"}});
	Into(slow, blend, "1");
	Into(fast, blend, "2");
	Make.Number("Share", 0.2f);
	Into(Make.Reads("Share"), blend, "Position");
	Into(blend);
	Use();
	Character.InGraph = {};
	After(1.7f);
	CHECK_EQ(TakeEvents(), "Slow:Foot");
	Character.Set("Share", 0.8f);
	After(1.1f);
	CHECK_EQ(TakeEvents(), "Fast:Foot");
}

TEST_CASE_FIXTURE(Stage, "A system of a game that runs after the animation hears each event in its step")
{
	const uint32_t machine = Make.Add(GraphNodeKind::StateMachine);
	State(machine, "Walk", 1, 0, 1, {}, {{0.255f, "Left"}, {0.755f, "Right"}});
	Into(machine);
	Use();
	auto world = std::make_unique<World>(Components);
	world->Add<Animator>(world->Create("Walker"), Character);

	std::string heard; // As a system for footsteps would play them.
	std::vector<System> systems = MakeEngineSystems();
	const auto animation = std::ranges::find(systems, "Animation", &System::Name);
	REQUIRE(animation != systems.end());
	systems.insert(animation + 1, System{"Steps", "", [&](StepContext& context)
									  {
										  context.Content.Each<Animator>(
											  [&](Entity, const Animator& walker)
											  {
												  for (const MotionEvent& event : walker.Events)
													  if (event.Step == context.Step)
														  heard += std::format("{} {:.2f} ", event.Name,
															  float(context.Step) * context.Seconds);
											  });
									  }});
	Simulation game(std::move(world), Assets, ProjectSettings{.StepsPerSecond = 100}, std::move(systems));
	for (int i = 0; i < 200; i++)
		game.Step();
	CHECK_EQ(heard, "Left 0.26 Right 0.76 Left 1.26 Right 1.76 ");
}

TEST_CASE_FIXTURE(Stage, "A node that goes into two others is played once")
{
	const uint32_t clip = Clip("Lift", 10, 0, 10),
				   blend = Make.Add(GraphNodeKind::Blend1D, {{"Position", 0.5}, {"Phase", "Free"}}),
				   speed = Make.Add(GraphNodeKind::Speed, {{"Factor", 3}});
	Into(clip, blend, "1");
	Into(clip, speed, "Pose");
	Into(speed, blend, "2");
	Into(blend);
	Use();
	CHECK_EQ(After(1), Near(2)); // As fast as both want it, on average.
	CHECK_EQ(Character.InGraph.Clips.size(), 1);

	// Many in a row would be more ways than anybody could go.
	uint32_t last = blend;
	for (int i = 0; i < 40; i++)
	{
		const uint32_t next =
			Make.Add(GraphNodeKind::Blend1D, {{"Position", 0.5}, {"Phase", i < 20 ? "Free" : "Synced"}});
		Into(last, next, "1");
		Into(last, next, "2");
		last = next;
	}
	const uint32_t shot = Make.Add(GraphNodeKind::OneShot, {{"FadeIn", 0}, {"FadeOut", 0}});
	Make.Trigger("Again");
	Into(Make.Reads("Again"), shot, "Trigger");
	Into(last, shot, "Pose");
	Into(last, shot, "Once");
	Into(shot);
	Use();
	CHECK_EQ(After(1), Near(4));
	Character.Fire("again");
	CHECK_EQ(After(1), Near(2)); // It has begun anew.
}

TEST_CASE_FIXTURE(Stage, "What is missing leaves the character as it rests")
{
	const uint64_t said = Log::LastNumber();
	Use(); // Nothing goes into the Output.
	CHECK_EQ(Height(), 0);
	CHECK_EQ(Log::LastNumber(), said); // As long as nobody plays it, it is only not finished yet.
	CHECK_EQ(After(0.1f), Near(0));
	CHECK_NE(Log::ReadAfter(said).back().Message.find("nothing goes into the Output yet"), std::string::npos);

	const uint32_t blend = Make.Add(GraphNodeKind::Blend1D, {{"Position", 0.25}}), high = Clip("High", 1, 4, 4);
	Into(high, blend, "1"); // And nothing into the other.
	Into(blend);
	Use();
	CHECK_EQ(After(0.1f), Near(3));
	Make.Graph.Find(high)->Clip = AssetId{77};
	Use();
	CHECK_EQ(After(0.1f), Near(0));

	const uint32_t machine = Make.Add(GraphNodeKind::StateMachine);
	Into(machine);
	Use();
	CHECK_EQ(After(0.1f), Near(0));
	Character.Graph = AssetId{78};
	CHECK_EQ(Height(), 0);
	Player.Advance(Character, 0.1f, ++Step);
	CHECK_NE(Log::ReadAfter(said).back().Message.find("there is no asset"), std::string::npos);
}

TEST_CASE_FIXTURE(Stage, "The graph is changed while it is played")
{
	const uint32_t machine = Make.Add(GraphNodeKind::StateMachine), a = State(machine, "A", 10, 0, 10),
				   b = State(machine, "B", 1, 5, 5);
	Make.Switch("Next");
	Make.Change(machine, a, b, "Next", 1);
	Into(machine);
	Use();
	After(1);
	Character.Set("Next", true);
	After(0.5f);
	CHECK_EQ(StateOf(machine), "B");
	Make.Graph.Remove(std::array{a}); // It was still fading out.
	Use();
	CHECK_EQ(After(0.1f), Near(5));
	Make.Graph.Remove(std::array{b});
	Use();
	CHECK_EQ(After(0.1f), Near(0));
	const uint32_t c = State(machine, "C", 1, 7, 7);
	Use();
	CHECK_EQ(After(0.1f), Near(7));
	CHECK_EQ(StateOf(machine), "C");
	CHECK(c != 0);
}

TEST_CASE_FIXTURE(Stage, "Whoever tries a graph out can go to any state")
{
	const uint32_t machine = Make.Add(GraphNodeKind::StateMachine);
	const uint32_t low = State(machine, "Low", 1, 1, 1), high = State(machine, "High", 1, 3, 3);
	Into(machine);
	const uint32_t up = Make.Graph.FreeId();
	Make.Graph.Transitions.push_back(
		{.Id = up, .Machine = machine, .From = low, .To = high, .Condition = "false", .Seconds = 1, .IsOff = true});
	Use();
	After(0.5f);
	Character.InGraph.Asked = high;
	After(0.1f);
	CHECK_EQ(StateOf(machine), "High");
	CHECK_EQ(Character.InGraph.FindMachine(machine)->Stays.back().Transition, 0);
	CHECK_EQ(Character.InGraph.Asked, 0);
	After(1);
	CHECK_EQ(StateOf(machine), "High"); // Once, and not again and again.
	Character.InGraph.Asked = low;
	After(1);
	CHECK_EQ(StateOf(machine), "Low");

	// A transition in its own time, also one that is off.
	Character.InGraph.Asked = up;
	CHECK_EQ(After(0.5f), Near(2));
	CHECK_EQ(StateOf(machine), "High");
	CHECK_EQ(Character.InGraph.FindMachine(machine)->Stays.back().Transition, up);
	CHECK_EQ(After(0.5f), Near(3));
	Character.InGraph.Asked = 999; // Not there: nothing happens.
	CHECK_EQ(After(0.1f), Near(3));
}

TEST_CASE_FIXTURE(Stage, "Without a graph all is as it was")
{
	Character.Motions = {{.Name = "Lift", .Clips = {{MakeClip("Lift", 2, 0, 4, {})}}}};
	Character.Playing = "Lift";
	Character.Parameters = {{"Speed", 1}};
	Player.Advance(Character, 0.5f, 1);
	CHECK_EQ(Height(), Near(1));
	CHECK_FALSE(Character.InGraph.HasBegun);
	Into(Clip("High", 1, 9, 9));
	Use(); // With one its motions do not count.
	CHECK_EQ(After(0.1f), Near(9));
	Character.Graph = {};
	Player.Advance(Character, 0.5f, 1);
	CHECK_EQ(Height(), Near(1));
}

TEST_SUITE_END();
