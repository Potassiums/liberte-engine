#include "Engine/Animation/GraphNodes.h"

#include "Engine/Core/Text.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
#include <format>
#include <utility>

namespace Engine
{

namespace
{

std::string WithoutSpaces(const std::string& text) // "After the Last" becomes "AfterTheLast".
{
	std::string out;
	for (size_t i = 0; i < text.size(); i++)
		if (text[i] != ' ')
			out += i > 0 && text[i - 1] == ' ' ? static_cast<char>(std::toupper(static_cast<unsigned char>(text[i])))
											   : text[i];
	return out;
}

GraphSocket Pose(const char* title, const char* note = "")
{
	GraphSocket socket;
	socket.Title = title;
	socket.Name = WithoutSpaces(title);
	socket.Note = note;
	return socket;
}

struct Range
{
	double Min = 0, Max = 0, Step = 0.01;
	const char* Unit = "";
};

GraphSocket Number(const char* title, float standard, const char* note, const Range& range = {})
{
	GraphSocket socket = Pose(title, note);
	socket.Sort = GraphSort::Number;
	socket.Standard = standard;
	socket.Min = range.Min;
	socket.Max = range.Max;
	socket.Step = range.Step;
	socket.Unit = range.Unit;
	return socket;
}

GraphSocket Fixed(GraphSocket socket)
{
	socket.HasPin = false;
	return socket;
}

GraphSocket OnOff(const char* title, const char* note)
{
	GraphSocket socket = Pose(title, note);
	socket.Sort = GraphSort::Switch;
	return socket;
}

GraphSocket Three(const char* title, const char* note)
{
	GraphSocket socket = Pose(title, note);
	socket.Sort = GraphSort::Vec3;
	return socket;
}

GraphSocket Turn(const char* title, const char* note)
{
	GraphSocket socket = Pose(title, note);
	socket.Sort = GraphSort::Quat;
	return socket;
}

GraphChoice Choice(const char* title, std::vector<std::string> titles, const char* note)
{
	GraphChoice choice{title, WithoutSpaces(title), std::move(titles), {}, note};
	for (const std::string& one : choice.Titles)
		choice.Names.push_back(WithoutSpaces(one));
	return choice;
}

std::vector<GraphNodeInfo> MakeInfos()
{
	using K = GraphNodeKind;
	using F = GraphFamily;
	constexpr Range fade{0, 60, 0.01, "s"}, speed{-100, 100, 0.01, "x"};
	const GraphChoice phase = Choice("Phase", {"Synced", "Free"},
		"Synced: what is mixed goes through its round together, so that the feet stay in step, and the round takes as "
		"long as the mixture of their lengths. Free: each takes its own time");
	std::vector<GraphNodeInfo> all;
	const auto add = [&](GraphNodeInfo info) { all.push_back(std::move(info)); };

	add({.Kind = K::Output,
		.Title = "Output Pose",
		.Family = F::Output,
		.Note = "How the character stands in the end. Every graph and every state has exactly one",
		.Width = 150,
		.Inputs = {Pose("Pose")},
		.Gives = false});
	add({.Kind = K::Clip,
		.Title = "Clip",
		.Family = F::Pose,
		.Note = "Plays an animation. It begins anew whenever it comes in after it was not to be seen",
		.Width = 210,
		.Inputs = {Number("Speed", 1, "1: as fast as it was made. Below 0 it goes backwards", speed),
			Fixed(Number("Offset", 0, "Where it begins, as a share of its length", {0, 1, 0.005}))},
		.Choices = {Choice("Play", {"Loop", "Once"}, "Loop: round and round. Once: it stays as it ended")}});
	add({.Kind = K::Blend1D,
		.Title = "Blend 1D",
		.Family = F::Blend,
		.Note = "Goes smoothly between poses along a line, by a number: from standing over walking to running by the "
				"speed. Its inputs are called 1, 2, ..., and Points says where on the line each is played alone",
		.Width = 230,
		.Inputs = {Number("Position", 0, "Where on the line it is")},
		.Choices = {phase},
		.HasPoints = true});
	add({.Kind = K::Blend2D,
		.Title = "Blend 2D",
		.Family = F::Blend,
		.Note = "Goes smoothly between poses on a plane, by two numbers: standing and walking to all sides by the "
				"speed sideways and ahead. Its inputs are called 1, 2, ..., and Points says where each is played alone",
		.Width = 230,
		.Inputs = {Number("X", 0, "Where on the plane it is, to the right"),
			Number("Y", 0, "Where on the plane it is, upwards")},
		.Choices = {phase},
		.HasPoints = true});
	add({.Kind = K::StateMachine,
		.Title = "State Machine",
		.Family = F::Pose,
		.Note = "Is in one of its states and goes to another when the condition of a transition holds. Each state has "
				"nodes of its own",
		.Width = 200});
	add({.Kind = K::Switch,
		.Title = "Switch",
		.Family = F::Blend,
		.Note = "One pose while something is off and another while it is on",
		.Inputs = {Pose("Off"), Pose("On"), OnOff("Switch", "On: the second pose"),
			Fixed(Number("Fade", 0.2f, "How long the change takes", fade))}});
	add({.Kind = K::OneShot,
		.Title = "One Shot",
		.Family = F::Blend,
		.Note = "Plays something once in place of the pose when a trigger tells it to, and then goes back",
		.Inputs = {Pose("Pose", "What is seen all the other time"), Pose("Once"),
			OnOff("Trigger", "Each time it goes on, Once is played from its beginning"),
			Fixed(Number("Fade In", 0.1f, "How long it takes to come in", fade)),
			Fixed(Number("Fade Out", 0.2f, "How long before its end the pose begins to come back", fade))}});
	add({.Kind = K::Sequence,
		.Title = "Sequence",
		.Family = F::Pose,
		.Note = "Plays its poses one after the other. They are called 1, 2, ..., and Count says how many there are",
		.Inputs = {Fixed(Number("Fade", 0.2f, "From each to the next", fade))},
		.Choices = {Choice("Order", {"In Turn", "At Random"}, "At Random: never the same twice in a row"),
			Choice("After the Last", {"Begin Again", "Hold"}, "Counts for In Turn only")},
		.HasCount = true});
	add({.Kind = K::Speed,
		.Title = "Speed",
		.Family = F::Pose,
		.Note = "Makes everything that comes in go faster or slower",
		.Width = 160,
		.Inputs = {Pose("Pose"), Number("Factor", 1, "2: twice as fast. 0 holds it", speed)}});
	add({.Kind = K::LookAt,
		.Title = "Look At",
		.Family = F::Pose,
		.Note =
			"Turns one joint of the pose, the node's Joint, so that it points at a place in the world, and all that "
			"hangs on it turns along: a head that follows somebody. Other joints stay as they are",
		.Width = 230,
		.Inputs = {Pose("Pose"),
			Three("Look At Target", "Where it looks: a place in the world, as the WorldPosition of an entity"),
			Number("Weight", 1, "How much of the turn is made. 0: the pose stays as it is. 1: it points at the target",
				{0, 1, 0.005})},
		.Choices = {Choice("Aim Axis", {"+Z", "-Z", "+X", "-X", "+Y", "-Y"},
						"The axis of the joint that points at the target: of a head the one that comes out of its "
						"face"),
			Choice("Up Axis", {"+Y", "-Y", "+Z", "-Z", "+X", "-X"},
				"The axis of the joint that points upwards, as far as the target lets it: of a head the one that comes "
				"out of its top")},
		.JointTitle = "Joint",
		.JointNote = "The joint that is turned. What hangs on it turns along"});
	add({.Kind = K::TwoBoneIK,
		.Title = "Two Bone IK",
		.Family = F::Pose,
		.Note =
			"Bends a leg or an arm of the pose so that its end is at a place in the world: a foot on a step, a hand "
			"on a railing. The node's Joint is the one that the limb begins with, a thigh or an upper arm. The two "
			"below it follow from that: where it bends, and its end. The bones keep their lengths",
		.Width = 250,
		.Inputs = {Pose("Pose"),
			Three("Target Position",
				"Where the end of the limb is to be: a place in the world, as the WorldPosition of "
				"an entity. If it is too far away the limb is stretched out towards it"),
			Turn("Target Rotation",
				"How the last joint is to be turned in the world, as the WorldRotation of an entity"),
			Three("Pole Target", "Where the knee or the elbow points: a place in the world, best well in front of the "
								 "knee or behind the elbow"),
			Number("Position Weight", 1,
				"How far the end goes to Target Position. 0: it stays where the pose has it. 1: it is there",
				{0, 1, 0.005}),
			Number("Rotation Weight", 1,
				"How far the last joint is turned to Target Rotation. 0: it stays on the limb as the pose has it. 1: "
				"it is turned like that",
				{0, 1, 0.005})},
		.JointTitle = "Start Bone",
		.JointNote =
			"The joint that the limb begins with, such as a thigh or an upper arm. The two below it bend with it"});
	add({.Kind = K::Parameter,
		.Title = "Parameter",
		.Family = F::Value,
		.Note = "Gives what a parameter of the graph is now",
		.Width = 150});
	add({.Kind = K::Expression,
		.Title = "Expression",
		.Family = F::Value,
		.Note = "Gives what its formula says. That can name every parameter of the graph, as in Speed * 2 or in "
				"Speed > 1 and OnGround",
		.Width = 210});
	return all;
}

} // namespace

const char* TitleOf(GraphFamily family)
{
	constexpr const char* titles[] = {"Output", "Poses", "Blends", "Values"};
	static_assert(std::size(titles) == static_cast<size_t>(GraphFamily::Count));
	return titles[static_cast<size_t>(family)];
}

std::optional<size_t> GraphNodeInfo::FindInput(std::string_view name) const
{
	const auto found = std::ranges::find(Inputs, name, &GraphSocket::Name);
	return found == Inputs.end() ? std::optional<size_t>() : static_cast<size_t>(found - Inputs.begin());
}

const GraphNodeInfo& InfoOf(GraphNodeKind kind)
{
	static const std::vector<GraphNodeInfo> s_Infos = MakeInfos();
	assert(
		s_Infos.size() == static_cast<size_t>(GraphNodeKind::Count) && s_Infos[static_cast<size_t>(kind)].Kind == kind);
	return s_Infos[static_cast<size_t>(kind)];
}

const char* NameOf(GraphNodeKind kind)
{
	return TypeOf<GraphNodeKind>().Values[static_cast<size_t>(kind)].Name.c_str();
}

std::string TitleOf(const GraphNode& node)
{
	return !node.Label.empty()                                                ? node.Label
		   : node.Kind == GraphNodeKind::Parameter && !node.Parameter.empty() ? node.Parameter
																			  : InfoOf(node.Kind).Title;
}

size_t CountPoses(const GraphNode& node)
{
	const GraphNodeInfo& info = InfoOf(node.Kind);
	if (info.HasPoints)
		return node.Points.size();
	if (!info.HasCount)
		return 0;
	const Json* count = node.Values.Find("Count");
	return count && count->IsInteger() ? static_cast<size_t>(std::max<int64_t>(count->AsInteger(), 0)) : 2;
}

std::vector<GraphSocket> InputsOf(const GraphNode& node)
{
	std::vector<GraphSocket> all;
	for (size_t i = 0; i < CountPoses(node); i++)
		all.push_back(Pose(std::to_string(i + 1).c_str()));
	std::ranges::copy(InfoOf(node.Kind).Inputs, std::back_inserter(all));
	return all;
}

bool Fits(GraphSort gives, GraphSort takes)
{
	const auto isNumber = [](GraphSort sort) { return sort == GraphSort::Number || sort == GraphSort::Switch; };
	return gives == takes || (isNumber(gives) && isNumber(takes));
}

bool IsThreeNumbers(GraphSort sort)
{
	return sort == GraphSort::Vec3 || sort == GraphSort::Quat;
}

GraphSort SortOf(ParameterKind kind)
{
	return kind == ParameterKind::Number ? GraphSort::Number
		   : kind == ParameterKind::Vec3 ? GraphSort::Vec3
		   : kind == ParameterKind::Quat ? GraphSort::Quat
										 : GraphSort::Switch;
}

std::optional<GraphSort> SortOf(const AnimationGraph& graph, const GraphNode& node)
{
	if (!InfoOf(node.Kind).Gives)
		return {};
	if (node.Kind == GraphNodeKind::Parameter)
	{
		const GraphParameter* parameter = graph.FindParameter(node.Parameter);
		return parameter ? SortOf(parameter->Kind) : GraphSort::Number;
	}
	if (node.Kind == GraphNodeKind::Expression)
	{
		const Result<Formula> formula = Formula::Read(node.Code, FormulaNamesOf(graph, false));
		return formula && formula->Gives() == FormulaSort::Switch ? GraphSort::Switch : GraphSort::Number;
	}
	return GraphSort::Pose;
}

float NumberOf(const GraphNode& node, std::string_view input)
{
	const GraphNodeInfo& info = InfoOf(node.Kind);
	const std::optional<size_t> found = info.FindInput(input);
	assert(found);
	const Json* value = node.Values.Find(input);
	if (value && value->IsBool())
		return value->AsBool() ? 1.0f : 0.0f;
	return value && value->IsNumber() ? static_cast<float>(value->AsReal()) : info.Inputs[*found].Standard;
}

vec3 Vec3Of(const GraphNode& node, std::string_view input)
{
	vec3 out(0);
	if (const Json* value = node.Values.Find(input))
		if (const Result<vec3> read = FromJson<vec3>(*value, std::string(input)))
			out = *read;
	return out;
}

quat QuatOf(const GraphNode& node, std::string_view input)
{
	quat out(1, 0, 0, 0);
	if (const Json* value = node.Values.Find(input))
		if (const Result<quat> read = FromJson<quat>(*value, std::string(input)))
			out = *read;
	return out;
}

vec3 AxisNamed(std::string_view name)
{
	assert(name.size() == 2 && name[1] >= 'X' && name[1] <= 'Z');
	vec3 axis(0);
	axis[name[1] - 'X'] = name[0] == '-' ? -1.0f : 1.0f;
	return axis;
}

const std::string& ChosenOf(const GraphNode& node, size_t choice)
{
	const GraphChoice& all = InfoOf(node.Kind).Choices[choice];
	const Json* value = node.Values.Find(all.Name);
	const auto found = value && value->IsString() ? std::ranges::find(all.Names, value->AsString()) : all.Names.end();
	return found == all.Names.end() ? all.Names.front() : *found;
}

bool Chose(const GraphNode& node, std::string_view name)
{
	for (size_t i = 0; i < InfoOf(node.Kind).Choices.size(); i++)
		if (ChosenOf(node, i) == name)
			return true;
	return false;
}

Result<void> CheckGraphValue(const GraphNode& node, const std::string& name, const Json& value)
{
	const GraphNodeInfo& info = InfoOf(node.Kind);
	const auto wrong = [&](const std::string& valid)
	{
		return Error{
			std::format("{} of {} has to be {}, not {}", name, NameOf(node.Kind), valid, value.DescribeValue())};
	};
	if (const std::optional<size_t> input = info.FindInput(name); input && info.Inputs[*input].Sort != GraphSort::Pose)
	{
		const GraphSocket& socket = info.Inputs[*input];
		if (socket.Sort == GraphSort::Switch)
			return value.IsBool() ? Result<void>() : wrong("true or false");
		if (socket.Sort == GraphSort::Vec3)
			return FromJson<vec3>(value, name) ? Result<void>() : wrong("three numbers, as in [0, 1.6, 2]");
		if (socket.Sort == GraphSort::Quat)
			return FromJson<quat>(value, name)
					   ? Result<void>()
					   : wrong("three numbers, the degrees around X, Y and Z, as in [0, 90, 0], or four, x, y, z and w "
							   "of a quaternion");
		const bool isNumber = value.IsNumber() && std::isfinite(static_cast<float>(value.AsReal()));
		if (socket.HasLimits() && (!isNumber || value.AsReal() < socket.Min || value.AsReal() > socket.Max))
			return wrong(std::format("a number from {} to {}", socket.Min, socket.Max));
		return isNumber ? Result<void>() : wrong("a number");
	}
	if (const auto choice = std::ranges::find(info.Choices, name, &GraphChoice::Name); choice != info.Choices.end())
	{
		if (!value.IsString() || std::ranges::find(choice->Names, value.AsString()) == choice->Names.end())
			return wrong("one of " + JoinWords(choice->Names, "or"));
		return {};
	}
	if (info.HasCount && name == "Count")
	{
		if (!value.IsInteger() || value.AsInteger() < 1 ||
			value.AsInteger() > static_cast<int64_t>(AnimationGraph::s_MostPoints))
			return wrong(std::format("a whole number from 1 to {}", AnimationGraph::s_MostPoints));
		return {};
	}
	std::vector<std::string> known;
	for (const GraphSocket& socket : info.Inputs)
		if (socket.Sort != GraphSort::Pose)
			known.push_back(socket.Name);
	for (const GraphChoice& choice : info.Choices)
		known.push_back(choice.Name);
	if (info.HasCount)
		known.push_back("Count");
	if (known.empty())
		return Error{std::format("{} has no Values, so no '{}' either", NameOf(node.Kind), name)};
	return Error{std::format(
		"{} has no '{}' to set.{} It has {}", NameOf(node.Kind), name, Suggest(name, known), JoinWords(known))};
}

} // namespace Engine
