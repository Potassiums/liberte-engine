#include "Engine/ShaderGraph/ShaderWriter.h"

#include "Engine/Core/Hash.h"
#include "Engine/ShaderGraph/ShaderNodes.h"

#include <algorithm>
#include <cassert>
#include <cctype>
#include <format>
#include <map>
#include <set>

namespace Engine
{

namespace
{

// "Base Colour": baseColour. As it can stand in the code.
std::string InCode(std::string_view name)
{
	std::string out(name);
	out[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[0])));
	return out;
}

const char* TypeIn(ShaderSort sort)
{
	return sort == ShaderSort::Value ? "float" : "float3";
}

std::string Turned(const std::string& what, ShaderSort from, ShaderSort to)
{
	if (from == to || (from != ShaderSort::Value && to != ShaderSort::Value))
		return what;
	if (from == ShaderSort::Value)
		return std::format("({}).xxx", what);
	return std::format("{}({})", from == ShaderSort::Color ? "Luminance" : "MeanOf", what);
}

class Writer
{
public:
	explicit Writer(const ShaderGraph& graph)
		: m_Graph(graph)
	{
	}

	WrittenShader Write(ShownOutput shown)
	{
		m_Shown = shown;
		const ShaderNode* only = shown.Node ? m_Graph.Find(shown.Node) : nullptr;
		if (only && shown.Output < InfoOf(only->Kind).Outputs.size())
		{
			Visit(*only);
			const ShaderSort sort = InfoOf(only->Kind).Outputs[shown.Output].Sort;
			Line(*only,
				std::format("surface.Color = {};", Turned(OutputName(*only, shown.Output), sort, ShaderSort::Color)));
			Line(*only, "surface.Opacity = 1;");
		}
		else
			WriteOutput(m_Graph.Output());

		const auto put = [&](const std::string& text, uint32_t node)
		{
			m_Out.Code += text;
			m_Out.NodeOfLine.insert(m_Out.NodeOfLine.end(), static_cast<size_t>(std::ranges::count(text, '\n')), node);
		};
		for (const auto& [node, text] : m_Functions)
			put(text, node);
		put("void FillSurface(ShaderPoint at, inout Surface surface)\n{\n", 0);
		for (const auto& [node, text] : m_Body)
			put(text, node);
		put("}\n", 0);
		m_Out.Key = HashText(m_Out.Code);
		return std::move(m_Out);
	}

private:
	void Line(const ShaderNode& node, const std::string& text) { m_Body.push_back({node.Id, "\t" + text + "\n"}); }

	// By the kind and not by the user's name for the node, which changes no shader.
	static std::string NameIn(const ShaderNode& node)
	{
		return std::format("{}{}", InCode(NameOf(node.Kind)), node.Id);
	}
	static std::string OutputName(const ShaderNode& node, size_t output)
	{
		const std::vector<ShaderSocket>& outputs = InfoOf(node.Kind).Outputs;
		return outputs.size() == 1 ? NameIn(node) : NameIn(node) + "_" + outputs[output].Name;
	}

	// The number of a place in the buffer.
	size_t Place(const ShaderFill& fill)
	{
		const auto found = std::ranges::find(m_Out.Fills, fill);
		if (found != m_Out.Fills.end())
			return static_cast<size_t>(found - m_Out.Fills.begin());
		m_Out.Fills.push_back(fill);
		return m_Out.Fills.size() - 1;
	}

	std::string InputAs(const ShaderNode& node, size_t input, ShaderSort as)
	{
		const ShaderSocket& socket = InfoOf(node.Kind).Inputs[input];
		if (const ShaderWire* wire = m_Graph.WireInto(node.Id, socket.Name))
		{
			const ShaderNode& from = *m_Graph.Find(wire->From);
			const size_t output = *InfoOf(from.Kind).FindOutput(wire->Output);
			return Turned(OutputName(from, output), InfoOf(from.Kind).Outputs[output].Sort, as);
		}
		if (socket.Field == ShaderSocket::FieldLook::None)
			return Turned(socket.Otherwise == ShaderSocket::Source::Uv        ? "float3(at.Uv, 0)"
						  : socket.Otherwise == ShaderSocket::Source::Surface ? "at.Normal"
																			  : "float3(0, 0, 0)",
				socket.Sort, as);
		const std::string name = NameIn(node) + "_" + InCode(socket.Name);
		const ShaderFill fill{ShaderFill::What::Input, node.Id, static_cast<uint32_t>(input)};
		if (std::ranges::find(m_Out.Fills, fill) == m_Out.Fills.end())
			Line(node, std::format("const {} {} = ValueAt(at, {}).{};", TypeIn(socket.Sort), name, Place(fill),
						   socket.Sort == ShaderSort::Value ? "x" : "xyz"));
		return Turned(name, socket.Sort, as);
	}
	std::string Input(const ShaderNode& node, size_t input)
	{
		return InputAs(node, input, InfoOf(node.Kind).Inputs[input].Sort);
	}

	std::string ImageOf(const ShaderNode& node, TextureUse use)
	{
		return std::format("ImageAt(at, {})", Place({ShaderFill::What::Image, node.Id, 0, use}));
	}

	void Visit(const ShaderNode& node)
	{
		if (!m_Done.insert(node.Id).second)
			return;
		const ShaderNodeInfo& info = InfoOf(node.Kind);
		for (size_t i = 0; i < info.Inputs.size(); i++)
			if (const ShaderWire* wire = m_Graph.WireInto(node.Id, info.Inputs[i].Name); wire && UsesInput(node, i))
				Visit(*m_Graph.Find(wire->From));
		if (node.Kind == ShaderNodeKind::Output)
			return;
		if (node.IsMuted)
			PassOn(node);
		else
			Emit(node);
	}

	void PassOn(const ShaderNode& node)
	{
		const ShaderNodeInfo& info = InfoOf(node.Kind);
		for (size_t i = 0; i < info.Outputs.size(); i++)
		{
			const std::optional<size_t> instead = InputInstead(m_Graph, node, i);
			const std::string value = instead                                  ? Input(node, *instead)
									  : node.Kind == ShaderNodeKind::NormalMap ? "at.Normal"
																			   : "0";
			Line(node,
				std::format("const {} {} = {}; // Muted", TypeIn(info.Outputs[i].Sort), OutputName(node, i), value));
		}
	}

	void WriteOutput(const ShaderNode& node)
	{
		Visit(node);
		const auto isLeftOpen = [&](size_t input)
		{ return !m_Graph.WireInto(node.Id, InfoOf(node.Kind).Inputs[input].Name); };
		constexpr const char* names[] = {"Color", "Metalness", "Roughness", "Opacity", "Normal", "Occlusion"};
		for (size_t i = 0; i < std::size(names); i++)
		{
			const ShaderSocket& socket = InfoOf(node.Kind).Inputs[i];
			if (socket.Otherwise == ShaderSocket::Source::Surface && isLeftOpen(i))
				continue; // It is that already.
			const std::string value = Input(node, i);
			Line(node, std::format("surface.{} = {};", names[i],
						   socket.Sort == ShaderSort::Value    ? std::format("saturate({})", value)
						   : socket.Sort == ShaderSort::Vector ? std::format("NormalOr({}, at.Normal)", value)
															   : std::format("max({}, 0)", value)));
		}
		const std::string light = Input(node, 6), strength = Input(node, 7);
		Line(node, std::format("surface.Emission = max({} * {}, 0);", light, strength));
	}

	// Something may ask for it.
	bool IsUsed(const ShaderNode& node, size_t output) const
	{
		const std::string& name = InfoOf(node.Kind).Outputs[output].Name;
		return (m_Shown.Node == node.Id && m_Shown.Output == output) ||
			   std::ranges::any_of(
				   m_Graph.Wires, [&](const ShaderWire& wire) { return wire.From == node.Id && wire.Output == name; });
	}

	void Emit(const ShaderNode& node);
	void Mix(const ShaderNode& node);
	void Ramp(const ShaderNode& node);
	void Math(const ShaderNode& node);
	void VectorMath(const ShaderNode& node);
	void Expression(const ShaderNode& node);

	const ShaderGraph& m_Graph;
	ShownOutput m_Shown;
	WrittenShader m_Out;
	std::vector<std::pair<uint32_t, std::string>> m_Functions, m_Body; // Text with the node it belongs to.
	std::set<uint32_t> m_Done;
};

void Writer::Emit(const ShaderNode& node)
{
	using K = ShaderNodeKind;
	const auto out = [&](size_t output) { return OutputName(node, output); };
	const auto in = [&](size_t input) { return Input(node, input); };
	const auto say = [&](const std::string& text) { Line(node, text); };
	const auto yes = [](bool is) { return is ? "true" : "false"; };
	// Each output that is simply something of the point.
	const auto give = [&](std::initializer_list<const char*> values)
	{
		size_t i = 0;
		for (const char* value : values)
		{
			say(std::format("const {} {} = {};", TypeIn(InfoOf(node.Kind).Outputs[i].Sort), out(i), value));
			i++;
		}
	};
	switch (node.Kind)
	{
	case K::TextureCoordinate:
		give({"float3(at.Uv, 0)", "float3(at.SecondUv, 0)", "at.Object", "at.World"});
		break;
	case K::VertexColor:
		give({"at.Color.rgb", "at.Color.a"});
		break;
	case K::Geometry:
		give({"at.World", "at.Normal", "at.Tangent.xyz", "at.ToEye", "at.IsFront ? 0 : 1"});
		break;
	case K::Fresnel:
	{
		const std::string ior = in(0), normal = in(1);
		say(std::format("const float {} = FresnelOf(at, {}, {});", out(0), ior, normal));
		break;
	}
	case K::Time:
		m_Out.HasMotion = true;
		say(std::format("const float {} = at.Seconds * {};", out(0), in(0)));
		say(std::format("const float {} = sin({});", out(1), out(0)));
		say(std::format("const float {} = frac({});", out(2), out(0)));
		break;
	case K::CameraData:
		give({"-at.ToEye", "at.Distance"});
		break;
	case K::ObjectInfo:
		give({"at.Origin", "CellOf(at.Origin * 8).x"});
		break;
	case K::MaterialValues:
		give({"at.Material.Color.rgb", "at.Material.Color.a", "at.Material.Metalness", "at.Material.Roughness",
			"at.Material.Emission"});
		break;
	case K::Value:
	case K::Color:
	case K::Vector:
	{
		const std::string value = in(0);
		say(std::format("const {} {} = {};", TypeIn(InfoOf(node.Kind).Outputs[0].Sort), out(0), value));
		break;
	}
	case K::ImageTexture:
	{
		if (!node.Image)
		{
			say(std::format("const float3 {} = float3(1, 0, 1); // No picture is chosen.", out(0)));
			say(std::format("const float {} = 1;", out(1)));
			break;
		}
		const std::string along = in(0);
		const TextureUse use = ChosenOf(node, 0) == "Data" ? TextureUse::Data : TextureUse::Color;
		say(std::format("const float4 {}_All = SampleImage(at, {}, {}.xy);", NameIn(node), ImageOf(node, use), along));
		say(std::format("const float3 {} = {}_All.rgb;", out(0), NameIn(node)));
		say(std::format("const float {} = {}_All.a;", out(1), NameIn(node)));
		break;
	}
	case K::NoiseTexture:
	{
		const std::string along = in(0), scale = in(1), detail = in(2), roughness = in(3), distortion = in(4);
		say(std::format("const float3 {} = NoiseTexture({}, {}, {}, {}, {}, {});", out(1), along, scale, detail,
			roughness, distortion, IsUsed(node, 1) ? 3 : 1));
		say(std::format("const float {} = {}.x;", out(0), out(1)));
		break;
	}
	case K::VoronoiTexture:
	{
		const std::string along = in(0), scale = in(1), randomness = in(2);
		say(std::format("float3 {};", out(1)));
		say(std::format("const float {} = VoronoiTexture({}, {}, {}, {}, {}, {});", out(0), along, scale, randomness,
			yes(ChosenOf(node, 0) == "Edges"), yes(ChosenOf(node, 1) == "Solid"), out(1)));
		break;
	}
	case K::CheckerTexture:
	{
		const std::string along = in(0), first = in(1), second = in(2), scale = in(3);
		say(std::format("const float {} = CheckerTexture({}, {});", out(1), along, scale));
		say(std::format("const float3 {} = lerp({}, {}, {});", out(0), first, second, out(1)));
		break;
	}
	case K::GradientTexture:
	{
		const std::vector<std::string>& shapes = InfoOf(node.Kind).Choices[0].Names;
		const std::string along = in(0);
		say(std::format("const float {} = GradientTexture({}, {}); // {}", out(0), along,
			std::ranges::find(shapes, ChosenOf(node, 0)) - shapes.begin(), ChosenOf(node, 0)));
		break;
	}
	case K::WaveTexture:
	{
		const std::vector<std::string>& profiles = InfoOf(node.Kind).Choices[1].Names;
		const std::string along = in(0), scale = in(1), distortion = in(2), phase = in(3);
		say(std::format("const float {} = WaveTexture({}, {}, {}, {}, {}, {}); // {}", out(0), along, scale, distortion,
			phase, yes(ChosenOf(node, 0) == "Rings"), std::ranges::find(profiles, ChosenOf(node, 1)) - profiles.begin(),
			ChosenOf(node, 1)));
		break;
	}
	case K::Mix:
		Mix(node);
		break;
	case K::HueSaturation:
	{
		const std::string hue = in(0), saturation = in(1), brightness = in(2), factor = in(3), color = in(4);
		say(std::format("const float3 {} = HueSaturation({}, {}, {}, {}, {});", out(0), color, hue, saturation,
			brightness, factor));
		break;
	}
	case K::BrightnessContrast:
	{
		const std::string color = in(0), brightness = in(1), contrast = in(2);
		say(std::format(
			"const float3 {} = max(({} - 0.5) * (1 + {}) + 0.5 + {}, 0);", out(0), color, contrast, brightness));
		break;
	}
	case K::Invert:
	{
		const std::string factor = in(0), color = in(1);
		say(std::format("const float3 {} = lerp({}, 1 - {}, {});", out(0), color, color, factor));
		break;
	}
	case K::Gamma:
	{
		const std::string color = in(0), gamma = in(1);
		say(std::format("const float3 {} = PowerOf({}, {});", out(0), color, gamma));
		break;
	}
	case K::ColorRamp:
		Ramp(node);
		break;
	case K::ToGray:
	{
		const std::string color = in(0);
		say(std::format("const float {} = Luminance({});", out(0), color));
		break;
	}
	case K::NormalMap:
	{
		if (!node.Image)
		{
			say(std::format("const float3 {} = at.Normal; // No picture is chosen.", out(0)));
			break;
		}
		const std::string strength = in(0), along = in(1);
		say(std::format("const float3 {} = NormalMap(at, {}, {}.xy, {}, {});", out(0),
			ImageOf(node, TextureUse::Normal), along, strength, yes(IsSwitchedOn(node, 0))));
		break;
	}
	case K::Bump:
	{
		const std::string strength = in(0), distance = in(1), height = in(2), normal = in(3);
		say(std::format("const float3 {} = Bump(at, {}{}, {}, {}, NormalOr({}, at.Normal));", out(0),
			IsSwitchedOn(node, 0) ? "-" : "", height, strength, distance, normal));
		break;
	}
	case K::Mapping:
	{
		const std::string along = in(0), location = in(1), rotation = in(2), scale = in(3);
		say(std::format("const float3 {} = TurnAround({} * {}, {}) + {};", out(0), along, scale, rotation, location));
		break;
	}
	case K::Scroll:
	{
		m_Out.HasMotion = true;
		const std::string along = in(0), speed = in(1);
		say(std::format("const float3 {} = {} + {} * at.Seconds;", out(0), along, speed));
		break;
	}
	case K::VectorMath:
		VectorMath(node);
		break;
	case K::CombineXyz:
	case K::CombineColor:
	{
		const std::string x = in(0), y = in(1), z = in(2);
		say(std::format("const float3 {} = float3({}, {}, {});", out(0), x, y, z));
		break;
	}
	case K::SeparateXyz:
	case K::SeparateColor:
	{
		const std::string all = in(0);
		constexpr const char* parts = "xyz";
		for (size_t i = 0; i < 3; i++)
			say(std::format("const float {} = ({}).{};", out(i), all, parts[i]));
		break;
	}
	case K::Math:
		Math(node);
		break;
	case K::MapRange:
	{
		const std::string value = in(0), fromMin = in(1), fromMax = in(2), toMin = in(3), toMax = in(4);
		const std::string along = std::format("Divide({} - {}, {} - {})", value, fromMin, fromMax, fromMin);
		say(std::format("const float {} = lerp({}, {}, {});", out(0), toMin, toMax,
			IsSwitchedOn(node, 0) ? std::format("saturate({})", along) : along));
		break;
	}
	case K::Clamp:
	{
		const std::string value = in(0), low = in(1), high = in(2);
		say(std::format("const float {} = clamp({}, {}, {});", out(0), value, low, high));
		break;
	}
	case K::Expression:
		Expression(node);
		break;
	case K::Output:
	case K::Count:
		break;
	}
}

void Writer::Mix(const ShaderNode& node)
{
	const std::string a = NameIn(node) + "_First", b = NameIn(node) + "_Second", how = ChosenOf(node, 0);
	const bool isOnScreen = IsSwitchedOn(node, 1);
	const std::string factor = Input(node, 0);
	for (const auto& [name, input] : {std::pair(a, size_t(1)), {b, size_t(2)}})
	{
		const std::string value = Input(node, input);
		Line(node, std::format("const float3 {} = {};", name, isOnScreen ? std::format("ToScreen({})", value) : value));
	}
	std::string mixed = b;
	if (how == "Multiply")
		mixed = std::format("{} * {}", a, b);
	else if (how == "Add")
		mixed = std::format("{} + {}", a, b);
	else if (how == "Subtract")
		mixed = std::format("max({} - {}, 0)", a, b);
	else if (how == "SoftLight")
		mixed = std::format("{0} * ({0} + 2 * {1} * (1 - {0}))", a, b);
	else if (how == "Screen")
		mixed = std::format("1 - (1 - {}) * (1 - {})", a, b);
	else if (how == "Overlay")
		mixed = std::format("select({0} < 0.5, 2 * {0} * {1}, 1 - 2 * (1 - {0}) * (1 - {1}))", a, b);
	else if (how == "Darken")
		mixed = std::format("min({}, {})", a, b);
	else if (how == "Lighten")
		mixed = std::format("max({}, {})", a, b);
	else if (how == "ColorDodge")
		mixed = std::format("Dodge({}, {})", a, b);
	else if (how == "ColorBurn")
		mixed = std::format("Burn({}, {})", a, b);
	else if (how == "Difference")
		mixed = std::format("abs({} - {})", a, b);
	else if (how == "Divide")
		mixed = std::format("Divide({}, {})", a, b);
	else
		assert(how == "Mix");
	std::string whole = std::format("lerp({}, {}, {})", a, mixed, factor);
	if (IsSwitchedOn(node, 0))
		whole = std::format("saturate({})", whole);
	Line(node, std::format("const float3 {} = {};", OutputName(node, 0),
				   isOnScreen ? std::format("FromScreen({})", whole) : whole));
}

void Writer::Ramp(const ShaderNode& node)
{
	const std::string at = NameIn(node) + "_At", all = NameIn(node) + "_All", how = ChosenOf(node, 0);
	const std::string factor = Input(node, 0);
	const size_t count = node.Stops.size();
	const auto color = [&](size_t stop)
	{ return std::format("ValueAt(at, {})", Place({ShaderFill::What::StopColor, node.Id, uint32_t(stop)})); };
	const auto place = [&](size_t stop)
	{ return std::format("ValueAt(at, {}).x", Place({ShaderFill::What::StopPlace, node.Id, uint32_t(stop)})); };
	Line(node, std::format("const float {} = {};", at, factor));
	Line(node, std::format("float4 {} = {};", all, color(0)));
	for (size_t i = 1; i < count; i++)
	{
		const std::string share = how == "Constant" ? std::format("step({}, {})", place(i), at)
								  : how == "Eased"
									  ? std::format("smoothstep(0, 1, Between({}, {}, {}))", place(i - 1), place(i), at)
									  : std::format("Between({}, {}, {})", place(i - 1), place(i), at);
		Line(node, std::format("{0} = lerp({0}, {1}, {2});", all, color(i), share));
	}
	Line(node, std::format("const float3 {} = {}.rgb;", OutputName(node, 0), all));
	Line(node, std::format("const float {} = {}.a;", OutputName(node, 1), all));
}

void Writer::Math(const ShaderNode& node)
{
	const std::string how = ChosenOf(node, 0), a = Input(node, 0), b = UsesInput(node, 1) ? Input(node, 1) : "",
					  c = UsesInput(node, 2) ? Input(node, 2) : "";
	std::string made = std::format("{} + {}", a, b);
	if (how == "Subtract")
		made = std::format("{} - {}", a, b);
	else if (how == "Multiply")
		made = std::format("{} * {}", a, b);
	else if (how == "Divide")
		made = std::format("Divide({}, {})", a, b);
	else if (how == "MultiplyAdd")
		made = std::format("{} * {} + {}", a, b, c);
	else if (how == "Power")
		made = std::format("PowerOf({}, {})", a, b);
	else if (how == "SquareRoot")
		made = std::format("sqrt(max({}, 0))", a);
	else if (how == "Absolute")
		made = std::format("abs({})", a);
	else if (how == "Minimum")
		made = std::format("min({}, {})", a, b);
	else if (how == "Maximum")
		made = std::format("max({}, {})", a, b);
	else if (how == "LessThan")
		made = std::format("{} < {} ? 1 : 0", a, b);
	else if (how == "GreaterThan")
		made = std::format("{} > {} ? 1 : 0", a, b);
	else if (how == "OneMinus")
		made = std::format("1 - {}", a);
	else if (how == "Round")
		made = std::format("floor({} + 0.5)", a);
	else if (how == "Floor")
		made = std::format("floor({})", a);
	else if (how == "Ceiling")
		made = std::format("ceil({})", a);
	else if (how == "Fraction")
		made = std::format("frac({})", a);
	else if (how == "Modulo")
		made = std::format("Modulo({}, {})", a, b);
	else if (how == "Sine")
		made = std::format("sin({})", a);
	else if (how == "Cosine")
		made = std::format("cos({})", a);
	else if (how == "SmoothStep")
		made = std::format("SmoothStep({}, {}, {})", b, c, a);
	else
		assert(how == "Add");
	Line(node, std::format("const float {} = {};", OutputName(node, 0),
				   IsSwitchedOn(node, 0) ? std::format("saturate({})", made) : made));
}

void Writer::VectorMath(const ShaderNode& node)
{
	const std::string how = ChosenOf(node, 0), a = Input(node, 0), b = UsesInput(node, 1) ? Input(node, 1) : "",
					  vector = OutputName(node, 0), value = OutputName(node, 1);
	std::string made = std::format("{} + {}", a, b), number;
	if (how == "Subtract")
		made = std::format("{} - {}", a, b);
	else if (how == "Multiply")
		made = std::format("{} * {}", a, b);
	else if (how == "Divide")
		made = std::format("Divide({}, {})", a, b);
	else if (how == "Scale")
		made = std::format("{} * {}", a, Input(node, 2));
	else if (how == "CrossProduct")
		made = std::format("cross({}, {})", a, b);
	else if (how == "DotProduct")
		number = std::format("dot({}, {})", a, b);
	else if (how == "Distance")
		number = std::format("distance({}, {})", a, b);
	else if (how == "Length")
		number = std::format("length({})", a);
	else if (how == "Normalize")
		made = std::format("NormalOr({}, 0)", a);
	else if (how == "Reflect")
		made = std::format("reflect({}, NormalOr({}, 0))", a, b);
	else if (how == "Absolute")
		made = std::format("abs({})", a);
	else if (how == "Minimum")
		made = std::format("min({}, {})", a, b);
	else if (how == "Maximum")
		made = std::format("max({}, {})", a, b);
	else if (how == "Fraction")
		made = std::format("frac({})", a);
	else if (how == "Floor")
		made = std::format("floor({})", a);
	else if (how == "Sine")
		made = std::format("sin({})", a);
	else
		assert(how == "Add");
	if (number.empty())
	{
		Line(node, std::format("const float3 {} = {};", vector, made));
		Line(node, std::format("const float {} = MeanOf({});", value, vector));
	}
	else
	{
		Line(node, std::format("const float {} = {};", value, number));
		Line(node, std::format("const float3 {} = {};", vector, value));
	}
}

void Writer::Expression(const ShaderNode& node)
{
	const std::string a = Input(node, 0), b = Input(node, 1), c = Input(node, 2),
					  name = "Expression" + std::to_string(node.Id);
	std::string code = node.Code;
	std::erase(code, '\r');
	while (!code.empty() && std::isspace(static_cast<unsigned char>(code.back())))
		code.pop_back();
	const bool isWhole = code.find("return") != std::string::npos;
	if (code.empty())
		code = "a";
	m_Functions.push_back(
		{node.Id, std::format("float3 {}(float3 a, float3 b, float3 c, ShaderPoint at)\n{{\n{}{}{}\n}}\n\n", name,
					  isWhole ? "" : "\treturn ", code, isWhole ? "" : ";")});
	Line(node, std::format("const float3 {} = {}({}, {}, {}, at);", OutputName(node, 0), name, a, b, c));
	Line(node, std::format("const float {} = {}.x;", OutputName(node, 1), OutputName(node, 0)));
	// Nobody knows what it does with at.Seconds.
	m_Out.HasMotion |= code.find("Seconds") != std::string::npos;
}

} // namespace

WrittenShader WriteShader(const ShaderGraph& graph, ShownOutput shown)
{
	return Writer(graph).Write(shown);
}

std::vector<glm::uvec4> ValuesOf(const ShaderGraph& graph, const WrittenShader& written,
	const std::function<uint32_t(AssetId image, TextureUse use)>& placeOf)
{
	std::vector<glm::uvec4> values;
	const auto add = [&](vec4 value) { values.push_back(glm::floatBitsToUint(value)); };
	std::map<uint32_t, std::vector<ShaderStop>> ramps; // In the order along the ramp, whatever order they were made in.
	for (const ShaderFill& fill : written.Fills)
	{
		const ShaderNode* node = graph.Find(fill.Node);
		assert(node);
		switch (fill.Is)
		{
		case ShaderFill::What::Input:
			add(vec4(InputOf(*node, fill.Index), 0));
			break;
		case ShaderFill::What::Image:
			values.push_back(glm::uvec4(placeOf(node->Image, fill.Use), 0, 0, 0));
			break;
		case ShaderFill::What::StopColor:
		case ShaderFill::What::StopPlace:
		{
			std::vector<ShaderStop>& stops = ramps[node->Id];
			if (stops.empty())
			{
				stops = node->Stops;
				std::ranges::stable_sort(stops, {}, &ShaderStop::At);
			}
			const ShaderStop& stop = stops[fill.Index];
			add(fill.Is == ShaderFill::What::StopColor ? stop.Color : vec4(stop.At, 0, 0, 0));
			break;
		}
		}
	}
	return values;
}

} // namespace Engine
