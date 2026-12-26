#include "Editor/Animation/GraphShape.h"
#include "Editor/FigureFixture.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Animation/Animator.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct GraphFixture : FigureFixture
{
	std::string Asset = Run("AnimationGraph.Create", R"({"Path": "Hero.animationgraph"})").Find("Asset")->AsString();

	AnimationGraph Graph() { return **Editor->Assets().Load<AnimationGraph>(*AssetId::Parse(Asset)); }
	// `arguments` without the graph. $1, $2, ... are the clips Idle, Walk and Run.
	std::string Whole(const std::string& arguments)
	{
		return With("{\"Graph\": \"" + Asset + "\", " + arguments + "}",
			{Parts.at("Animation Idle"), Parts.at("Animation Walk"), Parts.at("Animation Run")});
	}
	Json Do(const char* command, const std::string& arguments) { return Run(command, Whole(arguments)); }
	std::string Fails(const char* command, const std::string& arguments)
	{
		const AnimationGraph before = Graph();
		const std::string message = FailureOf(command, Whole(arguments));
		CHECK(Graph() == before);
		return message;
	}
	std::string Problems()
	{
		const Json read = Run("AnimationGraph.Read", With(R"({"Graph": $1})", {Asset}));
		std::string out;
		for (const Json& problem : read.Find("Problems")->AsArray())
			out += std::to_string(problem.Find("Id")->AsInteger()) + ": " + problem.Find("Message")->AsString() + "\n";
		return out;
	}
	// Standing and walking, by the speed.
	void MakeWalking()
	{
		Do("AnimationGraph.Add", R"("Parameters": [{"Name": "Speed", "Max": 6}, {"Name": "Wave", "Kind": "Trigger"}],
			"Nodes": [{"Id": 10, "Kind": "StateMachine", "Label": "Moves"}],
			"States": [{"Id": 20, "Machine": 10, "Name": "Stand", "Clip": $1},
				{"Id": 21, "Machine": 10, "Name": "Walk", "Clip": $2}],
			"Transitions": [{"Id": 30, "Machine": 10, "From": 20, "To": 21, "Condition": "Speed > 0.1"},
				{"Id": 31, "Machine": 10, "From": 21, "To": 20, "Condition": "Speed <= 0.1", "Seconds": 0}],
			"Wires": [[10, 1, "Pose"]])");
	}
};

bool Has(const std::string& text, std::string_view part)
{
	return text.find(part) != std::string::npos;
}

} // namespace

TEST_SUITE_BEGIN("AnimationGraphCommands");

TEST_CASE_FIXTURE(GraphFixture, "A character is made by commands and plays its graph in a game")
{
	CHECK(Has(Problems(), "1: nothing goes into the Output yet"));
	MakeWalking();
	CHECK_EQ(Problems(), "");
	Do("AnimationGraph.Add", R"("Parameters": [{"Name": "Target", "Kind": "Vec3", "StartVec3": [0, 1.5, 2]}],
		"Nodes": [{"Id": 60, "Kind": "LookAt", "Joint": "Upper", "Values": {"Weight": 0.8}},
			{"Id": 61, "Kind": "Parameter", "Parameter": "Target"}],
		"Wires": [[10, 60, "Pose"], [61, 60, "LookAtTarget"], [60, 1, "Pose"]])");
	CHECK_EQ(Problems(), "");
	const std::string figure = Run("Model.Place", With(R"({"Model": $1})", {Model})).Find("Entity")->AsString();
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Graph": $2}})", {figure, Asset}));
	const Json entities = *Run("AnimationGraph.Read", With(R"({"Graph": $1})", {Asset})).Find("Entities");
	CHECK_EQ(WriteJson(entities, JsonStyle::Compact), "[\"" + figure + "\"]");
	const auto set = [&](const char* rest) { return "{\"Entity\": \"" + figure + "\", " + rest + "}"; };
	CHECK(Has(FailureOf("Play.SetParameter", set(R"("Name": "Speed", "Value": 2)")), "no game"));

	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 10})");
	const auto read = [&] { return *Run("Animator.Read", With(R"({"Entity": $1})", {figure})).Find("Graph"); };
	const auto newest = [&] { return read().Find("States")->AsArray().back().Find("State")->AsString(); };
	CHECK_EQ(newest(), "Stand");
	Run("Play.SetParameter", set(R"("Name": "speed", "Value": 2)"));
	Run("Play.Step", R"({"Frames": 6})");
	const Json now = read();
	CHECK_EQ(newest(), "Walk");
	REQUIRE_EQ(now.Find("States")->AsArray().size(), 2); // It still fades in.
	CHECK_EQ(now.Find("States")->AsArray()[1].Find("Share")->AsReal(), doctest::Approx(0.5));
	CHECK_EQ(now.Find("States")->AsArray()[1].Find("Transition")->AsInteger(), 30);
	CHECK_EQ(now.Find("Clips")->AsArray().size(), 2);
	CHECK_EQ(now.Find("Parameters")->Find("Speed")->AsReal(), 2);
	CHECK_FALSE(now.Find("Parameters")->Find("Wave")->AsBool());
	Run("Play.SetParameter", set(R"("Name": "Wave", "Value": true)"));
	CHECK(read().Find("Parameters")->Find("Wave")->AsBool());
	Run("Play.Step");
	CHECK_FALSE(read().Find("Parameters")->Find("Wave")->AsBool());
	CHECK(Has(FailureOf("Play.SetParameter", set(R"("Name": "Sped", "Value": 2)")), "Did you mean 'Speed'?"));
	CHECK(Has(FailureOf("Play.SetParameter", set(R"("Name": "Speed", "Value": "fast")")), "has to be a number"));

	// A place to look at.
	CHECK(Has(FailureOf("Play.SetParameter", set(R"("Name": "Target", "Value": 2)")), "is a Vec3"));
	CHECK(Has(FailureOf("Play.SetParameter", set(R"("Name": "Speed", "Value": [1, 2, 3])")), "has to be a number"));
	CHECK_EQ(WriteJson(*read().Find("Parameters")->Find("Target"), JsonStyle::Compact), "[0,1.5,2]");
	Run("Play.SetParameter", set(R"("Name": "Target", "Value": [4, 5, 6])"));
	Run("Play.Step");
	const Json looks = read();
	CHECK_EQ(WriteJson(*looks.Find("Parameters")->Find("Target"), JsonStyle::Compact), "[4,5,6]");
	REQUIRE_EQ(looks.Find("LooksAt")->AsArray().size(), 1);
	CHECK_EQ(WriteJson(*looks.Find("LooksAt")->AsArray()[0].Find("Target"), JsonStyle::Compact), "[4,5,6]");
	CHECK_EQ(looks.Find("LooksAt")->AsArray()[0].Find("Strength")->AsReal(), doctest::Approx(0.8));

	// The same from a script, which is told when it is the wrong kind.
	const auto line = [&](const char* code)
	{ return WriteJson(Json::MakeObject({{"Entity", figure}, {"Text", code}}), JsonStyle::Compact); };
	Run("Script.Run", line("entity.Animator:Set('Target', Vec3(7, 8, 9))"));
	CHECK_EQ(WriteJson(*read().Find("Parameters")->Find("Target"), JsonStyle::Compact), "[7,8,9]");
	CHECK(Has(FailureOf("Script.Run", line("entity.Animator:Set('Target', 3)")), "Target is a Vec3"));
	CHECK(Has(FailureOf("Script.Run", line("entity.Animator:Set('Speed', Vec3(1, 2, 3))")), "Speed is no Vec3"));

	// A limb that reaches there, and a rotation for its end. The two joints of this character are too few for one.
	Run("Play.Stop");
	Do("AnimationGraph.Add", R"("Parameters": [{"Name": "Slope", "Kind": "Quat", "StartQuat": [0, 90, 0]}],
		"Nodes": [{"Id": 62, "Kind": "TwoBoneIK", "Joint": "Lower", "Values": {"PositionWeight": 0.25}},
			{"Id": 63, "Kind": "Parameter", "Parameter": "Slope"}],
		"Wires": [[60, 62, "Pose"], [61, 62, "TargetPosition"], [63, 62, "TargetRotation"], [62, 1, "Pose"]])");
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step");
	const auto isTurn = [](const Json& written, vec3 degrees)
	{
		const Result<quat> turn = FromJson<quat>(written, "turn");
		return turn && std::abs(glm::dot(*turn, FromEulerDegrees(degrees))) > 0.99999f;
	};
	CHECK(isTurn(*read().Find("Parameters")->Find("Slope"), {0, 90, 0}));
	CHECK(Has(FailureOf("Play.SetParameter", set(R"("Name": "Slope", "Value": 2)")), "is a Quat"));
	Run("Play.SetParameter", set(R"("Name": "Slope", "Value": [0, 0, 30])"));
	Run("Script.Run", line("entity.Animator:Set('Target', Vec3(7, 8, 9))"));
	Run("Play.Step");
	const Json reaches = *read().Find("Reaches");
	REQUIRE_EQ(reaches.AsArray().size(), 1);
	CHECK(isTurn(*reaches.AsArray()[0].Find("TargetRotation"), {0, 0, 30}));
	CHECK_EQ(WriteJson(*reaches.AsArray()[0].Find("TargetPosition"), JsonStyle::Compact), "[7,8,9]");
	CHECK_EQ(reaches.AsArray()[0].Find("PositionWeight")->AsReal(), 0.25);
	CHECK_EQ(reaches.AsArray()[0].Find("RotationWeight")->AsReal(), 1);
	CHECK_EQ(read().Find("LooksAt")->AsArray().size(), 1);
	Run("Script.Run", line("entity.Animator:Set('Slope', Rotation.Degrees(45, 0, 0))"));
	CHECK(isTurn(*read().Find("Parameters")->Find("Slope"), {45, 0, 0}));
	CHECK(Has(FailureOf("Script.Run", line("entity.Animator:Set('Slope', Vec3(1, 2, 3))")), "Slope is a Quat"));
	CHECK(Has(
		FailureOf("Script.Run", line("entity.Animator:Set('Target', Rotation.Degrees(1, 2, 3))")), "Target is a Vec3"));
	CHECK(Has(
		FailureOf("Script.Run", line("entity.Animator:Set('Speed', Rotation.Degrees(1, 2, 3))")), "Speed is no Quat"));

	// What the game set is gone with it.
	CHECK(Has(FailureOf("AnimationGraph.Set", With(R"({"Graph": $1, "Parts": []})", {Asset})), "Play.Stop"));
	Run("Play.Stop");
	CHECK(Editor->Scene().TryGet<Animator>(Find(figure))->Parameters.empty());
}

TEST_CASE_FIXTURE(GraphFixture, "A graph is changed and taken back by commands")
{
	const AnimationGraph empty = Graph();
	MakeWalking();
	const AnimationGraph first = Graph();
	REQUIRE_EQ(first.Nodes.size(), 6); // An Output and a Clip in each state.
	CHECK_EQ(first.Find(10)->First, 20);
	CHECK_EQ(first.WireInto(first.OutputOf(21)->Id, "Pose")->From, first.Nodes.back().Id);

	// The same again: the Ids are taken, so there are others, and all that is added follows.
	const Json again =
		Do("AnimationGraph.Add", R"("Nodes": [{"Id": 10, "Kind": "StateMachine"}, {"Id": 11, "Kind": "Speed"}],
		"States": [{"Id": 20, "Machine": 10, "Name": "Stand"}], "Wires": [[10, 11, "Pose"]],
		"Transitions": [{"Machine": 10, "From": 0, "To": 20, "Condition": "Wave"}])");
	const auto idOf = [&](const char* list, size_t i)
	{ return static_cast<uint32_t>(again.Find(list)->AsArray().at(i).AsInteger()); };
	const uint32_t machine = idOf("Nodes", 0), state = idOf("States", 0), change = idOf("Transitions", 0);
	CHECK_NE(machine, 10);
	CHECK_EQ(idOf("Nodes", 1), 11);
	CHECK_EQ(Graph().WireInto(11, "Pose")->From, machine);
	CHECK_EQ(Graph().FindState(state)->Machine, machine);
	CHECK_EQ(Graph().FindTransition(change)->To, state);
	CHECK_EQ(Graph().Find(machine)->First, state);
	REQUIRE(Editor->Undo().IsOk());
	CHECK(Graph() == first);

	Do("AnimationGraph.Set", R"("Parts": [{"Id": 10, "Label": "Legs", "Position": [40, 5]}, {"Id": 21, "Name": "Go"},
		{"Id": 30, "Wait": "Finished", "When": "AtTheEnd"}])");
	CHECK_EQ(Graph().Find(10)->Label, "Legs");
	CHECK_EQ(Graph().FindState(21)->Name, "Go");
	CHECK(Graph().FindTransition(30)->Wait == TransitionWait::Finished);
	Do("AnimationGraph.SetParameters", R"("Parameters": [{"Name": "speed", "Start": 1, "NewName": "Pace"}])");
	CHECK_EQ(Graph().FindParameter("Pace")->Start, 1);
	CHECK_EQ(Graph().FindParameter("Pace")->Max, 6);
	CHECK_EQ(Graph().FindTransition(31)->Condition, "Pace <= 0.1");
	Do("AnimationGraph.Remove", R"("Parts": [21], "Parameters": ["Wave"])");
	CHECK(Graph().Transitions.empty());
	CHECK_EQ(Graph().States.size(), 1);
	CHECK_EQ(Graph().Parameters.size(), 1);
	Do("AnimationGraph.Disconnect", R"("Inputs": [[1, "Pose"]])");
	Do("AnimationGraph.Connect", R"("Wires": [[10, 1, "Pose"]])");
	CHECK_EQ(Graph().Wires.size(), 2);
	Do("AnimationGraph.Arrange", R"("Parts": [])");
	for (int i = 0; i < 7; i++)
		REQUIRE(Editor->Undo().IsOk());
	CHECK(Graph() == empty);
}

TEST_CASE_FIXTURE(GraphFixture, "What cannot be done with a graph is said, and changes nothing")
{
	MakeWalking();
	const char *add = "AnimationGraph.Add", *change = "AnimationGraph.Set";
	CHECK(Has(Fails(add, R"("Nodes": [{"Kind": "Clp"}])"), "Did you mean 'Clip'?"));
	CHECK(Has(Fails(add, R"("Nodes": [{"Kind": "Output"}])"), "an Output already"));
	CHECK(Has(Fails(add, R"("Nodes": [{"Id": 5, "Kind": "Clip"}, {"Id": 5, "Kind": "Clip"}])"), "the Id 5"));
	CHECK(Has(Fails(add, R"("Nodes": [{"Kind": "Clip", "Values": {"Sped": 1}}])"), "Did you mean 'Speed'?"));
	CHECK(Has(Fails(add, R"("States": [{"Machine": 10, "Name": "walk"}])"), "another state of that name"));
	CHECK(Has(Fails(add, R"("States": [{"Machine": 11, "Name": "Run"}])"), "has to be the Id of a StateMachine"));
	CHECK(Has(Fails(add, R"("Parameters": [{"Name": "Speed"}])"), "another one of that name"));
	CHECK(Has(Fails(add, R"("Transitions": [{"Machine": 10, "From": 20, "To": 10}])"), "To has to be a state"));
	CHECK(Has(Fails(change, R"("Parts": [{"Id": 99}])"), "there is no node, state or transition 99. There are 1, 10"));
	CHECK(Has(Fails(change, R"("Parts": [{"Name": "x"}])"), "its Id is missing"));
	CHECK(Has(Fails(change, R"("Parts": {"Id": 10})"), "has to be a list"));
	CHECK(Has(Fails(change, R"("Parts": [{"Id": 10, "Kind": "Clip"}])"), "is a StateMachine and stays one"));
	CHECK(Has(Fails(change, R"("Parts": [{"Id": 30, "Conditon": "true"}])"), "Condition"));
	const char* parameters = "AnimationGraph.SetParameters";
	CHECK(Has(Fails(parameters, R"("Parameters": [{"Name": "Spede"}])"), "Did you mean 'Speed'?"));
	CHECK(Has(Fails(parameters, R"("Parameters": [{"Name": "Speed", "NewName": "wave"}])"), "'Wave' already"));
	CHECK(Has(Fails(parameters, R"("Parameters": [{"Name": "Speed", "NewName": "2"}])"), "2"));
	CHECK(Has(Fails(parameters, R"("Parameters": [{"Start": 1}])"), "its Name is missing"));
	CHECK(Has(Fails("AnimationGraph.Remove", R"("Parts": [1])"), "is an Output, which has to stay"));
	CHECK(
		Has(Fails("AnimationGraph.Disconnect", R"("Inputs": [[10, "Pose"]])"), "no wire goes into 'Pose' of node 10"));
	CHECK(Has(Fails("AnimationGraph.Arrange", R"("Parts": [30])"), "30 is no state"));
	CHECK(Has(FailureOf("AnimationGraph.Create", R"({"Path": "Hero.graph"})"), "has to end in .animationgraph"));
	const std::string box = Create("Box");
	CHECK(Has(FailureOf("AnimationGraph.Create", With(R"({"Path": "B.animationgraph", "From": $1})", {box})),
		"\"Box\" has no Animator"));

	// What does not work yet is no mistake, but it is told.
	Do(change, R"("Parts": [{"Id": 30, "Condition": "Sped > 1"}])");
	CHECK(Has(Problems(), "30: there is no parameter 'Sped'. Did you mean 'Speed'?"));
}

TEST_CASE_FIXTURE(GraphFixture, "The motions a character has become a graph that does the same")
{
	const std::string figure = Run("Model.Place", With(R"({"Model": $1})", {Model})).Find("Entity")->AsString();
	Asset = Run("AnimationGraph.Create", With(R"({"Path": "Same.animationgraph", "From": $1})", {figure}))
				.Find("Asset")
				->AsString();
	CHECK_EQ(Problems(), "");
	const AnimationGraph graph = Graph();
	CHECK_EQ(graph.States.size(), Editor->Scene().TryGet<Animator>(Find(figure))->Motions.size());
	const auto isApart = [](vec2 a, vec2 aSize, vec2 b, vec2 bSize)
	{
		const vec2 low = max(a, b), high = min(a + aSize, b + bSize);
		return low.x >= high.x || low.y >= high.y;
	};
	for (const GraphState& a : graph.States)
		for (const GraphState& b : graph.States)
			if (a.Id < b.Id)
				CHECK(isApart(a.Position, s_StateSize, b.Position, s_StateSize));
	for (const GraphNode& a : graph.Nodes)
		for (const GraphNode& b : graph.Nodes)
			if (a.Id < b.Id && a.State == b.State)
				CHECK(isApart(a.Position, ShapeOf(graph, a).Size, b.Position, ShapeOf(graph, b).Size));
}

TEST_CASE_FIXTURE(GraphFixture, "The kinds of nodes are told")
{
	const Json all = Run("AnimationGraph.Kinds");
	CHECK_EQ(all.Find("Kinds")->AsArray().size(), static_cast<size_t>(GraphNodeKind::Count));
	CHECK_FALSE(all.Find("FormulaFunctions")->AsArray().empty());
	const Json blends = Run("AnimationGraph.Kinds", R"({"Kind": "Blend*"})");
	REQUIRE_EQ(blends.Find("Kinds")->AsArray().size(), 2);
	CHECK(blends.Find("Kinds")->AsArray()[0].Find("HasPoints")->AsBool());
}

TEST_CASE("States are put in order by how far they are from the first one")
{
	AnimationGraph graph;
	GraphNode node = MakeGraphNode(GraphNodeKind::StateMachine);
	node.Id = 2;
	graph.Nodes.push_back(node);
	std::vector<uint32_t> states;
	for (int i = 0; i < 12; i++)
		states.push_back(graph.AddState(2, "S" + std::to_string(i), vec2(float(i), 50)));
	const auto lead = [&](size_t from, size_t to)
	{ graph.Transitions.push_back({.Id = graph.FreeId(), .Machine = 2, .From = states[from], .To = states[to]}); };
	lead(0, 1);
	lead(1, 2);
	lead(2, 0);
	ArrangeStates(graph, 2);
	const auto at = [&](size_t state) { return graph.FindState(states[state])->Position; };
	CHECK(at(0) == vec2(0, 50));
	CHECK(at(1).x > at(0).x + s_StateSize.x);
	CHECK(at(2).x > at(1).x + s_StateSize.x);
	CHECK(graph.Find(2)->EntryPosition.x + s_EntrySize.x < at(0).x);
	for (size_t a = 0; a < states.size(); a++)
		for (size_t b = a + 1; b < states.size(); b++)
			CHECK((abs(at(a).x - at(b).x) > s_StateSize.x || abs(at(a).y - at(b).y) > s_StateSize.y));
}

TEST_SUITE_END();
