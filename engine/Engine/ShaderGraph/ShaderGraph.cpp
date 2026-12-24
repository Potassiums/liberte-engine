#include "Engine/ShaderGraph/ShaderGraph.h"

#include "Engine/Assets/ContentFile.h"
#include "Engine/Assets/Material.h"
#include "Engine/Core/Text.h"
#include "Engine/ShaderGraph/ShaderNodes.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <format>
#include <set>
#include <unordered_map>
#include <utility>

namespace Engine
{

void Describe(EnumBuilder<ShaderNodeKind>& type)
{
	using K = ShaderNodeKind;
	type.Name("ShaderNodeKind");
	for (const auto& [name, kind] : std::initializer_list<std::pair<const char*, K>>{{"Output", K::Output},
			 {"TextureCoordinate", K::TextureCoordinate}, {"VertexColor", K::VertexColor}, {"Geometry", K::Geometry},
			 {"Fresnel", K::Fresnel}, {"Time", K::Time}, {"CameraData", K::CameraData}, {"ObjectInfo", K::ObjectInfo},
			 {"MaterialValues", K::MaterialValues}, {"Value", K::Value}, {"Color", K::Color}, {"Vector", K::Vector},
			 {"ImageTexture", K::ImageTexture}, {"NoiseTexture", K::NoiseTexture},
			 {"VoronoiTexture", K::VoronoiTexture}, {"CheckerTexture", K::CheckerTexture},
			 {"GradientTexture", K::GradientTexture}, {"WaveTexture", K::WaveTexture}, {"Mix", K::Mix},
			 {"HueSaturation", K::HueSaturation}, {"BrightnessContrast", K::BrightnessContrast}, {"Invert", K::Invert},
			 {"Gamma", K::Gamma}, {"ColorRamp", K::ColorRamp}, {"ToGray", K::ToGray}, {"CombineColor", K::CombineColor},
			 {"SeparateColor", K::SeparateColor}, {"NormalMap", K::NormalMap}, {"Bump", K::Bump},
			 {"Mapping", K::Mapping}, {"Scroll", K::Scroll}, {"VectorMath", K::VectorMath},
			 {"CombineXyz", K::CombineXyz}, {"SeparateXyz", K::SeparateXyz}, {"Math", K::Math},
			 {"MapRange", K::MapRange}, {"Clamp", K::Clamp}, {"Expression", K::Expression}})
		type.Value(name, kind);
}

void Describe(StructBuilder<ShaderStop>& type)
{
	type.Name("ShaderStop").Note("As in [0.5, [1, 0, 0, 1]]").Row();
	type.Field("At", &ShaderStop::At, {.Note = "Where along the ramp", .Min = 0, .Max = 1, .IsRequired = true});
	type.Field("Color", &ShaderStop::Color, {.Note = "Linear, with the opacity last", .Min = 0, .IsColor = true});
}

void Describe(StructBuilder<ShaderNode>& type)
{
	type.Name("ShaderNode");
	type.Field("Id", &ShaderNode::Id, {.Note = "By which wires name it. Once in a graph, and never 0"});
	type.Field("Kind", &ShaderNode::Kind, {.IsRequired = true});
	type.Field("Label", &ShaderNode::Label, {.Note = "Another title for it. Empty: that of its kind"});
	type.Field("Position", &ShaderNode::Position, {.Note = "Of its upper left corner on the canvas, Y down"});
	type.Field("Values", &ShaderNode::Values,
		{.Note = "An object: what its inputs are where no wire comes in, what is chosen and which switches are on, as "
				 "in {\"Factor\": 0.3, \"Blend\": \"Multiply\", \"Clamp\": true}"});
	type.Field("Image", &ShaderNode::Image, {.Note = "Of ImageTexture and NormalMap", .AssetKind = "Texture"});
	type.Field("Stops", &ShaderNode::Stops, {.Note = "Of ColorRamp: its colours and where they are"});
	type.Field("Code", &ShaderNode::Code, {.Note = "Of Expression: HLSL"});
	type.Field("OpenGroups", &ShaderNode::OpenGroups, {.Note = "Which parts of it are folded out on the canvas"});
	type.Field("IsFolded", &ShaderNode::IsFolded, {.Note = "Only its title is shown on the canvas"});
	type.Field("IsMuted", &ShaderNode::IsMuted, {.Note = "It does nothing: what comes in goes out again"});
	type.Field("HasPicture", &ShaderNode::HasPicture, {.Note = "The canvas shows under it what comes out of it"});
}

void Describe(StructBuilder<ShaderWire>& type)
{
	type.Name("ShaderWire").Note("As in [2, \"Color\", 1, \"BaseColor\"]: from an output to an input").Row();
	type.Field("From", &ShaderWire::From, {.Note = "The Id of a node", .IsRequired = true});
	type.Field("Output", &ShaderWire::Output, {.IsRequired = true});
	type.Field("To", &ShaderWire::To, {.Note = "The Id of a node", .IsRequired = true});
	type.Field("Input", &ShaderWire::Input, {.IsRequired = true});
}

void Describe(StructBuilder<ShaderGraph>& type)
{
	type.Name("ShaderGraph");
	type.Field("Nodes", &ShaderGraph::Nodes, {.Note = "Exactly one of them is the Output. The last one lies on top"});
	type.Field("Wires", &ShaderGraph::Wires);
	type.Check(CheckShaderGraph);
}

// ---------------------------------------------------------------------------------------------------------------------

ShaderNode MakeShaderNode(ShaderNodeKind kind, vec2 position)
{
	const ShaderNodeInfo& info = InfoOf(kind);
	ShaderNode node;
	node.Kind = kind;
	node.Position = position;
	// All of them, so that another standard in a later version changes nothing that was made before.
	for (const ShaderSocket& socket : info.Inputs)
		if (socket.Field != ShaderSocket::FieldLook::None)
			node.Values.Set(socket.Name, ValueToJson(socket, socket.Standard));
	for (const ShaderChoice& choice : info.Choices)
		node.Values.Set(choice.Name, choice.Names.front());
	for (const ShaderSwitch& one : info.Switches)
		node.Values.Set(one.Name, one.Standard);
	if (info.HasStops)
		node.Stops = {{0, vec4(0, 0, 0, 1)}, {1, vec4(1)}};
	if (info.HasCode)
		node.Code = "a + b * c";
	return node;
}

ShaderGraph::ShaderGraph()
	: Nodes{MakeShaderNode(ShaderNodeKind::Output)}
{
	Nodes[0].Id = 1;
}

ShaderNode* ShaderGraph::Find(uint32_t id)
{
	const auto found = std::ranges::find(Nodes, id, &ShaderNode::Id);
	return found == Nodes.end() ? nullptr : &*found;
}

const ShaderNode& ShaderGraph::Output() const
{
	const auto found = std::ranges::find(Nodes, ShaderNodeKind::Output, &ShaderNode::Kind);
	assert(found != Nodes.end());
	return *found;
}

uint32_t ShaderGraph::FreeId() const
{
	uint32_t highest = 0;
	for (const ShaderNode& node : Nodes)
		highest = std::max(highest, node.Id);
	return highest + 1;
}

const ShaderWire* ShaderGraph::WireInto(uint32_t node, std::string_view input) const
{
	const auto found =
		std::ranges::find_if(Wires, [&](const ShaderWire& wire) { return wire.To == node && wire.Input == input; });
	return found == Wires.end() ? nullptr : &*found;
}

bool ShaderGraph::Leads(uint32_t from, uint32_t to) const
{
	std::vector<uint32_t> open{from};
	std::set<uint32_t> seen;
	while (!open.empty())
	{
		const uint32_t at = open.back();
		open.pop_back();
		if (at == to)
			return true;
		if (!seen.insert(at).second)
			continue;
		for (const ShaderWire& wire : Wires)
			if (wire.From == at)
				open.push_back(wire.To);
	}
	return false;
}

namespace
{

// Everything about a wire but whether it closes a circle.
Result<void> CheckEnds(const ShaderGraph& graph, const ShaderWire& wire)
{
	const ShaderNode *from = graph.Find(wire.From), *to = graph.Find(wire.To);
	if (!from || !to)
		return Error{std::format("there is no node {}", from ? wire.To : wire.From)};
	const auto listed = [](const std::vector<ShaderSocket>& sockets, bool withPins)
	{
		std::vector<std::string> names;
		for (const ShaderSocket& socket : sockets)
			if (!withPins || socket.HasPin)
				names.push_back(socket.Name);
		return names;
	};
	const ShaderNodeInfo &source = InfoOf(from->Kind), &target = InfoOf(to->Kind);
	if (!source.FindOutput(wire.Output))
	{
		const std::vector<std::string> known = listed(source.Outputs, false);
		if (known.empty())
			return Error{std::format("nothing comes out of node {}, a {}", wire.From, NameOf(from->Kind))};
		return Error{std::format("node {}, a {}, has no output '{}'.{} It has {}", wire.From, NameOf(from->Kind),
			wire.Output, Suggest(wire.Output, known), JoinWords(known))};
	}
	const std::optional<size_t> input = target.FindInput(wire.Input);
	if (!input || !target.Inputs[*input].HasPin)
	{
		const std::vector<std::string> known = listed(target.Inputs, true);
		if (known.empty())
			return Error{std::format("no wire can go into node {}, a {}", wire.To, NameOf(to->Kind))};
		return Error{std::format("node {}, a {}, has no input '{}' for a wire.{} It has {}", wire.To, NameOf(to->Kind),
			wire.Input, Suggest(wire.Input, known), JoinWords(known))};
	}
	return {};
}

Error Circle(const ShaderWire& wire)
{
	return Error{std::format("a wire from node {} to node {} would close a circle: {} already leads to {}", wire.From,
		wire.To, wire.To, wire.From)};
}

} // namespace

Result<void> ShaderGraph::Connect(const ShaderWire& wire)
{
	if (const Result<void> good = CheckEnds(*this, wire); !good)
		return good;
	if (Leads(wire.To, wire.From))
		return Circle(wire);
	Disconnect(wire.To, wire.Input);
	Wires.push_back(wire);
	return {};
}

bool ShaderGraph::Disconnect(uint32_t to, std::string_view input)
{
	return std::erase_if(Wires, [&](const ShaderWire& wire) { return wire.To == to && wire.Input == input; }) > 0;
}

void ShaderGraph::Remove(std::span<const uint32_t> ids, bool mend)
{
	for (const uint32_t id : ids)
	{
		const ShaderNode* node = Find(id);
		if (!node || node->Kind == ShaderNodeKind::Output)
			continue;
		if (mend)
		{
			const ShaderNodeInfo& info = InfoOf(node->Kind);
			for (ShaderWire& onward : Wires)
			{
				if (onward.From != id)
					continue;
				const ShaderWire* source = nullptr;
				const std::optional<size_t> output = info.FindOutput(onward.Output);
				if (const std::optional<size_t> instead = InputInstead(*this, *node, *output))
					source = WireInto(id, info.Inputs[*instead].Name);
				// Better a wire of another sort than none, except where a normal is wanted.
				for (size_t i = 0; i < info.Inputs.size() && !source && node->Kind != ShaderNodeKind::NormalMap &&
								   node->Kind != ShaderNodeKind::Bump;
					i++)
					source = WireInto(id, info.Inputs[i].Name);
				if (source)
				{
					onward.Output = source->Output;
					onward.From = source->From;
				}
			}
		}
		std::erase_if(Wires, [&](const ShaderWire& wire) { return wire.From == id || wire.To == id; });
		std::erase_if(Nodes, [&](const ShaderNode& each) { return each.Id == id; });
	}
}

// ---------------------------------------------------------------------------------------------------------------------

Result<void> CheckShaderGraph(const ShaderGraph& graph)
{
	std::set<uint32_t> ids;
	size_t outputs = 0;
	for (const ShaderNode& node : graph.Nodes)
	{
		const ShaderNodeInfo& info = InfoOf(node.Kind);
		const auto about = [&](const std::string& message)
		{ return Error{std::format("node {}: {}", node.Id, message)}; };
		if (node.Id == 0)
			return Error{std::format("a {} has no Id: it has to be a number from 1 on", NameOf(node.Kind))};
		if (!ids.insert(node.Id).second)
			return Error{std::format("there are two nodes with the Id {}", node.Id)};
		outputs += node.Kind == ShaderNodeKind::Output;
		if (!std::isfinite(node.Position.x) || !std::isfinite(node.Position.y))
			return about("its Position is no place");
		if (!node.Values.IsObject())
			return about("Values has to be an object, as in {\"Factor\": 0.3}");
		for (const Json::Member& value : node.Values.AsObject())
			if (const Result<void> good = CheckShaderValue(node, value.Name, value.Value); !good)
				return about(good.GetError().Message);
		if (node.Image && !info.HasImage)
			return about(std::format("a {} takes no Image", NameOf(node.Kind)));
		if (!node.Code.empty() && !info.HasCode)
			return about(std::format("a {} takes no Code", NameOf(node.Kind)));
		if (!node.Stops.empty() && !info.HasStops)
			return about(std::format("a {} takes no Stops", NameOf(node.Kind)));
		if (info.HasStops && (node.Stops.empty() || node.Stops.size() > ShaderGraph::s_MostStops))
			return about(std::format("it has to have from 1 to {} Stops", ShaderGraph::s_MostStops));
		for (const std::string& group : node.OpenGroups)
			if (std::ranges::find(info.Groups, group) == info.Groups.end())
				return about(std::format("a {} has no group '{}'", NameOf(node.Kind), group));
	}
	if (outputs != 1)
		return Error{std::format("there has to be exactly one Output, not {}", outputs)};

	std::set<std::pair<uint32_t, std::string_view>> taken;
	ShaderGraph tried;
	tried.Nodes = graph.Nodes;
	for (const ShaderWire& wire : graph.Wires)
	{
		if (const Result<void> good = CheckEnds(graph, wire); !good)
			return good;
		if (!taken.insert({wire.To, wire.Input}).second)
			return Error{std::format("two wires go into {} of node {}", wire.Input, wire.To)};
		if (tried.Leads(wire.To, wire.From))
			return Circle(wire);
		tried.Wires.push_back(wire);
	}
	return {};
}

ShaderGraph ShaderGraphOf(const Material& material)
{
	ShaderGraph graph;
	const auto add = [&](ShaderNodeKind kind, vec2 position)
	{
		ShaderNode node = MakeShaderNode(kind, position);
		node.Id = graph.FreeId();
		graph.Nodes.push_back(std::move(node));
		return graph.Nodes.back().Id;
	};
	const auto set = [&](uint32_t node, const char* name, const Json& value)
	{ graph.Find(node)->Values.Set(name, value); };
	const auto wire = [&](uint32_t from, const char* output, uint32_t to, const char* input)
	{
		[[maybe_unused]] const Result<void> good = graph.Connect({from, output, to, input});
		assert(good);
	};
	const auto color = [](vec3 value) { return Json::MakeArray({value.x, value.y, value.z}); };
	constexpr uint32_t output = 1;
	constexpr float left = -620, middle = -300;

	const vec3 base(material.Color);
	set(output, "BaseColor", color(base));
	set(output, "Alpha", std::clamp(material.Color.a, 0.0f, 1.0f));
	set(output, "Metallic", material.Metalness);
	set(output, "Roughness", material.Roughness);
	float y = -140;
	const auto image = [&](AssetId id, const char* meaning)
	{
		const uint32_t node = add(ShaderNodeKind::ImageTexture, vec2(left, y));
		graph.Find(node)->Image = id;
		set(node, "Meaning", meaning);
		y += 260;
		return node;
	};
	// What a texture gives times a number, without a node where the number is 1.
	const auto times = [&](uint32_t from, const char* socket, float factor, const char* input, float at)
	{
		if (factor == 1)
			return wire(from, socket, output, input);
		const uint32_t math = add(ShaderNodeKind::Math, vec2(middle, at));
		set(math, "Operation", "Multiply");
		set(math, "B", factor);
		wire(from, socket, math, "A");
		wire(math, "Value", output, input);
	};
	const auto tinted = [&](uint32_t from, vec3 tint, const char* input, float at)
	{
		if (tint == vec3(1))
			return wire(from, "Color", output, input);
		const uint32_t mix = add(ShaderNodeKind::Mix, vec2(middle, at));
		set(mix, "Blend", "Multiply");
		set(mix, "Factor", 1);
		set(mix, "B", color(tint));
		wire(from, "Color", mix, "A");
		wire(mix, "Color", output, input);
	};
	if (material.ColorTexture)
	{
		const uint32_t picture = image(material.ColorTexture, "Color");
		tinted(picture, base, "BaseColor", -140);
		if (material.Mode != MaterialMode::Opaque)
			times(picture, "Alpha", material.Color.a, "Alpha", 60);
	}
	if (material.MetalRoughTexture)
	{
		const uint32_t parts = add(ShaderNodeKind::SeparateColor, vec2(left + 210, y));
		wire(image(material.MetalRoughTexture, "Data"), "Color", parts, "Color");
		times(parts, "Blue", material.Metalness, "Metallic", y - 260);
		times(parts, "Green", material.Roughness, "Roughness", y - 110);
	}
	if (material.NormalTexture)
	{
		const uint32_t normal = add(ShaderNodeKind::NormalMap, vec2(left, y));
		graph.Find(normal)->Image = material.NormalTexture;
		set(normal, "Strength", std::clamp(material.NormalStrength, 0.0f, 10.0f));
		wire(normal, "Normal", output, "Normal");
		graph.Find(output)->OpenGroups.push_back("Normal and Occlusion");
		y += 260;
	}
	if (material.OcclusionTexture)
	{
		const uint32_t parts = add(ShaderNodeKind::SeparateColor, vec2(left + 210, y));
		const uint32_t picture = image(material.OcclusionTexture, "Data");
		wire(picture, "Color", parts, "Color");
		if (material.OcclusionOnSecondUv)
			wire(add(ShaderNodeKind::TextureCoordinate, vec2(left - 220, y - 260)), "SecondUV", picture, "Vector");
		if (material.OcclusionStrength == 1)
			wire(parts, "Red", output, "AmbientOcclusion");
		else
		{
			const uint32_t range = add(ShaderNodeKind::MapRange, vec2(middle, y - 260));
			set(range, "ToMin", 1 - material.OcclusionStrength);
			wire(parts, "Red", range, "Value");
			wire(range, "Value", output, "AmbientOcclusion");
		}
		if (graph.Output().OpenGroups.empty())
			graph.Find(output)->OpenGroups.push_back("Normal and Occlusion");
	}
	const float strongest = std::max({material.Emission.x, material.Emission.y, material.Emission.z});
	if (strongest > 0 && material.EmissionStrength > 0)
	{
		// The colour as a colour and all that is brighter in the strength.
		const float brighter = std::max(strongest, 1.0f);
		set(output, "EmissionColor", color(material.Emission / brighter));
		set(output, "EmissionStrength", std::min(material.EmissionStrength * brighter, 1000.0f));
		if (material.EmissionTexture)
			tinted(image(material.EmissionTexture, "Color"), material.Emission / brighter, "EmissionColor", y - 260);
		graph.Find(output)->OpenGroups.push_back("Emission");
	}
	assert(CheckShaderGraph(graph));
	return graph;
}

// ---------------------------------------------------------------------------------------------------------------------

namespace
{

Result<ShaderGraph> LoadGraph(const std::filesystem::path& path)
{
	ShaderGraph graph;
	if (const Result<void> good = LoadContentFile(path, ShaderGraph::s_AssetKind, TypeOf<ShaderGraph>(), &graph); !good)
		return good.GetError();
	return graph;
}

class ShaderGraphFile : public AssetFile
{
public:
	explicit ShaderGraphFile(std::filesystem::path path)
		: m_Path(std::move(path))
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		Result<ShaderGraph> graph = LoadGraph(m_Path);
		if (!graph)
			return graph.GetError();
		return std::shared_ptr<const void>(std::make_shared<ShaderGraph>(graph.Take()));
	}

private:
	std::filesystem::path m_Path;
};

} // namespace

AssetImporter MakeShaderGraphImporter()
{
	return {.Kind = ShaderGraph::s_AssetKind,
		.Extensions = {".shader"},
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<ShaderGraphFile>(source.Path)); },
		.Content = &TypeOf<ShaderGraph>(),
		.ReadContent = [](const std::filesystem::path& path, void* content) -> Result<void>
		{
			Result<ShaderGraph> graph = LoadGraph(path);
			if (!graph)
				return graph.GetError();
			*static_cast<ShaderGraph*>(content) = graph.Take();
			return {};
		},
		.WriteContent = [](const std::filesystem::path& path, const void* content)
		{ return SaveContentFile(path, ShaderGraph::s_AssetKind, TypeOf<ShaderGraph>(), content); }};
}

} // namespace Engine
