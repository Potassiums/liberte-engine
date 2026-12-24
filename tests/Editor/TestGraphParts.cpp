// What the panels of an Animation Graph work out without a window: copies of parts of it, where the arrows of a State
// Machine run, and conditions that are put together.
#include "Editor/Animation/GraphCopy.h"
#include "Editor/Animation/StateArrows.h"
#include "Engine/Animation/GraphNodes.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <functional>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

// A machine (10) with the states Stand (20) and Walk (21), each with a clip, that lead to each other by Speed. Beside
// it a value (11) that nobody uses.
AnimationGraph MakeWalking()
{
	AnimationGraph graph;
	graph.Parameters = {{.Name = "Speed", .Max = 6}, {.Name = "Aiming", .Kind = ParameterKind::Switch}};
	const auto add = [&](GraphNodeKind kind, uint32_t id, uint32_t state, vec2 position) -> GraphNode&
	{
		GraphNode node = MakeGraphNode(kind, position);
		node.Id = id;
		node.State = state;
		graph.Nodes.push_back(std::move(node));
		return graph.Nodes.back();
	};
	add(GraphNodeKind::StateMachine, 10, 0, {-300, 20});
	add(GraphNodeKind::Expression, 11, 0, {-300, 200}).Code = "Speed * 2";
	graph.States = {{.Id = 20, .Machine = 10, .Name = "Stand", .Position = {100, 0}},
		{.Id = 21, .Machine = 10, .Name = "Walk", .Position = {100, 200}}};
	graph.Find(10)->First = 20;
	for (const uint32_t state : {20u, 21u})
	{
		add(GraphNodeKind::Output, state + 100, state, {0, 0});
		add(GraphNodeKind::Clip, state + 200, state, {-260, 0});
		graph.Wires.push_back({state + 200, state + 100, "Pose"});
	}
	graph.Wires.push_back({10, graph.OutputOf(0)->Id, "Pose"});
	graph.Transitions = {{.Id = 30, .Machine = 10, .From = 20, .To = 21, .Condition = "Speed > 0.1"},
		{.Id = 31, .Machine = 10, .From = 21, .To = 20, .Condition = "Speed <= 0.1"},
		{.Id = 32, .Machine = 10, .From = 0, .To = 20, .Condition = "Aiming"}};
	return graph;
}

StateBox BoxAt(uint32_t id, vec2 low, vec2 size = {168, 46})
{
	return {id, low, low + size, 8};
}

} // namespace

TEST_SUITE_BEGIN("GraphParts");

TEST_CASE("A machine is copied with all that is in it")
{
	AnimationGraph graph = MakeWalking();
	REQUIRE(CheckAnimationGraph(graph));
	const std::vector<uint32_t> ids{10};
	const AnimationGraph parts = TakeParts(graph, ids);
	CHECK(HasNodes(parts));
	CHECK_FALSE(HasStates(parts)); // They are within it.
	CHECK_EQ(parts.States.size(), 2);
	CHECK_EQ(parts.Transitions.size(), 3);
	CHECK_EQ(parts.Wires.size(), 2); // Not the one to the Output.
	CHECK_EQ(parts.Parameters.size(), 2);
	CHECK_EQ(CornerOf(parts), vec2(-300, 20));

	const std::map<uint32_t, uint32_t> now = PutParts(graph, parts, 0, 0, {40, 40});
	REQUIRE(CheckAnimationGraph(graph));
	const GraphNode& copy = *graph.Find(now.at(10));
	CHECK_EQ(copy.Position, vec2(-260, 60));
	CHECK_EQ(copy.First, now.at(20));
	CHECK_EQ(graph.FindState(now.at(21))->Machine, copy.Id);
	CHECK_EQ(graph.FindState(now.at(21))->Position, vec2(100, 200)); // Only what lies outermost is moved.
	CHECK_EQ(graph.Find(now.at(221))->State, now.at(21));
	CHECK_EQ(graph.FindTransition(now.at(30))->To, now.at(21));
	CHECK_EQ(graph.FindTransition(now.at(32))->From, 0);
	CHECK_EQ(graph.States.size(), 4);
	CHECK_EQ(graph.Parameters.size(), 2); // It speaks of the same ones.
}

TEST_CASE("States are copied into another machine, with a name of their own and what leads between them")
{
	AnimationGraph graph = MakeWalking();
	const std::vector<uint32_t> both{20, 21}, one{21}, output{120};
	CHECK(TakeParts(graph, output).Nodes.empty()); // An Output is nothing by itself.
	const AnimationGraph single = TakeParts(graph, one);
	CHECK(HasStates(single));
	CHECK_FALSE(HasNodes(single));
	CHECK(single.Transitions.empty());

	const AnimationGraph parts = TakeParts(graph, both);
	CHECK_EQ(parts.Transitions.size(), 2); // Out of any state is no state's.
	const std::map<uint32_t, uint32_t> now = PutParts(graph, parts, 0, 10, {0, 300});
	REQUIRE(CheckAnimationGraph(graph));
	CHECK_EQ(graph.FindState(now.at(20))->Name, graph.States[2].Name);
	CHECK_NE(graph.FindState(now.at(20))->Name, "Stand");
	CHECK_EQ(graph.FindState(now.at(20))->Position, vec2(100, 300));
	CHECK_EQ(graph.Find(10)->First, 20); // It begins where it did.
}

TEST_CASE("Parts go through the clipboard, and nothing else does")
{
	const AnimationGraph graph = MakeWalking();
	const std::vector<uint32_t> ids{20, 21};
	const AnimationGraph parts = TakeParts(graph, ids);
	const std::string text = WriteParts(parts);
	CHECK(HasParts(text));
	const Result<AnimationGraph> read = ReadParts(text);
	REQUIRE(read);
	CHECK(*read == parts);

	for (const char* other : {"", "Speed > 1", "{}", "{\"Nodes\": []}", "{\"AnimationGraphParts\": 3}",
			 "{\"AnimationGraphParts\": {\"Nodes\": [{\"Id\": 1, \"Kind\": \"Clip\"}, {\"Id\": 1, \"Kind\": "
			 "\"Clip\"}]}}",
			 "{\"AnimationGraphParts\": {\"Wires\": [[4, 5, \"Pose\"]]}}"})
	{
		INFO(other);
		CHECK_FALSE(ReadParts(other));
	}
	AnimationGraph loose = parts; // Somebody took a line out of the text.
	loose.States.pop_back();
	CHECK_FALSE(ReadParts(WriteParts(loose)));
}

TEST_CASE("Arrows between the same two states lie side by side, and their signs apart")
{
	const std::vector<StateBox> boxes{BoxAt(1, {0, 0}), BoxAt(2, {400, 0})};
	std::vector<StateArrow> arrows{
		{.Id = 10, .From = 1, .To = 2}, {.Id = 11, .From = 2, .To = 1}, {.Id = 12, .From = 1, .To = 2}};
	LayArrows(arrows, boxes, 10, 99);
	for (const StateArrow& arrow : arrows)
	{
		CHECK(arrow.IsSeen());
		CHECK_EQ(arrow.Bow, vec2(0)); // Nothing is in the way.
		// It is seen from edge to edge.
		const StateBox &from = boxes[arrow.From - 1], &to = boxes[arrow.To - 1];
		CHECK_LT(std::abs(from.DistanceTo(arrow.At(arrow.Leaves))), 0.5f);
		CHECK_LT(std::abs(to.DistanceTo(arrow.At(arrow.Comes))), 0.5f);
	}
	for (size_t i = 0; i < arrows.size(); i++)
		for (size_t k = i + 1; k < arrows.size(); k++)
		{
			CHECK_GT(std::abs(arrows[i].Start.y - arrows[k].Start.y), 5);
			CHECK_GE(glm::length(arrows[i].At(arrows[i].Sign) - arrows[k].At(arrows[k].Sign)), 20);
		}
	CHECK_EQ(arrows[1].Start.x, boxes[1].Middle().x); // And the second one the other way.
}

TEST_CASE("An arrow goes round a state that is in its way")
{
	const std::vector<StateBox> boxes{BoxAt(1, {0, 0}), BoxAt(2, {600, 0}), BoxAt(3, {300, 0})};
	std::vector<StateArrow> arrows{{.Id = 10, .From = 1, .To = 2}, {.Id = 11, .From = 1, .To = 3}};
	LayArrows(arrows, boxes, 10, 99);
	CHECK_NE(arrows[0].Bow, vec2(0));
	CHECK_EQ(arrows[1].Bow, vec2(0));
	for (const vec2 point : arrows[0].Line())
		CHECK_GT(boxes[2].DistanceTo(point), 0);
	CHECK_GT(boxes[2].DistanceTo(arrows[0].At(arrows[0].Sign)), 10); // Its sign too.

	// Boxes that lie on each other leave nothing to be seen of it.
	const std::vector<StateBox> close{BoxAt(1, {0, 0}), BoxAt(2, {30, 10})};
	std::vector<StateArrow> hidden{{.Id = 10, .From = 1, .To = 2}};
	LayArrows(hidden, close, 10, 99);
	CHECK_FALSE(hidden[0].IsSeen());
}

TEST_CASE("Something new finds a place where it covers nothing")
{
	const std::vector<StateBox> boxes{BoxAt(1, {0, 0}), BoxAt(2, {400, 0})};
	std::vector<StateArrow> arrows{{.Id = 10, .From = 1, .To = 2}};
	LayArrows(arrows, boxes, 10, 99);
	const vec2 size(168, 46);
	const auto anywhere = [](vec2) { return true; };
	const auto isFree = [&](vec2 at)
	{
		const StateBox own = BoxAt(9, at, size);
		return std::ranges::none_of(boxes, [&](const StateBox& box) { return box.IsOver(own.Low, own.High); }) &&
			   std::ranges::none_of(arrows[0].Line(), [&](vec2 point) { return own.DistanceTo(point) < 0; }) &&
			   own.DistanceTo(arrows[0].At(arrows[0].Sign)) > 10;
	};
	CHECK_EQ(FindFreePlace({0, 300}, size, 20, boxes, arrows, 10, anywhere), vec2(0, 300)); // There is room there.
	const vec2 beside = FindFreePlace({10, 10}, size, 20, boxes, arrows, 10, anywhere);
	CHECK(isFree(beside));
	CHECK_LT(glm::length(beside), 140);
	CHECK_EQ(std::fmod(beside.y, 20.0f), 0);                                      // On the grid.
	CHECK(isFree(FindFreePlace({200, 0}, size, 1, boxes, arrows, 10, anywhere))); // On the arrow.
	const vec2 below = FindFreePlace({0, 0}, size, 20, boxes, arrows, 10, [](vec2 at) { return at.y > 40; });
	CHECK(isFree(below));
	CHECK_GT(below.y, 40);
}

TEST_CASE("One parameter more is asked for in a condition")
{
	const AnimationGraph graph = MakeWalking();
	const GraphParameter &speed = graph.Parameters[0], &aiming = graph.Parameters[1];
	const auto with = [&](const char* condition, const GraphParameter& asked)
	{ return AskForToo(graph, condition, asked).value_or("-"); };
	CHECK_EQ(with("", speed), "Speed > 0");
	CHECK_EQ(with("  ", aiming), "Aiming");
	CHECK_EQ(with("Speed > 2 ", aiming), "Speed > 2 and Aiming");
	CHECK_EQ(with("Aiming", speed), "Aiming and Speed > 0");
	CHECK_EQ(with("Speed > 2", speed), "Speed > 2 and Speed > 0");
	// "and" binds more strongly than "or".
	CHECK_EQ(with("Speed > 2 or time > 1", aiming), "(Speed > 2 or time > 1) and Aiming");
	CHECK_EQ(with("(Speed > 2 or time > 1)", aiming), "(Speed > 2 or time > 1) and Aiming");
	// It may stop in the middle.
	CHECK_EQ(with("Speed > 2 and", aiming), "Speed > 2 and Aiming");
	CHECK_EQ(with("time >", speed), "time > Speed");
	// And it is not asked for twice.
	CHECK_EQ(with("not aiming", aiming), "-");
	CHECK_EQ(with("Speed > 0", speed), "-");
	CHECK_EQ(with("Speed > 0.5", speed), "Speed > 0.5 and Speed > 0");
}

TEST_SUITE_END();
