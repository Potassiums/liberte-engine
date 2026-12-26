#include "Editor/Commands/AnimationGraphCommands.h"

#include "Editor/Animation/GraphShape.h"
#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Animation/Animation.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Animation/GraphNodes.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <format>
#include <map>
#include <set>

namespace Engine::Editor
{

namespace
{

struct KindsArguments
{
	std::string Kind = "*";
};
void Describe(StructBuilder<KindsArguments>& type)
{
	type.Name("KindsArguments");
	type.Field("Kind", &KindsArguments::Kind, {.Note = "* stands for any text: Blend*"});
}

struct CreateArguments
{
	std::string Path;
	EntityId From;
};
void Describe(StructBuilder<CreateArguments>& type)
{
	type.Name("CreateArguments");
	type.Field("Path", &CreateArguments::Path,
		{.Note = "From the project's folder: Characters/Hero.animationgraph", .IsRequired = true});
	type.Field("From", &CreateArguments::From,
		{.Note = "An entity with an Animator: begins with a state for each of its motions, to go on from there. Null: "
				 "only the Output"});
}

struct ReadArguments
{
	AssetId Graph;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadArguments");
	type.Field("Graph", &ReadArguments::Graph, {.IsRequired = true, .AssetKind = AnimationGraph::s_AssetKind});
}

struct NewState
{
	uint32_t Id = 0;
	uint32_t Machine = 0;
	std::string Name;
	AssetId Clip;
	bool StartsAgain = true;
	vec2 Position{0.0f};
};
void Describe(StructBuilder<NewState>& type)
{
	type.Name("NewState");
	type.Field("Machine", &NewState::Machine, {.Note = "The Id of a StateMachine", .IsRequired = true});
	type.Field("Name", &NewState::Name, {.IsRequired = true});
	type.Field("Id", &NewState::Id, {.Note = "0: a free one"});
	type.Field("Clip", &NewState::Clip,
		{.Note = "Puts a Clip node with this animation into the state and joins it with its Output",
			.AssetKind = Animation::s_AssetKind});
	type.Field("StartsAgain", &NewState::StartsAgain,
		{.Note = "Its clips begin anew when it is entered. Else they go on where they were left"});
	type.Field("Position", &NewState::Position, {.Note = "On the canvas, y downwards", .Unit = "points"});
}

struct AddArguments
{
	AssetId Graph;
	std::vector<GraphNode> Nodes;
	std::vector<GraphWire> Wires;
	std::vector<NewState> States;
	std::vector<GraphTransition> Transitions;
	std::vector<GraphParameter> Parameters;
};
void Describe(StructBuilder<AddArguments>& type)
{
	type.Name("AddArguments");
	type.Field("Graph", &AddArguments::Graph, {.IsRequired = true, .AssetKind = AnimationGraph::s_AssetKind});
	type.Field("Parameters", &AddArguments::Parameters);
	type.Field("Nodes", &AddArguments::Nodes,
		{.Note = "Only Kind is needed. What Values leaves out gets its standard. State says whose nodes it belongs to; "
				 "0: those of the graph itself. An Id that is taken is replaced by a free one"});
	type.Field("States", &AddArguments::States,
		{.Note = "Each gets an Output of its own. The first one of a machine is the one it begins with"});
	type.Field("Transitions", &AddArguments::Transitions);
	type.Field("Wires", &AddArguments::Wires,
		{.Note = "All these may name each other by the Ids they are given here, and what is there already"});
}

struct SetArguments
{
	AssetId Graph;
	Json Parts;
};
void Describe(StructBuilder<SetArguments>& type)
{
	type.Name("SetArguments");
	type.Field("Graph", &SetArguments::Graph, {.IsRequired = true, .AssetKind = AnimationGraph::s_AssetKind});
	type.Field("Parts", &SetArguments::Parts,
		{.Note = "A list of objects, each with the Id of a node, a state or a transition and what is to change of it, "
				 "named as AnimationGraph.Read names it: [{\"Id\": 3, \"Values\": {\"Speed\": 1.2}}, {\"Id\": 9, "
				 "\"Condition\": \"Speed > 2\"}]. What is left out stays, also in Values",
			.IsRequired = true});
}

struct SetParametersArguments
{
	AssetId Graph;
	Json Parameters;
};
void Describe(StructBuilder<SetParametersArguments>& type)
{
	type.Name("SetParametersArguments");
	type.Field("Graph", &SetParametersArguments::Graph, {.IsRequired = true, .AssetKind = AnimationGraph::s_AssetKind});
	type.Field("Parameters", &SetParametersArguments::Parameters,
		{.Note = "A list of objects, each with the Name of a parameter and what is to change of it: [{\"Name\": "
				 "\"Speed\", \"Start\": 1.4, \"Max\": 6}]. NewName renames it. A Vec3 begins "
				 "with StartVec3, as in [0, 1.6, 2], and a Quat with StartQuat, as degrees around X, Y and Z, [0, 90, "
				 "0], or as x, y, z and w",
			.IsRequired = true});
}

struct RemoveArguments
{
	AssetId Graph;
	std::vector<uint32_t> Parts;
	std::vector<std::string> Parameters;
	bool JoinWires = false;
};
void Describe(StructBuilder<RemoveArguments>& type)
{
	type.Name("RemoveArguments");
	type.Field("Graph", &RemoveArguments::Graph, {.IsRequired = true, .AssetKind = AnimationGraph::s_AssetKind});
	type.Field("Parts", &RemoveArguments::Parts, {.Note = "The Ids of nodes, states and transitions"});
	type.Field("Parameters", &RemoveArguments::Parameters, {.Note = "Their names"});
	type.Field("JoinWires", &RemoveArguments::JoinWires,
		{.Note = "The first pose that came into a node goes on to where the node led"});
}

struct ConnectArguments
{
	AssetId Graph;
	std::vector<GraphWire> Wires;
};
void Describe(StructBuilder<ConnectArguments>& type)
{
	type.Name("ConnectArguments");
	type.Field("Graph", &ConnectArguments::Graph, {.IsRequired = true, .AssetKind = AnimationGraph::s_AssetKind});
	type.Field("Wires", &ConnectArguments::Wires, {.IsRequired = true});
}

struct PoseInput
{
	uint32_t Node = 0;
	std::string Input;
};
void Describe(StructBuilder<PoseInput>& type)
{
	type.Name("PoseInput").Note("As in [1, \"Pose\"]").Row();
	type.Field("Node", &PoseInput::Node, {.Note = "Its Id", .IsRequired = true});
	type.Field("Input", &PoseInput::Input, {.IsRequired = true});
}

struct DisconnectArguments
{
	AssetId Graph;
	std::vector<PoseInput> Inputs;
};
void Describe(StructBuilder<DisconnectArguments>& type)
{
	type.Name("DisconnectArguments");
	type.Field("Graph", &DisconnectArguments::Graph, {.IsRequired = true, .AssetKind = AnimationGraph::s_AssetKind});
	type.Field("Inputs", &DisconnectArguments::Inputs, {.Note = "Those that the wires go into", .IsRequired = true});
}

struct ArrangeArguments
{
	AssetId Graph;
	std::vector<uint32_t> Parts;
};
void Describe(StructBuilder<ArrangeArguments>& type)
{
	type.Name("ArrangeArguments");
	type.Field("Graph", &ArrangeArguments::Graph, {.IsRequired = true, .AssetKind = AnimationGraph::s_AssetKind});
	type.Field("Parts", &ArrangeArguments::Parts,
		{.Note = "The Id of a state: its nodes. Of a machine: its states. 0: the nodes of the graph itself. Empty: "
				 "everything"});
}

// ---------------------------------------------------------------------------------------------------------------------

const char* NameOf(GraphSort sort)
{
	return sort == GraphSort::Pose     ? "Pose"
		   : sort == GraphSort::Number ? "Number"
		   : sort == GraphSort::Vec3   ? "Vec3"
		   : sort == GraphSort::Quat   ? "Quat"
									   : "Switch";
}

Json DescribeSocket(const GraphSocket& socket)
{
	Json out = Json::MakeObject({{"Name", socket.Name}, {"Sort", NameOf(socket.Sort)}});
	if (*socket.Note)
		out.Set("Note", socket.Note);
	if (socket.Sort == GraphSort::Number)
		out.Set("Standard", socket.Standard);
	else if (socket.Sort == GraphSort::Switch)
		out.Set("Standard", socket.Standard > 0.5f);
	else if (socket.Sort == GraphSort::Vec3)
		out.Set("Standard", ToJson(vec3(0)));
	else if (socket.Sort == GraphSort::Quat)
		out.Set("Standard", ToJson(quat(1, 0, 0, 0)));
	if (socket.HasLimits())
	{
		out.Set("Min", socket.Min);
		out.Set("Max", socket.Max);
	}
	if (*socket.Unit)
		out.Set("Unit", socket.Unit);
	if (!socket.HasPin)
		out.Set("TakesWire", false);
	return out;
}

Json DescribeKind(const GraphNodeInfo& info)
{
	Json inputs = Json::MakeArray();
	for (const GraphSocket& socket : info.Inputs)
		inputs.Append(DescribeSocket(socket));
	Json out = Json::MakeObject({{"Kind", Engine::NameOf(info.Kind)}, {"Family", TitleOf(info.Family)},
		{"Note", info.Note}, {"Inputs", std::move(inputs)}});
	if (!info.Choices.empty())
	{
		Json choices = Json::MakeObject();
		for (const GraphChoice& choice : info.Choices)
		{
			Json names = Json::MakeArray();
			for (const std::string& name : choice.Names)
				names.Append(name);
			choices.Set(choice.Name, std::move(names));
		}
		out.Set("Choices", std::move(choices));
	}
	if (info.HasPoints)
		out.Set("HasPoints", true);
	if (info.HasCount)
		out.Set("HasCount", true);
	if (info.Gives)
		out.Set("Gives", info.Family != GraphFamily::Value       ? "Pose"
						 : info.Kind == GraphNodeKind::Parameter ? "Number, Switch, Vec3 or Quat"
																 : "Number or Switch");
	return out;
}

Result<Json> ListKinds(const KindsArguments& arguments)
{
	Json kinds = Json::MakeArray(), functions = Json::MakeArray();
	for (size_t i = 0; i < static_cast<size_t>(GraphNodeKind::Count); i++)
		if (const GraphNodeInfo& info = InfoOf(static_cast<GraphNodeKind>(i));
			MatchesPattern(Engine::NameOf(info.Kind), arguments.Kind))
			kinds.Append(DescribeKind(info));
	for (const std::string& function : FormulaFunctions())
		functions.Append(function);
	return Json::MakeObject({{"Kinds", std::move(kinds)}, {"FormulaFunctions", std::move(functions)}});
}

Result<Json> Create(Session& session, const CreateArguments& arguments)
{
	AssetDatabase& assets = session.Assets();
	const AssetImporter* importer = assets.ImporterFor(PathFromUtf8(arguments.Path));
	if (!importer || importer->Kind != AnimationGraph::s_AssetKind)
		return Error{std::format("'{}' has to end in .animationgraph", arguments.Path)};
	AnyValue content(TypeOf<AnimationGraph>());
	if (arguments.From)
	{
		const World& world = session.Scene();
		const Entity entity = world.Find(arguments.From);
		if (entity == Entity::None)
			return Error{std::format("there is no entity with the id {}", arguments.From.ToText())};
		const Animator* animator = world.TryGet<Animator>(entity);
		if (!animator)
			return Error{std::format("\"{}\" has no Animator", world.NameOf(entity))};
		auto& graph = *static_cast<AnimationGraph*>(content.Data());
		graph = AnimationGraphOf(*animator);
		ArrangeAll(graph);
	}
	const Result<AssetId> made = assets.Create(arguments.Path, content);
	if (!made)
		return made.GetError();
	return Json::MakeObject({{"Asset", made->ToText()}});
}

Result<Json> Read(Session& session, const ReadArguments& arguments)
{
	const Result<std::shared_ptr<const AnimationGraph>> graph = session.Assets().Load<AnimationGraph>(arguments.Graph);
	if (!graph)
		return graph.GetError();
	Json out = ToJson(**graph), entities = Json::MakeArray(), problems = Json::MakeArray();
	const World& world = session.Shown();
	world.Each<Animator>(
		[&](Entity entity, const Animator& animator)
		{
			if (animator.Graph == arguments.Graph)
				entities.Append(world.IdOf(entity).ToText());
		});
	for (const GraphProblem& problem : ProblemsOf(**graph))
		problems.Append(Json::MakeObject({{"Id", problem.Id}, {"Message", problem.Message}}));
	out.Set("Entities", std::move(entities));
	out.Set("Problems", std::move(problems));
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------

// Changes a graph, and checks what came of it.
Result<void> ChangeGraph(
	EditContext& edit, AssetId id, const std::function<Result<void>(AnimationGraph& graph)>& change)
{
	return edit.ChangeAsset(id, AnimationGraph::s_AssetKind,
		[&](const Type&, void* content) -> Result<void>
		{
			auto& graph = *static_cast<AnimationGraph*>(content);
			if (const Result<void> good = change(graph); !good)
				return good;
			return CheckAnimationGraph(graph);
		});
}

// `what`: "node", "state" or "transition", or several of them.
template <class... Lists>
Error Unknown(uint32_t id, const char* what, const Lists&... lists)
{
	std::vector<uint32_t> ids;
	(std::ranges::transform(lists, std::back_inserter(ids), [](const auto& one) { return one.Id; }), ...);
	std::ranges::sort(ids);
	std::vector<std::string> known;
	for (const uint32_t one : ids)
		known.push_back(std::to_string(one));
	return Error{known.empty() ? std::format("there is no {} {}, nor any other", what, id)
							   : std::format("there is no {} {}. There are {}", what, id, JoinWords(known))};
}

Error UnknownPart(const AnimationGraph& graph, uint32_t id)
{
	return Unknown(id, "node, state or transition", graph.Nodes, graph.States, graph.Transitions);
}

Result<GraphParameter*> FindParameter(AnimationGraph& graph, const std::string& name)
{
	std::vector<std::string> known;
	for (GraphParameter& parameter : graph.Parameters)
	{
		if (IsSameName(parameter.Name, name))
			return &parameter;
		known.push_back(parameter.Name);
	}
	return Error{std::format("there is no parameter '{}'.{}{}", name, Suggest(name, known),
		known.empty() ? " There are none yet" : " There are " + JoinWords(known))};
}

Result<void> Connect(AnimationGraph& graph, const std::vector<GraphWire>& wires)
{
	for (size_t i = 0; i < wires.size(); i++)
		if (const Result<void> good = graph.Connect(wires[i]); !good)
			return Error{std::format("Wires[{}]: {}", i, good.GetError().Message)};
	return {};
}

// Gives everything that is added an Id that nothing in the graph has, and has the rest follow.
class NewIds
{
public:
	NewIds(const AnimationGraph& graph, const AddArguments& wanted)
		: m_Graph(graph)
	{
		m_Next = graph.FreeId();
		const auto look = [&](const auto& all)
		{
			for (const auto& one : all) // Another one of them may want it.
				m_Next = std::max(m_Next, one.Id + 1);
		};
		look(wanted.Nodes);
		look(wanted.States);
		look(wanted.Transitions);
	}

	Result<uint32_t> Take(uint32_t wanted)
	{
		if (wanted && m_Given.contains(wanted))
			return Error{std::format("two of those that are added have the Id {}", wanted)};
		const bool isFree = wanted && !m_Graph.Find(wanted) && !m_Graph.FindState(wanted) &&
							!m_Graph.FindTransition(wanted) && !m_Taken.contains(wanted);
		const uint32_t id = isFree ? wanted : m_Next++;
		m_Taken.insert(id);
		if (wanted)
			m_Given[wanted] = id;
		return id;
	}
	uint32_t Now(uint32_t id) const
	{
		const auto found = m_Given.find(id);
		return found == m_Given.end() ? id : found->second;
	}

private:
	AnimationGraph m_Graph; // As it was before.
	uint32_t m_Next = 1;
	std::map<uint32_t, uint32_t> m_Given;
	std::set<uint32_t> m_Taken;
};

Result<void> AddParts(AnimationGraph& graph, const AddArguments& arguments, Json& out)
{
	NewIds ids(graph, arguments);
	Json states = Json::MakeArray(), nodes = Json::MakeArray(), transitions = Json::MakeArray();
	std::vector<uint32_t> nodeIds, stateIds;
	for (const NewState& state : arguments.States)
	{
		const Result<uint32_t> id = ids.Take(state.Id);
		if (!id)
			return id.GetError();
		stateIds.push_back(*id);
		states.Append(*id);
	}
	for (const GraphNode& node : arguments.Nodes)
	{
		const Result<uint32_t> id = ids.Take(node.Id);
		if (!id)
			return id.GetError();
		nodeIds.push_back(*id);
		nodes.Append(*id);
	}
	std::ranges::copy(arguments.Parameters, std::back_inserter(graph.Parameters));
	for (size_t i = 0; i < arguments.Nodes.size(); i++)
	{
		const GraphNode& wanted = arguments.Nodes[i];
		GraphNode node = wanted;
		node.Id = nodeIds[i];
		node.State = ids.Now(wanted.State);
		node.First = ids.Now(wanted.First);
		const GraphNode standard = MakeGraphNode(wanted.Kind);
		node.Values = standard.Values;
		if (!wanted.Values.IsObject())
			return Error{"Values has to be an object, as in {\"Speed\": 1.2}"};
		for (const Json::Member& value : wanted.Values.AsObject())
			node.Values.Set(value.Name, value.Value);
		if (node.Points.empty())
			node.Points = standard.Points;
		if (node.Code.empty())
			node.Code = standard.Code;
		if (node.Kind == GraphNodeKind::Output && std::ranges::find(stateIds, node.State) == stateIds.end())
			return Error{"every graph and every state has an Output already, and there cannot be two"};
		graph.Nodes.push_back(std::move(node));
	}
	for (size_t i = 0; i < arguments.States.size(); i++)
	{
		const NewState& wanted = arguments.States[i];
		const GraphState state{stateIds[i], ids.Now(wanted.Machine), wanted.Name, wanted.Position, wanted.StartsAgain};
		graph.States.push_back(state);
		if (GraphNode* machine = graph.Find(state.Machine); machine && !machine->First)
			machine->First = state.Id;
		if (!graph.OutputOf(state.Id))
		{
			GraphNode output = MakeGraphNode(GraphNodeKind::Output, {320, 0});
			output.Id = *ids.Take(0);
			output.State = state.Id;
			graph.Nodes.push_back(output);
		}
		if (!wanted.Clip)
			continue;
		GraphNode clip = MakeGraphNode(GraphNodeKind::Clip, {0, 0});
		clip.Id = *ids.Take(0);
		clip.State = state.Id;
		clip.Clip = wanted.Clip;
		const uint32_t from = clip.Id;
		graph.Nodes.push_back(std::move(clip));
		if (const Result<void> good = graph.Connect({from, graph.OutputOf(state.Id)->Id, "Pose"}); !good)
			return good;
	}
	for (const GraphTransition& wanted : arguments.Transitions)
	{
		const Result<uint32_t> id = ids.Take(wanted.Id);
		if (!id)
			return id.GetError();
		GraphTransition change = wanted;
		change.Id = *id;
		change.Machine = ids.Now(wanted.Machine);
		change.From = ids.Now(wanted.From);
		change.To = ids.Now(wanted.To);
		transitions.Append(*id);
		graph.Transitions.push_back(change);
	}
	std::vector<GraphWire> wires = arguments.Wires;
	for (GraphWire& wire : wires)
	{
		wire.From = ids.Now(wire.From);
		wire.To = ids.Now(wire.To);
	}
	out = Json::MakeObject(
		{{"Nodes", std::move(nodes)}, {"States", std::move(states)}, {"Transitions", std::move(transitions)}});
	return Connect(graph, wires);
}

Result<Json> Add(EditContext& edit, const AddArguments& arguments)
{
	Json out;
	const Result<void> good =
		ChangeGraph(edit, arguments.Graph, [&](AnimationGraph& graph) { return AddParts(graph, arguments, out); });
	if (!good)
		return good.GetError();
	return out;
}

Result<void> SetPart(AnimationGraph& graph, const Json& fields)
{
	const Json* id = fields.IsObject() ? fields.Find("Id") : nullptr;
	const Result<uint32_t> number = id ? FromJson<uint32_t>(*id, "Id") : Result<uint32_t>(Error{"its Id is missing"});
	if (!number)
		return number.GetError();
	Json others = fields;
	others.Remove("Id");
	if (GraphState* state = graph.FindState(*number))
		return SetFields(TypeOf<GraphState>(), state, others, std::format("state {}", *number));
	if (GraphTransition* change = graph.FindTransition(*number))
		return SetFields(TypeOf<GraphTransition>(), change, others, std::format("transition {}", *number));
	GraphNode* node = graph.Find(*number);
	if (!node)
		return UnknownPart(graph, *number);
	if (const Json* kind = fields.Find("Kind"))
	{
		if (*kind != Json(Engine::NameOf(node->Kind)))
			return Error{std::format(
				"node {} is a {} and stays one: add another in its place", *number, Engine::NameOf(node->Kind))};
		others.Remove("Kind");
	}
	if (const Json* values = fields.Find("Values"))
	{
		if (!values->IsObject())
			return Error{std::format("node {}: Values has to be an object, as in {{\"Speed\": 1.2}}", *number)};
		for (const Json::Member& value : values->AsObject())
			node->Values.Set(value.Name, value.Value);
		others.Remove("Values");
	}
	return SetFields(TypeOf<GraphNode>(), node, others, std::format("node {}", *number));
}

Result<Json> Set(EditContext& edit, const SetArguments& arguments)
{
	if (!arguments.Parts.IsArray())
		return Error{"Parts has to be a list, as in [{\"Id\": 3, \"Values\": {\"Speed\": 1.2}}]"};
	return EmptyOr(ChangeGraph(edit, arguments.Graph,
		[&](AnimationGraph& graph) -> Result<void>
		{
			const Json::Array& parts = arguments.Parts.AsArray();
			for (size_t i = 0; i < parts.size(); i++)
				if (const Result<void> good = SetPart(graph, parts[i]); !good)
					return Error{std::format("Parts[{}]: {}", i, good.GetError().Message)};
			return {};
		}));
}

Result<void> SetParameter(AnimationGraph& graph, const Json& fields)
{
	const Json* name = fields.IsObject() ? fields.Find("Name") : nullptr;
	if (!name || !name->IsString())
		return Error{"its Name is missing"};
	const Result<GraphParameter*> parameter = FindParameter(graph, name->AsString());
	if (!parameter)
		return parameter.GetError();
	Json others = fields;
	others.Remove("Name");
	others.Remove("NewName");
	if (const Result<void> good = SetFields(TypeOf<GraphParameter>(), *parameter, others, (*parameter)->Name); !good)
		return good;
	const Json* now = fields.Find("NewName");
	if (!now)
		return {};
	if (!now->IsString())
		return Error{"NewName has to be a text"};
	if (const Result<void> good = CheckFormulaName(now->AsString()); !good)
		return good;
	if (const GraphParameter* other = graph.FindParameter(now->AsString()); other && other != *parameter)
		return Error{std::format("there is a parameter '{}' already", other->Name)};
	graph.RenameParameter((*parameter)->Name, now->AsString());
	return {};
}

Result<Json> SetParameters(EditContext& edit, const SetParametersArguments& arguments)
{
	if (!arguments.Parameters.IsArray())
		return Error{"Parameters has to be a list, as in [{\"Name\": \"Speed\", \"Start\": 1.4}]"};
	return EmptyOr(ChangeGraph(edit, arguments.Graph,
		[&](AnimationGraph& graph) -> Result<void>
		{
			const Json::Array& parameters = arguments.Parameters.AsArray();
			for (size_t i = 0; i < parameters.size(); i++)
				if (const Result<void> good = SetParameter(graph, parameters[i]); !good)
					return Error{std::format("Parameters[{}]: {}", i, good.GetError().Message)};
			return {};
		}));
}

Result<Json> Remove(EditContext& edit, const RemoveArguments& arguments)
{
	return EmptyOr(ChangeGraph(edit, arguments.Graph,
		[&](AnimationGraph& graph) -> Result<void>
		{
			for (const uint32_t id : arguments.Parts)
			{
				const GraphNode* node = graph.Find(id);
				if (!node && !graph.FindState(id) && !graph.FindTransition(id))
					return UnknownPart(graph, id);
				if (node && node->Kind == GraphNodeKind::Output)
					return Error{std::format("node {} is an Output, which has to stay", id)};
			}
			graph.Remove(arguments.Parts, arguments.JoinWires);
			for (const std::string& name : arguments.Parameters)
			{
				const Result<GraphParameter*> parameter = FindParameter(graph, name);
				if (!parameter)
					return parameter.GetError();
				graph.Parameters.erase(graph.Parameters.begin() + (*parameter - graph.Parameters.data()));
			}
			return {};
		}));
}

Result<Json> Disconnect(EditContext& edit, const DisconnectArguments& arguments)
{
	return EmptyOr(ChangeGraph(edit, arguments.Graph,
		[&](AnimationGraph& graph) -> Result<void>
		{
			for (const PoseInput& input : arguments.Inputs)
			{
				if (!graph.Find(input.Node))
					return Unknown(input.Node, "node", graph.Nodes);
				if (!graph.Disconnect(input.Node, input.Input))
					return Error{std::format("no wire goes into '{}' of node {}", input.Input, input.Node)};
			}
			return {};
		}));
}

Result<Json> Arrange(EditContext& edit, const ArrangeArguments& arguments)
{
	return EmptyOr(ChangeGraph(edit, arguments.Graph,
		[&](AnimationGraph& graph) -> Result<void>
		{
			if (arguments.Parts.empty())
				ArrangeAll(graph);
			for (const uint32_t id : arguments.Parts)
			{
				const GraphNode* node = graph.Find(id);
				if (node && node->Kind == GraphNodeKind::StateMachine)
					ArrangeStates(graph, id);
				else if (id == 0 || graph.FindState(id))
					ArrangeNodes(graph, id);
				else
					return Error{std::format("{} is no state, no StateMachine and not 0", id)};
			}
			return {};
		}));
}

} // namespace

void AddAnimationGraphCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<KindsArguments>(
		{"AnimationGraph.Kinds", "Kinds of nodes",
			"The nodes that an animation graph can be made of: their Inputs, with the Standard that counts as long "
			"as no wire comes in, and their Choices, the first of which is the standard. One thing comes out of "
			"each, a pose, a number, a Vec3 or a Quat. With HasPoints the poses that come in are called 1, 2, ... "
			"and the node's Points say where on the line or the plane each is played alone; with HasCount, "
			"Values.Count says how many there are. FormulaFunctions is what conditions and Expressions can use "
			"besides + - * / % ^, == ~= < <= > >=, and, or, not and if ... then ... else ...; angles are in degrees."},
		ListKinds);
	commands.AddAction<CreateArguments>(
		{"AnimationGraph.Create", "New animation graph",
			"Makes a graph, a file of its own, and returns its id as Asset. It is played by every Animator that has "
			"it: Component.Set with {\"Component\": \"Animator\", \"Values\": {\"Graph\": id}}. Its motions do not "
			"count then; a game sets the parameters of the graph instead, in Animator.Parameters."},
		[&](const CreateArguments& arguments) { return Create(session, arguments); });
	commands.AddQuery<ReadArguments>(
		{"AnimationGraph.Read", "Read animation graph",
			"The Nodes, Wires, States, Transitions and Parameters of a graph, the Entities that play it, and the "
			"Problems, each with the Id of what it is about: that part does not work, the rest does. Animator.Read "
			"tells what a character does at the moment."},
		[&](const ReadArguments& arguments) { return Read(session, arguments); });
	commands.AddEdit<AddArguments>(
		{"AnimationGraph.Add", "Add to graph",
			"Puts nodes, states, transitions and parameters into a graph and returns their Ids. As in "
			"{\"Parameters\": [{\"Name\": \"Speed\"}], \"Nodes\": [{\"Id\": 10, \"Kind\": \"StateMachine\"}], "
			"\"States\": [{\"Id\": 20, \"Machine\": 10, \"Name\": \"Stand\", \"Clip\": id}, {\"Id\": 21, "
			"\"Machine\": 10, \"Name\": \"Walk\", \"Clip\": id}], \"Transitions\": [{\"Machine\": 10, \"From\": 20, "
			"\"To\": 21, \"Condition\": \"Speed > 0.1\"}, {\"Machine\": 10, \"From\": 21, \"To\": 20, \"Condition\": "
			"\"Speed <= 0.1\"}], \"Wires\": [[10, 1, \"Pose\"]]}. The Output of a new graph is node 1. "
			"AnimationGraph.Arrange puts all of it where people can read it."},
		Add);
	commands.AddEdit<SetArguments>(
		{"AnimationGraph.Set", "Change graph",
			"Changes nodes, states and transitions: values, clips, names, conditions, where they are."},
		Set);
	commands.AddEdit<SetParametersArguments>(
		{"AnimationGraph.SetParameters", "Change parameters",
			"Changes parameters of a graph: their Start, their limits, their names. One that is renamed is renamed "
			"in every node and condition as well, but not in Animators or a game's code. For a game that is played "
			"there is Play.SetParameter."},
		SetParameters);
	commands.AddEdit<RemoveArguments>(
		{"AnimationGraph.Remove", "Remove from graph",
			"Takes nodes, states, transitions and parameters out of a graph, with their wires and all that is in "
			"them. An Output stays as long as its state."},
		Remove);
	commands.AddEdit<ConnectArguments>(
		{"AnimationGraph.Connect", "Connect nodes",
			"Lays wires, each as [from, to, input]. One that came into the same input before is replaced. None may "
			"lead back to where it comes from, nor from one state's nodes to those of another."},
		[](EditContext& edit, const ConnectArguments& arguments)
		{
			return EmptyOr(ChangeGraph(
				edit, arguments.Graph, [&](AnimationGraph& graph) { return Connect(graph, arguments.Wires); }));
		});
	commands.AddEdit<DisconnectArguments>(
		{"AnimationGraph.Disconnect", "Disconnect inputs", "Takes the wires out of inputs of nodes."}, Disconnect);
	commands.AddEdit<ArrangeArguments>(
		{"AnimationGraph.Arrange", "Arrange graph",
			"Puts nodes in order on the canvas, in columns that lead to the Output from the left, and states by how "
			"far they are from the first one."},
		Arrange);
}

} // namespace Engine::Editor
