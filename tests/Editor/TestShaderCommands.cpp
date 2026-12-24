#include "Editor/SessionFixture.h"
#include "Editor/ShaderGraph/NodeShape.h"
#include "Engine/Assets/Material.h"
#include "Engine/ShaderGraph/ShaderNodes.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct ShaderFixture : SessionFixture
{
	Tests::TemporaryFolder Folder;
	std::string Shader;

	ShaderFixture()
	{
		REQUIRE(Editor->CreateProject(Folder.Path() / "Game", "Game").IsOk());
		Shader = Run("Shader.Create", R"({"Path": "Rust.shader"})").Find("Asset")->AsString();
	}
	ShaderGraph Graph() { return **Editor->Assets().Load<ShaderGraph>(*AssetId::Parse(Shader)); }
	// `arguments` without the shader.
	Json Do(const char* command, const std::string& arguments, const RunOptions& options = {})
	{
		return Run(command, "{\"Shader\": \"" + Shader + "\", " + arguments + "}", options);
	}
	std::string Fails(const char* command, const std::string& arguments)
	{
		const ShaderGraph before = Graph();
		const std::string message = FailureOf(command, "{\"Shader\": \"" + Shader + "\", " + arguments + "}");
		CHECK(Graph() == before);
		return message;
	}
};

bool Has(const std::string& text, std::string_view part)
{
	return text.find(part) != std::string::npos;
}

} // namespace

TEST_SUITE_BEGIN("ShaderCommands");

TEST_CASE_FIXTURE(ShaderFixture, "A shader is built, changed and taken back by commands")
{
	const Json added = Do("Shader.Add", R"("Nodes": [
		{"Id": 10, "Kind": "NoiseTexture", "Values": {"Scale": 8}},
		{"Id": 11, "Kind": "ColorRamp"}],
		"Wires": [[10, "Factor", 11, "Factor"], [11, "Color", 1, "BaseColor"]])");
	CHECK(WriteJson(added, JsonStyle::Compact) == R"({"Nodes":[10,11]})");
	const ShaderGraph first = Graph();
	CHECK(first.Nodes.size() == 3);
	CHECK(first.Wires.size() == 2);
	CHECK(InputOf(*first.Find(10), *InfoOf(ShaderNodeKind::NoiseTexture).FindInput("Scale")).x == 8);
	CHECK(first.Find(10)->Values.Find("Detail")); // The standards are written down as well.
	CHECK(first.Find(11)->Stops.size() == 2);

	// The same again: the Ids are taken, so there are others, and the wires follow.
	const Json again = Do("Shader.Add", R"("Nodes": [{"Id": 10, "Kind": "Value"}, {"Id": 12, "Kind": "Math"}],
		"Wires": [[10, "Value", 12, "A"], [12, "Value", 11, "Factor"]])");
	CHECK(WriteJson(again, JsonStyle::Compact) == R"({"Nodes":[13,12]})");
	CHECK(Graph().WireInto(12, "A")->From == 13);
	CHECK(Graph().WireInto(11, "Factor")->From == 12);
	REQUIRE(Editor->Undo().IsOk());
	CHECK(Graph() == first);

	Do("Shader.Set", R"("Nodes": [{"Id": 10, "Values": {"Detail": 3}, "Label": "Dirt", "Position": [-500, 20]},
		{"Id": 11, "Stops": [[0, [1, 0, 0, 1]], [0.5, [0, 1, 0, 1]], [1, [0, 0, 1, 1]]], "IsMuted": true}])");
	CHECK(InputOf(*Graph().Find(10), *InfoOf(ShaderNodeKind::NoiseTexture).FindInput("Scale")).x == 8);
	CHECK(Graph().Find(10)->Label == "Dirt");
	CHECK(Graph().Find(10)->Position == vec2(-500, 20));
	CHECK(Graph().Find(11)->Stops.size() == 3);
	CHECK(Graph().Find(11)->IsMuted);
	REQUIRE(Editor->Undo().IsOk());
	CHECK(Graph() == first);

	Do("Shader.Remove", R"("Nodes": [11], "JoinWires": true)");
	CHECK(Graph().WireInto(1, "BaseColor")->From == 10);
	Do("Shader.Disconnect", R"("Inputs": [[1, "BaseColor"]])");
	CHECK(Graph().Wires.empty());
	Do("Shader.Connect", R"("Wires": [[10, "Factor", 1, "Roughness"], [10, "Color", 1, "BaseColor"]])");
	CHECK(Graph().Wires.size() == 2);
	for (int i = 0; i < 4; i++)
		REQUIRE(Editor->Undo().IsOk());
	CHECK(Graph().Nodes.size() == 1);
}

TEST_CASE_FIXTURE(ShaderFixture, "What cannot be done with nodes is said, and changes nothing")
{
	Do("Shader.Add",
		R"("Nodes": [{"Id": 2, "Kind": "Math"}, {"Id": 3, "Kind": "Math"}], "Wires": [[2, "Value", 3, "A"]])");
	CHECK(Has(Fails("Shader.Add", R"("Nodes": [{"Kind": "Output"}])"), "there is an Output already"));
	CHECK(Has(Fails("Shader.Add", R"("Nodes": [{"Kind": "Maths"}])"), "Did you mean 'Math'?"));
	CHECK(Has(Fails("Shader.Add", R"("Nodes": [{"Kind": "Math", "Values": {"D": 1}}])"), "Math has no 'D' to set"));
	CHECK(Has(Fails("Shader.Add", R"("Nodes": [{"Id": 4, "Kind": "Math"}, {"Id": 4, "Kind": "Mix"}])"), "Id 4"));
	CHECK(Has(Fails("Shader.Connect", R"("Wires": [[3, "Value", 2, "A"]])"), "would close a circle"));
	CHECK(Has(Fails("Shader.Connect", R"("Wires": [[3, "Value", 1, "Shine"]])"), "Wires[0]: node 1, a Output"));
	CHECK(Has(Fails("Shader.Set", R"("Nodes": [{"Id": 9}])"), "there is no node 9. There are 1, 2 and 3"));
	CHECK(Has(Fails("Shader.Set", R"("Nodes": [{"Values": {}}])"), "its Id is missing"));
	CHECK(Has(Fails("Shader.Set", R"("Nodes": {"Id": 2})"), "has to be a list"));
	CHECK(Has(Fails("Shader.Set", R"("Nodes": [{"Id": 2, "Kind": "Mix"}])"), "is a Math and stays one"));
	CHECK(Has(Fails("Shader.Set", R"("Nodes": [{"Id": 2, "Mute": true}])"), "Mute"));
	CHECK(Has(Fails("Shader.Set", R"("Nodes": [{"Id": 2, "Values": {"Operation": "Plus"}}])"), "Operation"));
	CHECK(Has(Fails("Shader.Remove", R"("Nodes": [1])"), "is the Output, which has to stay"));
	CHECK(Has(Fails("Shader.Disconnect", R"("Inputs": [[2, "A"]])"), "no wire goes into 'A' of node 2"));
	CHECK(Has(FailureOf("Shader.Create", R"({"Path": "Rust.material"})"), "has to end in .shader"));
	CHECK(Has(FailureOf("Shader.Create", R"({"Path": "Rust.shader"})"), "Rust.shader"));
}

TEST_CASE_FIXTURE(ShaderFixture, "An agent reads whether a shader works, and where not")
{
	const std::string material =
		Run("Asset.Create", R"({"Path": "Rust.material", "Values": {"Shader": ")" + Shader + "\"}}")
			.Find("Asset")
			->AsString();
	Json read = Do("Shader.Read", R"("WithCode": true)");
	CHECK(read.Find("Works")->AsBool());
	CHECK(read.Find("Problems")->AsArray().empty());
	CHECK(Has(read.Find("Code")->AsString(), "void FillSurface("));
	REQUIRE(read.Find("Materials")->AsArray().size() == 1);
	CHECK(read.Find("Materials")->AsArray()[0].AsString() == material);

	Do("Shader.Add",
		R"("Nodes": [{"Id": 7, "Kind": "Expression", "Code": "a +"}], "Wires": [[7, "Vector", 1, "BaseColor"]])");
	read = Do("Shader.Read", R"("WithCode": false)");
	CHECK_FALSE(read.Find("Works")->AsBool());
	CHECK_FALSE(read.Find("Code"));
	REQUIRE(!read.Find("Problems")->AsArray().empty());
	CHECK(read.Find("Problems")->AsArray()[0].Find("Node")->AsReal() == 7);
}

TEST_CASE_FIXTURE(ShaderFixture, "A shader can begin as the nodes of a material")
{
	const std::string material =
		Run("Asset.Create", R"({"Path": "Red.material", "Values": {"Color": [1, 0, 0, 1], "Roughness": 0.25}})")
			.Find("Asset")
			->AsString();
	Shader = Run("Shader.Create", R"({"Path": "Red.shader", "From": ")" + material + "\"}").Find("Asset")->AsString();
	CHECK(InputOf(Graph().Output(), 0) == vec3(1, 0, 0));
	CHECK(Graph().Output().Values.Find("Roughness")->AsReal() == 0.25);
}

TEST_CASE_FIXTURE(ShaderFixture, "The kinds of nodes tell how to use them")
{
	CHECK(Run("Shader.Kinds").Find("Kinds")->AsArray().size() == static_cast<size_t>(ShaderNodeKind::Count));
	const Json mix = Run("Shader.Kinds", R"({"Kind": "Mix"})").Find("Kinds")->AsArray().at(0);
	CHECK(mix.Find("Choices")->Find("Blend")->AsArray()[0].AsString() == "Mix");
	CHECK(mix.Find("Inputs")->AsArray()[0].Find("Name")->AsString() == "Factor");
	CHECK(mix.Find("Inputs")->AsArray()[0].Find("Standard")->AsReal() == 0.5);
}

TEST_CASE("Nodes are put into columns without lying on each other")
{
	ShaderGraph graph;
	const auto add = [&](ShaderNodeKind kind)
	{
		ShaderNode node = MakeShaderNode(kind);
		node.Id = graph.FreeId();
		graph.Nodes.push_back(node);
		return node.Id;
	};
	graph.Find(1)->Position = vec2(700, 100);
	const uint32_t noise = add(ShaderNodeKind::NoiseTexture), ramp = add(ShaderNodeKind::ColorRamp),
				   math = add(ShaderNodeKind::Math), alone = add(ShaderNodeKind::Value);
	graph.Find(math)->IsFolded = true;
	REQUIRE(graph.Connect({noise, "Factor", ramp, "Factor"}).IsOk());
	REQUIRE(graph.Connect({noise, "Factor", math, "A"}).IsOk());
	REQUIRE(graph.Connect({ramp, "Color", 1, "BaseColor"}).IsOk());
	REQUIRE(graph.Connect({math, "Value", 1, "Roughness"}).IsOk());
	ArrangeNodes(graph);
	CHECK(graph.Find(1)->Position == vec2(700, 100));
	const auto rightOf = [&](uint32_t id)
	{ return graph.Find(id)->Position.x + ShapeOf(graph, *graph.Find(id)).Size.x; };
	CHECK(rightOf(ramp) < 700);
	CHECK(rightOf(math) == rightOf(ramp));
	CHECK(rightOf(alone) == rightOf(ramp));
	CHECK(rightOf(noise) < graph.Find(ramp)->Position.x);
	for (const ShaderNode& a : graph.Nodes)
		for (const ShaderNode& b : graph.Nodes)
			if (a.Id < b.Id)
			{
				const vec2 low = max(a.Position, b.Position);
				const vec2 high = min(a.Position + ShapeOf(graph, a).Size, b.Position + ShapeOf(graph, b).Size);
				CHECK_FALSE((low.x < high.x && low.y < high.y));
			}

	// Only some of them: the others stay.
	const ShaderGraph before = graph;
	const uint32_t two[] = {noise, ramp};
	graph.Find(noise)->Position = vec2(0);
	ArrangeNodes(graph, two);
	CHECK(graph.Find(ramp)->Position == before.Find(ramp)->Position);
	CHECK(graph.Find(math)->Position == before.Find(math)->Position);
	CHECK(rightOf(noise) < graph.Find(ramp)->Position.x);
}

TEST_SUITE_END();
