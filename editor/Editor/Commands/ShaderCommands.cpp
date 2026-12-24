#include "Editor/Commands/ShaderCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Editor/ShaderGraph/NodeShape.h"
#include "Engine/Assets/Material.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Text.h"
#include "Engine/ShaderGraph/ShaderNodes.h"
#include "Engine/ShaderGraph/ShaderWriter.h"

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
	type.Field("Kind", &KindsArguments::Kind, {.Note = "* stands for any text: *Texture"});
}

struct CreateArguments
{
	std::string Path;
	AssetId From;
};
void Describe(StructBuilder<CreateArguments>& type)
{
	type.Name("CreateArguments");
	type.Field("Path", &CreateArguments::Path,
		{.Note = "From the project's folder: Materials/Rust.shader", .IsRequired = true});
	type.Field("From", &CreateArguments::From,
		{.Note = "A Material: begins with nodes that look like it, to go on from there. Null: only the Output",
			.AssetKind = Material::s_AssetKind});
}

struct ReadArguments
{
	AssetId Shader;
	bool WithCode = false;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadArguments");
	type.Field("Shader", &ReadArguments::Shader, {.IsRequired = true, .AssetKind = ShaderGraph::s_AssetKind});
	type.Field("WithCode", &ReadArguments::WithCode, {.Note = "Also the HLSL that is made of the nodes"});
}

struct AddArguments
{
	AssetId Shader;
	std::vector<ShaderNode> Nodes;
	std::vector<ShaderWire> Wires;
};
void Describe(StructBuilder<AddArguments>& type)
{
	type.Name("AddArguments");
	type.Field("Shader", &AddArguments::Shader, {.IsRequired = true, .AssetKind = ShaderGraph::s_AssetKind});
	type.Field("Nodes", &AddArguments::Nodes,
		{.Note = "Only Kind is needed. What Values leaves out gets its standard. An Id that is taken is replaced by a "
				 "free one",
			.IsRequired = true});
	type.Field("Wires", &AddArguments::Wires,
		{.Note = "Among them, by the Ids they are given here, and to nodes that are there already"});
}

struct SetArguments
{
	AssetId Shader;
	Json Nodes;
};
void Describe(StructBuilder<SetArguments>& type)
{
	type.Name("SetArguments");
	type.Field("Shader", &SetArguments::Shader, {.IsRequired = true, .AssetKind = ShaderGraph::s_AssetKind});
	type.Field("Nodes", &SetArguments::Nodes,
		{.Note =
				"A list of objects, each with the Id of a node and what is to change of it, named as Shader.Read names "
				"it: [{\"Id\": 3, \"Values\": {\"Factor\": 0.3}, \"IsMuted\": false}]. What is left out stays, also "
				"in Values",
			.IsRequired = true});
}

struct RemoveArguments
{
	AssetId Shader;
	std::vector<uint32_t> Nodes;
	bool JoinWires = false;
};
void Describe(StructBuilder<RemoveArguments>& type)
{
	type.Name("RemoveArguments");
	type.Field("Shader", &RemoveArguments::Shader, {.IsRequired = true, .AssetKind = ShaderGraph::s_AssetKind});
	type.Field("Nodes", &RemoveArguments::Nodes, {.Note = "Their Ids", .IsRequired = true});
	type.Field("JoinWires", &RemoveArguments::JoinWires, {.Note = "What came into them goes on to where they led"});
}

struct ConnectArguments
{
	AssetId Shader;
	std::vector<ShaderWire> Wires;
};
void Describe(StructBuilder<ConnectArguments>& type)
{
	type.Name("ConnectArguments");
	type.Field("Shader", &ConnectArguments::Shader, {.IsRequired = true, .AssetKind = ShaderGraph::s_AssetKind});
	type.Field("Wires", &ConnectArguments::Wires, {.IsRequired = true});
}

struct InputName
{
	uint32_t Node = 0;
	std::string Input;
};
void Describe(StructBuilder<InputName>& type)
{
	type.Name("InputName").Note("As in [1, \"BaseColor\"]").Row();
	type.Field("Node", &InputName::Node, {.Note = "Its Id", .IsRequired = true});
	type.Field("Input", &InputName::Input, {.IsRequired = true});
}

struct DisconnectArguments
{
	AssetId Shader;
	std::vector<InputName> Inputs;
};
void Describe(StructBuilder<DisconnectArguments>& type)
{
	type.Name("DisconnectArguments");
	type.Field("Shader", &DisconnectArguments::Shader, {.IsRequired = true, .AssetKind = ShaderGraph::s_AssetKind});
	type.Field("Inputs", &DisconnectArguments::Inputs, {.Note = "Those that the wires go into", .IsRequired = true});
}

struct ArrangeArguments
{
	AssetId Shader;
	std::vector<uint32_t> Nodes;
};
void Describe(StructBuilder<ArrangeArguments>& type)
{
	type.Name("ArrangeArguments");
	type.Field("Shader", &ArrangeArguments::Shader, {.IsRequired = true, .AssetKind = ShaderGraph::s_AssetKind});
	type.Field("Nodes", &ArrangeArguments::Nodes, {.Note = "Only these, by their Ids. Empty: all"});
}

// ---------------------------------------------------------------------------------------------------------------------

const char* NameOf(ShaderSort sort)
{
	return sort == ShaderSort::Value ? "Value" : sort == ShaderSort::Vector ? "Vector" : "Color";
}

Json DescribeSocket(const ShaderSocket& socket, bool isInput)
{
	Json out = Json::MakeObject({{"Name", socket.Name}, {"Sort", NameOf(socket.Sort)}});
	if (*socket.Note)
		out.Set("Note", socket.Note);
	if (!isInput)
		return out;
	if (socket.Field != ShaderSocket::FieldLook::None)
		out.Set("Standard", ValueToJson(socket, socket.Standard));
	else if (socket.Otherwise == ShaderSocket::Source::Uv)
		out.Set("WithoutWire", "The mesh's UV");
	else if (socket.Otherwise == ShaderSocket::Source::Surface)
		out.Set("WithoutWire", "The mesh's normal");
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

Json ToList(const std::vector<std::string>& texts)
{
	Json out = Json::MakeArray();
	for (const std::string& text : texts)
		out.Append(text);
	return out;
}

Json DescribeKind(const ShaderNodeInfo& info)
{
	Json inputs = Json::MakeArray(), outputs = Json::MakeArray();
	for (const ShaderSocket& socket : info.Inputs)
		inputs.Append(DescribeSocket(socket, true));
	for (const ShaderSocket& socket : info.Outputs)
		outputs.Append(DescribeSocket(socket, false));
	Json out = Json::MakeObject({{"Kind", Engine::NameOf(info.Kind)}, {"Family", TitleOf(info.Family)},
		{"Note", info.Note}, {"Inputs", std::move(inputs)}, {"Outputs", std::move(outputs)}});
	if (!info.Choices.empty())
	{
		Json choices = Json::MakeObject();
		for (const ShaderChoice& choice : info.Choices)
			choices.Set(choice.Name, ToList(choice.Names));
		out.Set("Choices", std::move(choices));
	}
	if (!info.Switches.empty())
	{
		Json switches = Json::MakeObject();
		for (const ShaderSwitch& one : info.Switches)
			switches.Set(one.Name, one.Standard);
		out.Set("Switches", std::move(switches));
	}
	if (info.HasImage)
		out.Set("HasImage", true);
	if (info.HasStops)
		out.Set("HasStops", true);
	if (info.HasCode)
		out.Set("HasCode", true);
	return out;
}

Result<Json> ListKinds(const KindsArguments& arguments)
{
	Json kinds = Json::MakeArray();
	for (size_t i = 0; i < static_cast<size_t>(ShaderNodeKind::Count); i++)
		if (const ShaderNodeInfo& info = InfoOf(static_cast<ShaderNodeKind>(i));
			MatchesPattern(Engine::NameOf(info.Kind), arguments.Kind))
			kinds.Append(DescribeKind(info));
	return Json::MakeObject({{"Kinds", std::move(kinds)}});
}

Result<Json> Create(Session& session, const CreateArguments& arguments)
{
	AssetDatabase& assets = session.Assets();
	const AssetImporter* importer = assets.ImporterFor(PathFromUtf8(arguments.Path));
	if (!importer || importer->Kind != ShaderGraph::s_AssetKind)
		return Error{std::format("'{}' has to end in .shader", arguments.Path)};
	AnyValue content(TypeOf<ShaderGraph>());
	if (arguments.From)
	{
		const Result<std::shared_ptr<const Material>> from = assets.Load<Material>(arguments.From);
		if (!from)
			return from.GetError();
		*static_cast<ShaderGraph*>(content.Data()) = ShaderGraphOf(**from);
		ArrangeNodes(*static_cast<ShaderGraph*>(content.Data()));
	}
	const Result<AssetId> made = assets.Create(arguments.Path, content);
	if (!made)
		return made.GetError();
	return Json::MakeObject({{"Asset", made->ToText()}});
}

Json DescribeProblem(const ShaderProblem& problem)
{
	Json out = Json::MakeObject({{"Message", problem.Message}});
	if (problem.Node)
		out.Set("Node", problem.Node);
	if (problem.Line)
		out.Set("Line", problem.Line);
	return out;
}

Result<Json> Read(Session& session, const ReadArguments& arguments)
{
	AssetDatabase& assets = session.Assets();
	const Result<std::shared_ptr<const ShaderGraph>> graph = assets.Load<ShaderGraph>(arguments.Shader);
	if (!graph)
		return graph.GetError();
	Json out = ToJson(**graph);
	Json materials = Json::MakeArray();
	for (const AssetEntry* entry : assets.All())
		if (entry->Kind == Material::s_AssetKind)
			if (const Result<std::shared_ptr<const Material>> material = assets.Load<Material>(entry->Id);
				material && (*material)->Shader == arguments.Shader)
				materials.Append(entry->Id.ToText());
	assets.CloseFiles();
	out.Set("Materials", std::move(materials));

	session.Shaders().Finish();
	const ShaderMaker::Report report = session.Shaders().Of(arguments.Shader);
	out.Set("Works", report.Is == CompiledShaders::State::Ready);
	Json problems = Json::MakeArray();
	for (const ShaderProblem& problem : report.Problems)
		problems.Append(DescribeProblem(problem));
	out.Set("Problems", std::move(problems));
	if (arguments.WithCode)
		out.Set("Code", WriteShader(**graph).Code);
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------

// Changes a graph, and checks what came of it.
Result<void> ChangeGraph(
	EditContext& edit, AssetId shader, const std::function<Result<void>(ShaderGraph& graph)>& change)
{
	return edit.ChangeAsset(shader, ShaderGraph::s_AssetKind,
		[&](const Type&, void* content) -> Result<void>
		{
			auto& graph = *static_cast<ShaderGraph*>(content);
			if (const Result<void> good = change(graph); !good)
				return good;
			return CheckShaderGraph(graph);
		});
}

Result<ShaderNode*> FindNode(ShaderGraph& graph, uint32_t id)
{
	if (ShaderNode* node = graph.Find(id))
		return node;
	std::vector<std::string> known;
	for (const ShaderNode& node : graph.Nodes)
		known.push_back(std::to_string(node.Id));
	return Error{std::format("there is no node {}. There are {}", id, JoinWords(known))};
}

Result<void> Connect(ShaderGraph& graph, const std::vector<ShaderWire>& wires)
{
	for (size_t i = 0; i < wires.size(); i++)
		if (const Result<void> good = graph.Connect(wires[i]); !good)
			return Error{std::format("Wires[{}]: {}", i, good.GetError().Message)};
	return {};
}

Result<Json> Add(EditContext& edit, const AddArguments& arguments)
{
	Json ids = Json::MakeArray();
	const Result<void> good = ChangeGraph(edit, arguments.Shader,
		[&](ShaderGraph& graph) -> Result<void>
		{
			std::map<uint32_t, uint32_t> given; // The Ids as they are now.
			for (const ShaderNode& wanted : arguments.Nodes)
			{
				if (wanted.Kind == ShaderNodeKind::Output)
					return Error{"there is an Output already, and there cannot be two"};
				if (wanted.Id && given.contains(wanted.Id))
					return Error{std::format("two of the Nodes have the Id {}", wanted.Id)};
				ShaderNode node = wanted;
				node.Values = MakeShaderNode(wanted.Kind).Values;
				if (!wanted.Values.IsObject())
					return Error{"Values has to be an object, as in {\"Factor\": 0.3}"};
				for (const Json::Member& value : wanted.Values.AsObject())
					node.Values.Set(value.Name, value.Value);
				if (node.Stops.empty())
					node.Stops = MakeShaderNode(wanted.Kind).Stops;
				if (node.Code.empty())
					node.Code = MakeShaderNode(wanted.Kind).Code;
				if (!node.Id || graph.Find(node.Id))
				{
					node.Id = graph.FreeId();
					for (const ShaderNode& other : arguments.Nodes) // Another one of them may want it.
						node.Id = std::max(node.Id, other.Id + 1);
				}
				if (wanted.Id)
					given[wanted.Id] = node.Id;
				ids.Append(node.Id);
				graph.Nodes.push_back(std::move(node));
			}
			std::vector<ShaderWire> wires = arguments.Wires;
			for (ShaderWire& wire : wires)
			{
				if (const auto from = given.find(wire.From); from != given.end())
					wire.From = from->second;
				if (const auto to = given.find(wire.To); to != given.end())
					wire.To = to->second;
			}
			return Connect(graph, wires);
		});
	if (!good)
		return good.GetError();
	return Json::MakeObject({{"Nodes", std::move(ids)}});
}

Result<void> SetNode(ShaderGraph& graph, const Json& fields)
{
	const Json* id = fields.IsObject() ? fields.Find("Id") : nullptr;
	const Result<uint32_t> number = id ? FromJson<uint32_t>(*id, "Id") : Result<uint32_t>(Error{"its Id is missing"});
	if (!number)
		return number.GetError();
	const Result<ShaderNode*> node = FindNode(graph, *number);
	if (!node)
		return node.GetError();
	Json others = fields;
	others.Remove("Id");
	if (const Json* kind = fields.Find("Kind"))
	{
		if (*kind != Json(Engine::NameOf((*node)->Kind)))
			return Error{std::format(
				"node {} is a {} and stays one: add another in its place", *number, Engine::NameOf((*node)->Kind))};
		others.Remove("Kind");
	}
	if (const Json* values = fields.Find("Values"))
	{
		if (!values->IsObject())
			return Error{std::format("node {}: Values has to be an object, as in {{\"Factor\": 0.3}}", *number)};
		for (const Json::Member& value : values->AsObject())
			(*node)->Values.Set(value.Name, value.Value);
		others.Remove("Values");
	}
	return SetFields(TypeOf<ShaderNode>(), *node, others, std::format("node {}", *number));
}

Result<Json> Set(EditContext& edit, const SetArguments& arguments)
{
	if (!arguments.Nodes.IsArray())
		return Error{"Nodes has to be a list, as in [{\"Id\": 3, \"Values\": {\"Factor\": 0.3}}]"};
	return EmptyOr(ChangeGraph(edit, arguments.Shader,
		[&](ShaderGraph& graph) -> Result<void>
		{
			const Json::Array& nodes = arguments.Nodes.AsArray();
			for (size_t i = 0; i < nodes.size(); i++)
				if (const Result<void> good = SetNode(graph, nodes[i]); !good)
					return Error{std::format("Nodes[{}]: {}", i, good.GetError().Message)};
			return {};
		}));
}

Result<Json> Remove(EditContext& edit, const RemoveArguments& arguments)
{
	return EmptyOr(ChangeGraph(edit, arguments.Shader,
		[&](ShaderGraph& graph) -> Result<void>
		{
			for (const uint32_t id : arguments.Nodes)
			{
				const Result<ShaderNode*> node = FindNode(graph, id);
				if (!node)
					return node.GetError();
				if ((*node)->Kind == ShaderNodeKind::Output)
					return Error{std::format("node {} is the Output, which has to stay", id)};
			}
			graph.Remove(arguments.Nodes, arguments.JoinWires);
			return {};
		}));
}

Result<Json> Disconnect(EditContext& edit, const DisconnectArguments& arguments)
{
	return EmptyOr(ChangeGraph(edit, arguments.Shader,
		[&](ShaderGraph& graph) -> Result<void>
		{
			for (const InputName& input : arguments.Inputs)
			{
				if (const Result<ShaderNode*> node = FindNode(graph, input.Node); !node)
					return node.GetError();
				if (!graph.Disconnect(input.Node, input.Input))
					return Error{std::format("no wire goes into '{}' of node {}", input.Input, input.Node)};
			}
			return {};
		}));
}

Result<Json> Arrange(EditContext& edit, const ArrangeArguments& arguments)
{
	return EmptyOr(ChangeGraph(edit, arguments.Shader,
		[&](ShaderGraph& graph) -> Result<void>
		{
			std::set<uint32_t> ids;
			for (const uint32_t id : arguments.Nodes)
			{
				if (const Result<ShaderNode*> node = FindNode(graph, id); !node)
					return node.GetError();
				ids.insert(id);
			}
			ArrangeNodes(graph, std::vector(ids.begin(), ids.end()));
			return {};
		}));
}

} // namespace

void AddShaderCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<KindsArguments>(
		{"Shader.Kinds", "Kinds of nodes",
			"The nodes that a shader can be made of: their Inputs, with what each is as long as no wire comes in, "
			"their "
			"Outputs, their Choices, the first of which is the standard, and their Switches. A wire may join any two "
			"Sorts: a Value becomes a grey, and a Color becomes its brightness. Colours are linear."},
		ListKinds);
	commands.AddAction<CreateArguments>(
		{"Shader.Create", "New shader",
			"Makes a shader out of nodes, a file of its own, and returns its id as Asset. It decides nothing until a "
			"material has it: Asset.Set with {\"Shader\": id}. Then the nodes say how things with that material look, "
			"and only Mode, CutoutLevel, IsTwoSided, IsUnlit, Tiling, Offset and Turn still count in the material "
			"itself. Several materials may share one: the MaterialValues node gives it what each of them says."},
		[&](const CreateArguments& arguments) { return Create(session, arguments); });
	commands.AddQuery<ReadArguments>(
		{"Shader.Read", "Read shader",
			"The Nodes and Wires of a shader, the Materials that have it, whether it Works, and else the Problems, "
			"with "
			"the Id of the Node each comes from. It waits until the shader has been compiled. What does not lead to "
			"the Output is left out of the shader. Render.Screenshot shows how it looks."},
		[&](const ReadArguments& arguments) { return Read(session, arguments); });
	commands.AddEdit<AddArguments>(
		{"Shader.Add", "Add nodes",
			"Puts nodes into a shader, with wires, and returns their Ids as Nodes. As in {\"Nodes\": [{\"Id\": 10, "
			"\"Kind\": \"NoiseTexture\", \"Values\": {\"Scale\": 8}}, {\"Id\": 11, \"Kind\": \"ColorRamp\"}], "
			"\"Wires\": [[10, \"Factor\", 11, \"Factor\"], [11, \"Color\", 1, \"BaseColor\"]]}. The Output of a new "
			"shader is node 1. Shader.Arrange puts them where people can read them."},
		Add);
	commands.AddEdit<SetArguments>(
		{"Shader.Set", "Change nodes",
			"Changes what is set in nodes, their names or where they are. Numbers, colours and textures show at once, "
			"without compiling."},
		Set);
	commands.AddEdit<RemoveArguments>(
		{"Shader.Remove", "Remove nodes", "Takes nodes out of a shader, with their wires. The Output has to stay."},
		Remove);
	commands.AddEdit<ConnectArguments>(
		{"Shader.Connect", "Connect nodes",
			"Lays wires from outputs to inputs. One that came into the same input before is replaced. None may lead "
			"back to where it comes from."},
		[](EditContext& edit, const ConnectArguments& arguments)
		{
			return EmptyOr(ChangeGraph(
				edit, arguments.Shader, [&](ShaderGraph& graph) { return Connect(graph, arguments.Wires); }));
		});
	commands.AddEdit<DisconnectArguments>(
		{"Shader.Disconnect", "Disconnect inputs", "Takes the wires out of inputs of nodes."}, Disconnect);
	commands.AddEdit<ArrangeArguments>(
		{"Shader.Arrange", "Arrange nodes",
			"Puts nodes in order on the canvas, in columns that lead to the Output from the left."},
		Arrange);
}

} // namespace Engine::Editor
