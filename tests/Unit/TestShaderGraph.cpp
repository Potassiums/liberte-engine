#include "Engine/Assets/Material.h"
#include "Engine/Core/File.h"
#include "Engine/ShaderGraph/CompiledShader.h"
#include "Engine/ShaderGraph/ShaderNodes.h"
#include "Engine/ShaderGraph/ShaderWriter.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <set>

using namespace Engine;

namespace
{

struct Drawing // A graph that is made step by step.
{
	ShaderGraph Graph;

	uint32_t Add(ShaderNodeKind kind, std::initializer_list<Json::Member> values = {})
	{
		ShaderNode node = MakeShaderNode(kind);
		node.Id = Graph.FreeId();
		for (const Json::Member& value : values)
			node.Values.Set(value.Name, value.Value);
		Graph.Nodes.push_back(std::move(node));
		return Graph.Nodes.back().Id;
	}
	void Wire(uint32_t from, const char* output, uint32_t to, const char* input)
	{
		const Result<void> good = Graph.Connect({from, output, to, input});
		REQUIRE_MESSAGE(good.IsOk(), good.GetError().Describe());
	}
	std::string Code() const { return WriteShader(Graph).Code; }
	uint64_t Key() const { return WriteShader(Graph).Key; }
};

std::string ProblemOf(const std::string& nodes, const std::string& wires = "[]")
{
	const Result<Json> json = ReadJson("{\"Nodes\": " + nodes + ", \"Wires\": " + wires + "}");
	REQUIRE(json.IsOk());
	const Result<ShaderGraph> graph = FromJson<ShaderGraph>(*json, "Shader");
	return graph ? "none" : graph.GetError().Message;
}

bool Has(const std::string& text, std::string_view part)
{
	return text.find(part) != std::string::npos;
}

} // namespace

TEST_SUITE_BEGIN("ShaderGraph");

TEST_CASE("The table of nodes is whole")
{
	std::set<std::string> titles;
	for (size_t i = 0; i < static_cast<size_t>(ShaderNodeKind::Count); i++)
	{
		const auto kind = static_cast<ShaderNodeKind>(i);
		const ShaderNodeInfo& info = InfoOf(kind);
		CAPTURE(info.Title);
		CHECK(info.Kind == kind);
		CHECK(titles.insert(info.Title).second);
		CHECK_FALSE(std::string(NameOf(kind)).empty());
		CHECK((info.Outputs.empty() == (kind == ShaderNodeKind::Output)));
		// Inputs, choices and switches are set by their names in one object.
		std::set<std::string> names;
		for (const ShaderSocket& socket : info.Inputs)
		{
			CHECK(names.insert(socket.Name).second);
			CHECK(socket.Group <= info.Groups.size());
			CHECK((socket.Field != ShaderSocket::FieldLook::None || socket.Otherwise != ShaderSocket::Source::Nothing));
		}
		for (const ShaderChoice& choice : info.Choices)
		{
			CHECK(names.insert(choice.Name).second);
			CHECK(std::set(choice.Names.begin(), choice.Names.end()).size() == choice.Names.size());
		}
		for (const ShaderSwitch& one : info.Switches)
			CHECK(names.insert(one.Name).second);
		for (const std::string& name : names)
		{
			CHECK_FALSE(Has(name, "Colour"));
			CHECK(std::ranges::all_of(name, [](unsigned char c) { return std::isalnum(c) != 0; }));
		}

		ShaderNode node = MakeShaderNode(kind);
		node.Id = 2;
		ShaderGraph graph;
		if (kind != ShaderNodeKind::Output)
			graph.Nodes.push_back(node);
		const Result<void> good = CheckShaderGraph(graph);
		CHECK_MESSAGE(good.IsOk(), good.GetError().Describe());
	}
}

TEST_CASE("A shader is a file that can be read and written")
{
	const Tests::TemporaryFolder folder;
	AssetDatabase assets;
	REQUIRE(assets.Open(folder.Path()).empty());
	Drawing made;
	const uint32_t mix = made.Add(ShaderNodeKind::Mix, {{"Blend", "SoftLight"}, {"Factor", 0.25f}, {"Clamp", true}});
	const uint32_t ramp = made.Add(ShaderNodeKind::ColorRamp);
	made.Graph.Find(ramp)->Stops.push_back({0.5f, vec4(1, 0, 0, 1)});
	made.Graph.Find(ramp)->Label = "Rust";
	made.Graph.Find(ramp)->Position = vec2(-300, 40);
	made.Wire(ramp, "Color", mix, "A");
	made.Wire(mix, "Color", 1, "BaseColor");

	AnyValue content(TypeOf<ShaderGraph>());
	*static_cast<ShaderGraph*>(content.Data()) = made.Graph;
	const Result<AssetId> id = assets.Create("Shaders/Rust.shader", content);
	REQUIRE_MESSAGE(id.IsOk(), id.GetError().Describe());
	const auto read = assets.Load<ShaderGraph>(*id);
	REQUIRE_MESSAGE(read.IsOk(), read.GetError().Describe());
	CHECK(**read == made.Graph);
	const std::string text = *ReadTextFile(folder.Path() / "Shaders/Rust.shader");
	CHECK(Has(text, "\"kind\": \"Shader\""));
	CHECK(Has(text, "\"Blend\": \"SoftLight\""));

	// A wire that leads nowhere, as after a careless merge of two versions.
	std::string broken = text;
	broken.replace(broken.find("BaseColor", broken.find("Wires")), 9, "BaseColour");
	REQUIRE(WriteTextFile(folder.Path() / "Shaders/Rust.shader", broken).IsOk());
	assets.Refresh();
	const auto bad = assets.Load<ShaderGraph>(*id);
	REQUIRE_FALSE(bad.IsOk());
	CHECK(Has(bad.GetError().Describe(), "Did you mean 'BaseColor'?"));
}

TEST_CASE("What makes no sense in a graph is said")
{
	const std::string output = R"({"Id": 1, "Kind": "Output"})";
	CHECK(ProblemOf("[" + output + "]") == "none");
	CHECK(Has(ProblemOf("[]"), "exactly one Output, not 0"));
	CHECK(Has(ProblemOf("[" + output + R"(, {"Id": 1, "Kind": "Mix"}])"), "two nodes with the Id 1"));
	CHECK(Has(ProblemOf("[" + output + R"(, {"Kind": "Mix"}])"), "a Mix has no Id"));
	const auto with = [&](const std::string& node) { return ProblemOf("[" + output + ", {\"Id\": 2, " + node + "}]"); };
	CHECK(Has(with(R"("Kind": "Mix", "Values": {"Factor": 2})"),
		"node 2: Factor of Mix has to be a number from 0 to 1, not the number 2"));
	CHECK(Has(with(R"("Kind": "Mix", "Values": {"Blend": "Times"})"), "one of Mix, Multiply, Add"));
	CHECK(Has(with(R"("Kind": "Mix", "Values": {"A": [1, 0]})"), "three numbers: linear red, green and blue"));
	CHECK(Has(with(R"("Kind": "Mix", "Values": {"A": [1, 0, -1]})"), "at least 0"));
	CHECK(Has(with(R"("Kind": "Mix", "Values": {"Clamp": 1})"), "true or false"));
	CHECK(Has(with(R"("Kind": "Mix", "Values": {"Facter": 1})"), "Did you mean 'Factor'?"));
	CHECK(Has(with(R"("Kind": "Geometry", "Values": {"X": 1})"), "has nothing that can be set"));
	CHECK(Has(with(R"("Kind": "ColorRamp")"), "from 1 to 12 Stops"));
	CHECK(Has(with(R"("Kind": "Mix", "Code": "a")"), "takes no Code"));
	const auto wired = [&](const std::string& wires)
	{ return ProblemOf("[" + output + R"(, {"Id": 2, "Kind": "Math"}, {"Id": 3, "Kind": "Math"}])", wires); };
	CHECK(wired(R"([[2, "Value", 3, "A"], [3, "Value", 1, "Roughness"]])") == "none");
	CHECK(Has(wired(R"([[2, "Value", 9, "A"]])"), "there is no node 9"));
	CHECK(Has(wired(R"([[2, "Values", 3, "A"]])"), "has no output 'Values'. Did you mean 'Value'?"));
	CHECK(Has(wired(R"([[1, "Value", 3, "A"]])"), "nothing comes out of node 1"));
	CHECK(Has(wired(R"([[2, "Value", 3, "A"], [2, "Value", 3, "A"]])"), "two wires go into A of node 3"));
	CHECK(Has(wired(R"([[2, "Value", 3, "A"], [3, "Value", 2, "B"]])"), "would close a circle"));
	CHECK(Has(wired(R"([[2, "Value", 2, "A"]])"), "would close a circle"));
}

TEST_CASE("Wires are put in, replaced and taken out")
{
	Drawing made;
	const uint32_t first = made.Add(ShaderNodeKind::Math), second = made.Add(ShaderNodeKind::Math);
	made.Wire(first, "Value", 1, "Roughness");
	made.Wire(second, "Value", 1, "Roughness");
	CHECK(made.Graph.Wires.size() == 1);
	CHECK(made.Graph.WireInto(1, "Roughness")->From == second);
	made.Wire(first, "Value", second, "A");
	CHECK(made.Graph.Leads(first, 1));
	const ShaderGraph before = made.Graph;
	CHECK_FALSE(made.Graph.Connect({second, "Value", first, "B"}).IsOk());
	CHECK_FALSE(made.Graph.Connect({first, "Value", 1, "Shine"}).IsOk());
	CHECK(made.Graph == before);
	CHECK(made.Graph.Disconnect(1, "Roughness"));
	CHECK_FALSE(made.Graph.Disconnect(1, "Roughness"));

	const ShaderNodeInfo& mix = InfoOf(ShaderNodeKind::Mix);
	CHECK(mix.Inputs[*FittingSocket(mix.Inputs, ShaderSort::Color)].Name == "A");
	CHECK(mix.Inputs[*FittingSocket(mix.Inputs, ShaderSort::Vector)].Name == "Factor"); // None is one, so the first.
	CHECK_FALSE(FittingSocket(InfoOf(ShaderNodeKind::Value).Inputs, ShaderSort::Value));
}

TEST_CASE("Nodes are taken out, with their wires joined if asked to")
{
	Drawing made;
	const uint32_t noise = made.Add(ShaderNodeKind::NoiseTexture), invert = made.Add(ShaderNodeKind::Invert);
	made.Wire(noise, "Factor", invert, "Factor");
	made.Wire(noise, "Color", invert, "Color");
	made.Wire(invert, "Color", 1, "BaseColor");
	Drawing cut = made;
	const uint32_t ids[] = {invert, 1};
	cut.Graph.Remove(ids);
	CHECK(cut.Graph.Wires.empty());
	CHECK(cut.Graph.Nodes.size() == 2); // The Output stays.
	made.Graph.Remove(ids, true);
	REQUIRE(made.Graph.Wires.size() == 1);
	CHECK(made.Graph.Wires[0] == ShaderWire{noise, "Color", 1, "BaseColor"}); // The colour, not the factor.

	// What went into a map of normals is a place on it, and no normal.
	const uint32_t map = made.Add(ShaderNodeKind::NormalMap), place = made.Add(ShaderNodeKind::TextureCoordinate);
	made.Wire(place, "UV", map, "Vector");
	made.Wire(map, "Normal", 1, "Normal");
	made.Graph.Remove(std::span(&map, 1), true);
	CHECK_FALSE(made.Graph.WireInto(1, "Normal"));
	CHECK(CheckShaderGraph(made.Graph).IsOk());
}

TEST_CASE("Only what reaches the Output is written, and numbers are not")
{
	Drawing made;
	const uint32_t noise = made.Add(ShaderNodeKind::NoiseTexture), math = made.Add(ShaderNodeKind::Math);
	const uint64_t alone = made.Key();
	CHECK_FALSE(Has(made.Code(), "NoiseTexture("));
	made.Wire(noise, "Factor", math, "A");
	made.Wire(math, "Value", 1, "Roughness");
	const std::string code = made.Code();
	const uint64_t key = made.Key();
	CHECK(key != alone);
	CHECK(Has(code, "NoiseTexture("));
	CHECK(Has(code, "surface.Roughness = saturate("));

	// What needs no new shader.
	made.Graph.Find(noise)->Label = "Dirt */ \n #error";
	made.Graph.Find(noise)->Position = vec2(5, 5);
	made.Graph.Find(noise)->Values.Set("Scale", 12.5f);
	made.Graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({1, 0, 0}));
	CHECK(made.Code() == code);
	CHECK(made.Key() == key);
	// And what does.
	made.Graph.Find(math)->Values.Set("Operation", "Power");
	CHECK(Has(made.Code(), "PowerOf("));
	CHECK(made.Key() != key);
	// The square root has no use for a second number, nor for what leads there.
	made.Graph.Find(math)->Values.Set("Operation", "SquareRoot");
	made.Graph.Disconnect(math, "A");
	made.Wire(noise, "Factor", math, "B");
	CHECK_FALSE(Has(made.Code(), "NoiseTexture("));
}

TEST_CASE("Every line of the code knows its node")
{
	Drawing made;
	const uint32_t own = made.Add(ShaderNodeKind::Expression), color = made.Add(ShaderNodeKind::ToGray);
	made.Graph.Find(own)->Code = "float3 sum = a + b;\nreturn sum * at.Seconds;";
	made.Wire(own, "Vector", color, "Color");
	made.Wire(color, "Value", 1, "Metallic");
	const WrittenShader written = WriteShader(made.Graph);
	CHECK(written.HasMotion);
	CHECK(written.NodeOfLine.size() == static_cast<size_t>(std::ranges::count(written.Code, '\n')));
	size_t begin = 0;
	std::set<uint32_t> seen;
	for (const uint32_t node : written.NodeOfLine)
	{
		const size_t end = written.Code.find('\n', begin);
		const std::string line = written.Code.substr(begin, end - begin);
		begin = end + 1;
		CAPTURE(line);
		seen.insert(node);
		if (Has(line, "return sum"))
			CHECK(node == own);
		if (Has(line, "Luminance("))
			CHECK(node == color);
		if (Has(line, "surface."))
			CHECK(node == 1);
	}
	CHECK(seen == std::set<uint32_t>{0, 1, own, color});
}

TEST_CASE("A node that is muted lets through what comes in")
{
	Drawing made;
	const uint32_t image = made.Add(ShaderNodeKind::CheckerTexture),
				   bright = made.Add(ShaderNodeKind::BrightnessContrast);
	made.Wire(image, "Color", bright, "Color");
	made.Wire(bright, "Color", 1, "BaseColor");
	made.Graph.Find(bright)->IsMuted = true;
	const std::string code = made.Code();
	CHECK(Has(code, "CheckerTexture("));
	CHECK(Has(code, " = checkerTexture2_Color; // Muted"));
	const uint32_t bump = made.Add(ShaderNodeKind::Bump);
	made.Wire(bump, "Normal", 1, "Normal");
	made.Graph.Find(bump)->IsMuted = true;
	CHECK(Has(made.Code(), " = at.Normal; // Muted"));
}

TEST_CASE("What is set in the nodes goes into a buffer")
{
	Drawing made;
	const uint32_t ramp = made.Add(ShaderNodeKind::ColorRamp, {{"Factor", 0.75f}});
	made.Graph.Find(ramp)->Stops = {{0.9f, vec4(9)}, {0.1f, vec4(1)}}; // One was dragged past the other.
	const uint32_t image = made.Add(ShaderNodeKind::ImageTexture, {{"Meaning", "Data"}});
	made.Graph.Find(image)->Image = {77};
	made.Wire(ramp, "Color", 1, "BaseColor");
	made.Wire(image, "Alpha", 1, "Alpha");
	const WrittenShader written = WriteShader(made.Graph);
	const std::vector<glm::uvec4> values = ValuesOf(made.Graph, written,
		[](AssetId id, TextureUse use)
		{
			CHECK(id == AssetId{77});
			CHECK(use == TextureUse::Data);
			return 0x05000003u; // As a float it would be as good as nothing.
		});
	REQUIRE(values.size() == written.Fills.size());
	std::vector<float> stops;
	size_t images = 0;
	for (size_t i = 0; i < values.size(); i++)
	{
		const vec4 value = glm::uintBitsToFloat(values[i]);
		if (written.Fills[i].Is == ShaderFill::What::StopColor)
			stops.push_back(value.x);
		if (written.Fills[i].Is == ShaderFill::What::Image)
		{
			CHECK(values[i].x == 0x05000003u);
			images++;
		}
		if (written.Fills[i] == ShaderFill{ShaderFill::What::Input, ramp, 0})
			CHECK(value.x == 0.75f);
	}
	CHECK(stops == std::vector<float>{1, 9});
	CHECK(images == 1);
}

TEST_CASE("One output alone can be written, to be looked at")
{
	Drawing made;
	const uint32_t noise = made.Add(ShaderNodeKind::NoiseTexture);
	const std::string factor = WriteShader(made.Graph, {noise, 0}).Code,
					  color = WriteShader(made.Graph, {noise, 1}).Code;
	CHECK(Has(factor, "surface.Color = (noiseTexture2_Factor).xxx;"));
	CHECK(Has(color, "surface.Color = noiseTexture2_Color;"));
	CHECK_FALSE(Has(factor, "surface.Roughness"));
	// Its colour is three noises, which are only made if something asks for them.
	CHECK(Has(factor, ", 1);"));
	CHECK(Has(color, ", 3);"));
}

TEST_CASE("The nodes of a material say what it said")
{
	Material material;
	material.Color = vec4(0.5f, 0.25f, 1, 0.5f);
	CHECK(ShaderGraphOf(material).Nodes.size() == 1);
	CHECK(InputOf(ShaderGraphOf(material).Output(), 0) == vec3(0.5f, 0.25f, 1));

	material.Mode = MaterialMode::Transparent;
	material.ColorTexture = {1};
	material.MetalRoughTexture = {2};
	material.Metalness = 1;
	material.Roughness = 0.5f;
	material.NormalTexture = {3};
	material.NormalStrength = 0.7f;
	material.OcclusionTexture = {4};
	material.OcclusionOnSecondUv = true;
	material.OcclusionStrength = 0.8f;
	material.Emission = vec3(4, 2, 0);
	material.EmissionStrength = 3;
	material.EmissionTexture = {5};
	const ShaderGraph graph = ShaderGraphOf(material);
	const Result<void> good = CheckShaderGraph(graph);
	REQUIRE_MESSAGE(good.IsOk(), good.GetError().Describe());
	std::set<uint64_t> images;
	for (const ShaderNode& node : graph.Nodes)
		if (node.Image)
			images.insert(node.Image.Value);
	CHECK(images == std::set<uint64_t>{1, 2, 3, 4, 5});
	for (const char* input :
		{"BaseColor", "Alpha", "Metallic", "Roughness", "Normal", "AmbientOcclusion", "EmissionColor"})
		CHECK_MESSAGE(graph.WireInto(graph.Output().Id, input), input);
	CHECK(InputOf(graph.Output(), 7).x == 12);
}

TEST_CASE("Compiled shaders are kept in the project")
{
	const Tests::TemporaryFolder folder;
	AssetDatabase assets;
	REQUIRE(assets.Open(folder.Path()).empty());
	const WrittenShader written = WriteShader(ShaderGraph());
	const AssetId id{42};
	KeptShaders kept(assets);
	CHECK(kept.Find(id, written).Is == CompiledShaders::State::Failed);

	CompiledShader shader;
	shader.Key = KeyOf(written);
	shader.Stages[0] = {std::byte(1), std::byte(2), std::byte(3)};
	shader.Stages[2] = {std::byte(4)};
	const std::filesystem::path path = CompiledShaderPath(folder.Path(), id);
	REQUIRE(SaveCompiledShader(path, shader).IsOk());
	const CompiledShaders::Answer found = kept.Find(id, written);
	REQUIRE_MESSAGE(found.Is == CompiledShaders::State::Ready, found.Problem);
	CHECK(found.Shader->Stages == shader.Stages);
	assets.Refresh();
	CHECK(std::ranges::none_of(assets.All(), [](const AssetEntry* entry) { return Has(entry->Path, ".Shaders"); }));

	Drawing other;
	other.Wire(other.Add(ShaderNodeKind::Time), "Sine", 1, "Metallic");
	const CompiledShaders::Answer stale = kept.Find(id, WriteShader(other.Graph));
	CHECK(stale.Is == CompiledShaders::State::Failed);
	CHECK(Has(stale.Problem, "another version of its nodes"));
	std::string cut = *ReadTextFile(path);
	cut.pop_back();
	REQUIRE(WriteTextFile(path, cut).IsOk());
	CHECK(Has(kept.Find(id, written).Problem, "not whole"));
}

TEST_SUITE_END();
