#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Animation/BlendPlane.h"
#include "Engine/Animation/GraphNodes.h"
#include "Engine/Core/File.h"
#include "Engine/Reflect/Value.h"
#include "Unit/GraphMaker.h"

#include <doctest/doctest.h>

using namespace Engine;

TEST_SUITE_BEGIN("AnimationGraph");

namespace
{

std::string MistakeOf(const AnimationGraph& graph)
{
	const Result<void> good = CheckAnimationGraph(graph);
	return good ? "" : good.GetError().Message;
}

bool Has(const std::string& text, std::string_view part)
{
	return text.find(part) != std::string::npos;
}

std::string ProblemOf(const AnimationGraph& graph, uint32_t id)
{
	for (const GraphProblem& each : ProblemsOf(graph))
		if (each.Id == id)
			return each.Message;
	return "";
}

} // namespace

TEST_CASE("A new graph has an Output, and every kind of node can be made")
{
	AnimationGraph graph;
	REQUIRE_EQ(graph.Nodes.size(), 1);
	CHECK_EQ(MistakeOf(graph), "");
	for (int kind = 1; kind < static_cast<int>(GraphNodeKind::Count); kind++)
	{
		const GraphNode node = MakeGraphNode(static_cast<GraphNodeKind>(kind));
		CHECK_EQ(std::string(NameOf(node.Kind)), TypeOf<GraphNodeKind>().Values[size_t(kind)].Name);
		for (const GraphSocket& socket : InfoOf(node.Kind).Inputs)
			CHECK_EQ(node.Values.Find(socket.Name) != nullptr, socket.Sort != GraphSort::Pose);
		graph.Nodes.push_back(node);
		graph.Nodes.back().Id = graph.FreeId();
	}
	CHECK_EQ(MistakeOf(graph), "");
	// They lie there and do nothing, so only the Output is a problem.
	CHECK_EQ(ProblemsOf(graph).size(), 1);
	const std::vector<GraphSocket> inputs = InputsOf(MakeGraphNode(GraphNodeKind::Blend2D));
	REQUIRE_EQ(inputs.size(), 7);
	CHECK_EQ(inputs[4].Name, "5");
	CHECK_EQ(inputs[5].Name, "X");
}

TEST_CASE("Points on a plane are joined to triangles")
{
	std::vector<float> shares;
	const auto at = [&](const BlendPlane& plane, vec2 place)
	{
		plane.FindShares(place, shares);
		float sum = 0;
		for (const float share : shares)
			sum += share;
		CHECK_EQ(sum, doctest::Approx(1));
		return shares;
	};
	std::vector<vec2> grid;
	for (int y = 0; y < 4; y++)
		for (int x = 0; x < 4; x++)
			grid.push_back(vec2(x, y));
	const BlendPlane plane(grid);
	CHECK_EQ(plane.Triangles().size(), 18); // Two for each square, though four corners lie on one circle.
	CHECK_EQ(plane.Edges().size(), 33);
	for (size_t i = 0; i < grid.size(); i++)
		CHECK_EQ(at(plane, grid[i])[i], doctest::Approx(1));
	for (int i = 0; i <= 700; i++) // What the shares say is where one is: nothing overlaps and nothing is missing.
	{
		const vec2 place(float(i % 31) * 0.1f, float(i % 23) * 0.13f);
		at(plane, place);
		vec2 sum(0);
		for (size_t k = 0; k < grid.size(); k++)
			sum += grid[k] * shares[k];
		CHECK_LT(glm::distance(sum, glm::min(place, vec2(3))), 1e-3f);
	}

	for (const vec2 way : {vec2(1, 0), vec2(0, 1), vec2(1, 2), vec2(2, -1)}) // All on a line, not in its order.
	{
		const std::vector<vec2> points{way * 2.0f, way * 0.0f, way * 1.0f};
		const BlendPlane line(points);
		CHECK(line.Triangles().empty());
		CHECK_EQ(line.Edges().size(), 2);
		CHECK_EQ(at(line, way * 0.5f)[2], doctest::Approx(0.5));
		CHECK_EQ(at(line, way * 1.25f)[0], doctest::Approx(0.25));
		CHECK_EQ(at(line, way * 9.0f)[0], doctest::Approx(1));
	}
	CHECK_EQ(at(BlendPlane(std::vector<vec2>{{1, 1}}), {5, 5})[0], 1);
	CHECK_EQ(at(BlendPlane(std::vector<vec2>{{1, 1}, {1, 1}, {2, 1}}), {1, 1})[0], 1);
	BlendPlane().FindShares({}, shares);
	CHECK(shares.empty());
}

TEST_CASE("Wires fit what they lead to, and never close a circle")
{
	Tests::GraphMaker make;
	const uint32_t clip = make.Add(GraphNodeKind::Clip), blend = make.Add(GraphNodeKind::Blend1D),
				   speed = make.Add(GraphNodeKind::Speed), value = make.Add(GraphNodeKind::Expression, {}, "1");
	AnimationGraph& graph = make.Graph;
	const auto mistake = [&](uint32_t from, uint32_t to, const char* input)
	{
		const AnimationGraph before = graph;
		const Result<void> good = graph.Connect({from, to, input});
		REQUIRE_FALSE(good.IsOk());
		CHECK(graph == before);
		return good.GetError().Message;
	};
	make.Wire(clip, blend, "1");
	make.Wire(blend, speed, "Pose");
	make.Wire(speed, 1, "Pose");
	make.Wire(value, blend, "Position");
	CHECK(Has(mistake(speed, blend, "2"), "would close a circle"));
	CHECK(Has(mistake(clip, clip, "Speed"), "takes a number"));
	CHECK(Has(mistake(value, blend, "2"), "takes a pose"));
	CHECK(Has(mistake(clip, blend, "3"), "has no input '3' for a wire. It has 1, 2 and Position"));
	CHECK(Has(mistake(clip, 1, "Poes"), "Did you mean 'Pose'?"));
	CHECK(Has(mistake(1, blend, "2"), "nothing comes out of node 1"));
	CHECK(Has(mistake(clip, 99, "Pose"), "there is no node 99"));
	CHECK(Has(mistake(clip, value, "Pose"), "no wire can go into"));
	CHECK(Has(mistake(value, clip, "Offset"), "has no input 'Offset' for a wire"));

	make.Wire(clip, 1, "Pose"); // In place of what was there.
	CHECK_EQ(std::ranges::count(graph.Wires, 1u, &GraphWire::To), 1);
	CHECK_EQ(MistakeOf(graph), "");
	const uint32_t machine = make.Add(GraphNodeKind::StateMachine), state = graph.AddState(machine, "Walk", {});
	CHECK(Has(mistake(clip, graph.OutputOf(state)->Id, "Pose"), "a wire cannot lead into a state or out of it"));
	graph.Wires.push_back({clip, blend, "1"});
	CHECK(Has(MistakeOf(graph), "two wires go into 1 of node"));
}

TEST_CASE("A Quat goes where one belongs, and nowhere else")
{
	Tests::GraphMaker make;
	AnimationGraph& graph = make.Graph;
	make.Quat("FootRotation", FromEulerDegrees({0, 90, 0}));
	make.Vec3("Step");
	const uint32_t reach = make.Add(GraphNodeKind::TwoBoneIK), turn = make.Reads("FootRotation"),
				   step = make.Reads("Step");
	const auto mistake = [&](uint32_t from, const char* input)
	{
		const Result<void> good = graph.Connect({from, reach, input});
		return good ? std::string() : good.GetError().Message;
	};
	CHECK(Has(mistake(turn, "TargetPosition"), "takes a Vec3"));
	CHECK(Has(mistake(turn, "RotationWeight"), "comes a Quat"));
	CHECK(Has(mistake(step, "TargetRotation"), "takes a Quat"));
	CHECK_EQ(mistake(turn, "TargetRotation"), "");
	CHECK_EQ(mistake(step, "PoleTarget"), "");
	CHECK_EQ(MistakeOf(graph), "");
	const AnimationGraph whole = graph;
	graph.Parameters.clear();
	CHECK_EQ(MistakeOf(graph), "");
	graph = whole;

	const Result<AnimationGraph> read = FromJson<AnimationGraph>(ToJson(graph), "graph");
	REQUIRE_MESSAGE(read.IsOk(), read.GetError().Describe());
	CHECK(*read == graph);

	graph.Parameters[0].Start = 1;
	CHECK(Has(MistakeOf(graph), "begins with StartQuat"));
	graph = whole;
	graph.Find(reach)->Values.Set("TargetRotation", Json::MakeArray({0, 90, 0})); // Degrees are as good.
	CHECK_EQ(MistakeOf(graph), "");
	CHECK_GT(glm::dot(QuatOf(*graph.Find(reach), "TargetRotation"), FromEulerDegrees({0, 90, 0})), 0.99999f);
	graph.Find(reach)->Values.Set("TargetRotation", Json::MakeArray({0, 90}));
	CHECK(Has(MistakeOf(graph), "the degrees around X, Y and Z"));
	graph = whole;

	make.Wire(reach, 1, "Pose");
	make.Wire(make.Add(GraphNodeKind::StateMachine), reach, "Pose");
	CHECK(Has(ProblemOf(graph, reach), "no start bone yet"));
	graph.Find(reach)->Joint = "Thigh";
	CHECK_EQ(ProblemOf(graph, reach), "");
	const uint32_t sum = make.Add(GraphNodeKind::Expression, {}, "footrotation * 2");
	make.Wire(sum, reach, "PositionWeight");
	CHECK(Has(ProblemOf(graph, sum), "'FootRotation' is a Quat"));
}

TEST_CASE("A Vec3 goes where one belongs, and nowhere else")
{
	Tests::GraphMaker make;
	AnimationGraph& graph = make.Graph;
	make.Vec3("LookAtTarget", {0, 1.6f, 2});
	make.Number("Speed");
	const uint32_t look = make.Add(GraphNodeKind::LookAt), target = make.Reads("LookAtTarget"),
				   speed = make.Reads("Speed");
	const auto mistake = [&](uint32_t from, const char* input)
	{
		const Result<void> good = graph.Connect({from, look, input});
		return good ? std::string() : good.GetError().Message;
	};
	CHECK(Has(mistake(target, "Weight"), "takes a number"));
	CHECK(Has(mistake(target, "Pose"), "comes a Vec3"));
	CHECK(Has(mistake(speed, "LookAtTarget"), "takes a Vec3"));
	CHECK_EQ(mistake(target, "LookAtTarget"), "");
	CHECK_EQ(mistake(speed, "Weight"), "");
	CHECK_EQ(MistakeOf(graph), "");

	// The parameter can be deleted while something reads it, as any other.
	const AnimationGraph whole = graph;
	graph.Parameters.erase(graph.Parameters.begin());
	CHECK_EQ(MistakeOf(graph), "");
	graph = whole;

	const Result<AnimationGraph> read = FromJson<AnimationGraph>(ToJson(graph), "graph");
	REQUIRE_MESSAGE(read.IsOk(), read.GetError().Describe());
	CHECK(*read == graph);

	graph.Parameters[0].Start = 1;
	CHECK(Has(MistakeOf(graph), "begins with StartVec3"));
	graph = whole;
	graph.Find(look)->Values.Set("LookAtTarget", 3);
	CHECK(Has(MistakeOf(graph), "has to be three numbers"));
	graph = whole;
	graph.Find(target)->Joint = "Head";
	CHECK(Has(MistakeOf(graph), "takes no Joint"));
	graph = whole;

	make.Wire(look, 1, "Pose");
	make.Wire(make.Add(GraphNodeKind::StateMachine), look, "Pose");
	CHECK(Has(ProblemOf(graph, look), "no joint yet"));
	graph.Find(look)->Joint = "Head";
	CHECK_EQ(ProblemOf(graph, look), "");
	graph.Find(look)->Values.Set("UpAxis", "-Z");
	CHECK(Has(ProblemOf(graph, look), "along the same line"));

	const uint32_t sum = make.Add(GraphNodeKind::Expression, {}, "lookattarget * 2");
	make.Wire(sum, look, "Weight");
	CHECK(Has(ProblemOf(graph, sum), "'LookAtTarget' is a Vec3"));
	graph.Find(sum)->Code = "Speed * 2"; // Those that come after it are still found.
	CHECK_EQ(ProblemOf(graph, sum), "");
}

TEST_CASE("What makes no sense is told")
{
	Tests::GraphMaker make;
	const uint32_t machine = make.Add(GraphNodeKind::StateMachine), walk = make.State(machine, "Walk"),
				   run = make.State(machine, "Run"), clip = make.Add(GraphNodeKind::Clip);
	const uint32_t change = make.Change(machine, walk, run, "Speed > 2");
	make.Number("Speed");
	const AnimationGraph good = make.Graph;
	REQUIRE_EQ(MistakeOf(good), "");
	CHECK_EQ(good.Find(machine)->First, walk);
	const auto with = [&](auto change)
	{
		AnimationGraph graph = good;
		change(graph);
		return MistakeOf(graph);
	};
	using G = AnimationGraph;
	CHECK(Has(with([](G& g) { g.Nodes[1].Id = 1; }), "is there twice"));
	CHECK(Has(with([&](G& g) { g.FindTransition(change)->Id = machine; }), "is there twice"));
	CHECK(Has(with([](G& g) { g.Nodes[0].Id = 0; }), "has no Id"));
	CHECK(Has(with([](G& g) { g.Nodes.erase(g.Nodes.begin()); }), "exactly one Output, not 0"));
	CHECK(Has(with([&](G& g) { std::erase_if(g.Nodes, [&](const GraphNode& n) { return n.State == run; }); }),
		"the state 'Run' has to have exactly one Output"));
	CHECK(Has(with([&](G& g) { g.Find(clip)->Values.Set("Speed", "fast"); }), "Speed of Clip has to be a number"));
	CHECK(Has(with([&](G& g) { g.Find(clip)->Values.Set("Spee", 1); }), "Did you mean 'Speed'?"));
	CHECK(Has(with([&](G& g) { g.Find(clip)->Values.Set("Play", "Twice"); }), "one of Loop or Once"));
	CHECK(Has(with([&](G& g) { g.Find(clip)->Code = "1"; }), "takes no Code"));
	CHECK(Has(with([&](G& g) { g.Find(clip)->Points = {{0, 0}}; }), "takes no Points"));
	CHECK(Has(with([&](G& g) { g.Find(clip)->State = 77; }), "the state 77, which there is not"));
	CHECK(Has(with([&](G& g) { g.Find(machine)->First = clip; }), "First is to be one of its states"));
	CHECK(Has(with([&](G& g) { g.FindState(run)->Name = "walk"; }), "another state of that name"));
	CHECK(Has(with([&](G& g) { g.FindState(run)->Name = ""; }), "needs a name"));
	CHECK(Has(with([&](G& g) { g.FindState(run)->Machine = clip; }), "has to be the Id of a StateMachine"));
	CHECK(Has(with([&](G& g) { g.Find(machine)->State = walk; }), "never in themselves"));
	CHECK(Has(with([&](G& g) { g.FindTransition(change)->To = 99; }), "To has to be a state"));
	CHECK(Has(with([&](G& g) { g.FindTransition(change)->From = 99; }), "or 0 for whichever it is in"));
	CHECK(Has(with([&](G& g) { g.FindTransition(change)->From = run; }), "from a state to itself"));
	CHECK(Has(with([](G& g) { g.Parameters.push_back({"SPEED"}); }), "another one of that name"));
	CHECK(Has(with([](G& g) { g.Parameters[0].Name = "My Speed"; }), "cannot be a name"));
	CHECK(Has(with([](G& g) { g.Parameters[0].Name = "Time"; }), "cannot be called that"));
	CHECK(Has(with([](G& g) { g.Parameters[0].Min = 5; }), "is above Max"));
	CHECK(Has(with([](G& g) { g.Parameters[0] = {"Jump", ParameterKind::Trigger, 3}; }), "0 or 1"));
}

TEST_CASE("What does not work yet is told, each with its place")
{
	Tests::GraphMaker make;
	AnimationGraph& graph = make.Graph;
	CHECK(Has(ProblemOf(graph, 1), "nothing goes into the Output yet"));
	const uint32_t blend = make.Add(GraphNodeKind::Blend1D), clip = make.Add(GraphNodeKind::Clip),
				   machine = make.Add(GraphNodeKind::StateMachine), value = make.Add(GraphNodeKind::Parameter),
				   sum = make.Add(GraphNodeKind::Expression, {}, "Speed +");
	make.Wire(blend, 1, "Pose");
	make.Wire(clip, blend, "1");
	make.Wire(value, blend, "Position");
	make.Wire(sum, clip, "Speed");
	CHECK_EQ(ProblemOf(graph, blend), "nothing goes into 2");
	CHECK_EQ(ProblemOf(graph, clip), "it has no clip yet");
	CHECK_EQ(ProblemOf(graph, value), "it names no parameter yet");
	CHECK(Has(ProblemOf(graph, sum), "there is no parameter 'Speed'"));
	CHECK_EQ(ProblemOf(graph, machine), ""); // It leads nowhere.
	make.Wire(machine, blend, "2");
	CHECK_EQ(ProblemOf(graph, machine), "it has no states yet");
	const uint32_t walk = make.State(machine, "Walk"), run = make.State(machine, "Run"),
				   change = make.Change(machine, walk, run, " ");
	CHECK(Has(ProblemOf(graph, walk), "has nothing to play yet"));
	CHECK(Has(ProblemOf(graph, change), "never taken"));
	make.Number("Speed");
	graph.FindTransition(change)->Condition = "Speed";
	CHECK(Has(ProblemOf(graph, change), "compare it with something"));
	graph.FindTransition(change)->Condition = "Speed > 1 and time > 2";
	CHECK_EQ(ProblemOf(graph, change), "");
	CHECK(Has(ProblemOf(graph, sum), "something is missing at the end"));
	graph.Find(sum)->Code = "time";
	CHECK(Has(ProblemOf(graph, sum), "no parameter 'time'")); // Only a condition knows how long it has been there.
	CHECK_EQ(MistakeOf(graph), "");
}

TEST_CASE("What is removed takes along what belongs to it")
{
	Tests::GraphMaker make;
	AnimationGraph& graph = make.Graph;
	const uint32_t machine = make.Add(GraphNodeKind::StateMachine);
	make.Wire(machine, 1, "Pose");
	const AnimationGraph empty = graph;
	const uint32_t walk = make.State(machine, "Walk"), run = make.State(machine, "Run"),
				   inner = make.Add(GraphNodeKind::StateMachine, {}, "", walk), deep = make.State(inner, "Deep"),
				   clip = make.Add(GraphNodeKind::Clip, {}, "", deep);
	make.Wire(inner, graph.OutputOf(walk)->Id, "Pose");
	make.Wire(clip, graph.OutputOf(deep)->Id, "Pose");
	make.Change(machine, walk, run, "true");
	const uint32_t any = make.Change(machine, 0, walk, "false");
	REQUIRE_EQ(MistakeOf(graph), "");
	const AnimationGraph full = graph;

	graph.Remove(std::array{graph.OutputOf(walk)->Id, 1u, 999u});
	CHECK(graph == full);
	graph.Remove(std::array{walk});
	CHECK_EQ(MistakeOf(graph), "");
	CHECK_EQ(graph.States.size(), 1);
	CHECK_EQ(graph.Find(machine)->First, run);
	CHECK(graph.Transitions.empty());
	CHECK_FALSE(graph.Find(clip));
	graph.Remove(std::array{run});
	CHECK(graph == empty);

	graph = full;
	graph.Remove(std::array{any});
	CHECK_EQ(graph.Transitions.size(), 1);
	graph.Remove(std::array{machine});
	CHECK_EQ(graph.Nodes.size(), 1);
	CHECK(graph.States.empty());
	CHECK(graph.Wires.empty());
}

TEST_CASE("Nodes are taken out of a line, and inputs out of a blend")
{
	Tests::GraphMaker make;
	AnimationGraph& graph = make.Graph;
	const uint32_t a = make.Add(GraphNodeKind::Clip), b = make.Add(GraphNodeKind::Clip),
				   c = make.Add(GraphNodeKind::Clip), blend = make.Add(GraphNodeKind::Blend1D),
				   speed = make.Add(GraphNodeKind::Speed);
	graph.Find(blend)->Points = {{0, 0}, {1, 0}, {2, 0}};
	make.Wire(a, blend, "1");
	make.Wire(b, blend, "2");
	make.Wire(c, blend, "3");
	make.Wire(blend, speed, "Pose");
	make.Wire(speed, 1, "Pose");
	graph.RemoveInput(blend, 1);
	CHECK_EQ(graph.Find(blend)->Points, std::vector<vec2>{{0, 0}, {2, 0}});
	CHECK_EQ(graph.WireInto(blend, "2")->From, c);
	CHECK_FALSE(graph.WireInto(blend, "3"));
	graph.Remove(std::array{speed}, true);
	CHECK_EQ(graph.WireInto(1, "Pose")->From, blend);
	graph.Remove(std::array{blend}, true);
	CHECK_EQ(graph.WireInto(1, "Pose")->From, a);
	CHECK_EQ(MistakeOf(graph), "");

	const uint32_t sequence = make.Add(GraphNodeKind::Sequence);
	make.Wire(b, sequence, "2");
	graph.RemoveInput(sequence, 0);
	CHECK_EQ(CountPoses(*graph.Find(sequence)), 1);
	CHECK_EQ(graph.WireInto(sequence, "1")->From, b);
	graph.RemoveInput(sequence, 0); // The last one stays.
	CHECK_EQ(CountPoses(*graph.Find(sequence)), 1);
}

TEST_CASE("A parameter is renamed wherever it is used")
{
	Tests::GraphMaker make;
	AnimationGraph& graph = make.Graph;
	make.Number("Speed");
	const uint32_t value = make.Add(GraphNodeKind::Parameter), sum = make.Add(GraphNodeKind::Expression, {}, "speed*2"),
				   machine = make.Add(GraphNodeKind::StateMachine), a = make.State(machine, "A"),
				   b = make.State(machine, "B"), change = make.Change(machine, a, b, "Speed > 1");
	graph.Find(value)->Parameter = "SPEED";
	graph.RenameParameter("speed", "Pace");
	CHECK_EQ(graph.Parameters[0].Name, "Pace");
	CHECK_EQ(graph.Find(value)->Parameter, "Pace");
	CHECK_EQ(graph.Find(sum)->Code, "Pace*2");
	CHECK_EQ(graph.FindTransition(change)->Condition, "Pace > 1");
	CHECK_EQ(graph.FreeParameterName("Pace"), "Pace2");
	CHECK_EQ(graph.FreeParameterName("2 on Ground!"), "onGround");
	CHECK_EQ(graph.FreeParameterName("Log"), "Log2"); // A function has that name.
	CHECK_EQ(graph.FreeParameterName("time"), "time2");
	CHECK_EQ(graph.FreeStateName(machine, "a"), "a 2");
}

TEST_CASE("A graph is written and read as it was")
{
	Tests::GraphMaker make;
	const uint32_t machine = make.Add(GraphNodeKind::StateMachine), walk = make.State(machine, "Walk"),
				   run = make.State(machine, "Run");
	make.Change(machine, walk, run, "Speed > 2");
	make.Number("Speed", 1.5f);
	make.Graph.Parameters[0].Max = 6;
	make.Wire(machine, 1, "Pose");
	const Result<AnimationGraph> read = FromJson<AnimationGraph>(ToJson(make.Graph), "graph");
	REQUIRE_MESSAGE(read.IsOk(), read.GetError().Describe());
	CHECK(*read == make.Graph);
}

TEST_CASE("The motions of an Animator become a graph")
{
	Animator animator;
	CHECK_EQ(MistakeOf(AnimationGraphOf(animator)), "");
	animator.FadeSeconds = 0.3f;
	animator.Motions = {{.Name = "Stand", .Clips = {{AssetId{1}}}},
		{.Name = "Move Fast", .Clips = {{AssetId{3}, 5}, {AssetId{2}, 1}}, .Blend = 2},
		{.Name = "Log", .Clips = {{AssetId{4}}}, .Loops = false, .Next = "Stand"}};
	animator.Playing = "Move Fast";
	const AnimationGraph graph = AnimationGraphOf(animator);
	CHECK_EQ(MistakeOf(graph), "");
	CHECK(ProblemsOf(graph).empty());
	REQUIRE_EQ(graph.States.size(), 3);
	const GraphNode& machine = *graph.Find(graph.WireInto(1, "Pose")->From);
	CHECK_EQ(graph.FindState(machine.First)->Name, "Move Fast");
	CHECK(graph.FindParameter("Stand")->Kind == ParameterKind::Trigger);
	CHECK(graph.FindParameter("Log2"));
	const GraphParameter& blend = *graph.FindParameter("MoveFastBlend");
	CHECK_EQ(blend.Start, 2);
	CHECK_EQ(blend.Min, 1);
	CHECK_EQ(blend.Max, 5);
	REQUIRE_EQ(graph.Transitions.size(), 4); // Into each from anywhere, and back when it has ended.
	CHECK_EQ(graph.Transitions[0].Seconds, 0.3f);
	CHECK(graph.Transitions[3].Wait == TransitionWait::Finished);
	CHECK_EQ(graph.Transitions[3].From, graph.States[2].Id);
	CHECK_EQ(graph.Transitions[3].To, graph.States[0].Id);
}

TEST_SUITE_END();
