#include "Editor/SessionFixture.h"
#include "Editor/ShaderGraph/NodeShaders.h"
#include "Editor/ShaderGraph/ShaderMaker.h"
#include "Engine/Assets/Material.h"
#include "Engine/Core/File.h"
#include "Engine/ShaderGraph/ShaderNodes.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <chrono>
#include <format>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

// All nodes there are, once for each thing that can be chosen in them, and all of it reaches the Output.
ShaderGraph Everything(bool isMuted, bool isOther)
{
	ShaderGraph graph;
	const auto add = [&](ShaderNode node)
	{
		node.Id = graph.FreeId();
		graph.Nodes.push_back(std::move(node));
		return graph.Nodes.back().Id;
	};
	const uint32_t noise = add(MakeShaderNode(ShaderNodeKind::NoiseTexture));
	uint32_t last = add(MakeShaderNode(ShaderNodeKind::Color));
	const auto use = [&](ShaderNode node)
	{
		const ShaderNodeInfo& info = InfoOf(node.Kind);
		node.IsMuted = isMuted;
		if (info.HasImage)
			node.Image = {7};
		for (size_t i = 0; i < info.Switches.size(); i++)
			node.Values.Set(info.Switches[i].Name, isOther);
		const uint32_t id = add(std::move(node));
		if (isOther) // Every input gets a wire, half of them one of another sort.
			for (size_t i = 0; i < info.Inputs.size(); i++)
				if (info.Inputs[i].HasPin)
					REQUIRE(graph.Connect({noise, i % 2 ? "Factor" : "Color", id, info.Inputs[i].Name}).IsOk());
		for (const ShaderSocket& output : info.Outputs)
		{
			const uint32_t sum = add(MakeShaderNode(ShaderNodeKind::Mix));
			graph.Find(sum)->Values.Set("Blend", "Add");
			REQUIRE(graph.Connect({last, "Color", sum, "A"}).IsOk());
			REQUIRE(graph.Connect({id, output.Name, sum, "B"}).IsOk());
			last = sum;
		}
	};
	for (size_t kind = 1; kind < static_cast<size_t>(ShaderNodeKind::Count); kind++)
	{
		const ShaderNode node = MakeShaderNode(static_cast<ShaderNodeKind>(kind));
		use(node);
		for (const ShaderChoice& choice : InfoOf(node.Kind).Choices)
			for (size_t i = 1; i < choice.Names.size(); i++)
			{
				ShaderNode other = node;
				other.Values.Set(choice.Name, choice.Names[i]);
				use(std::move(other));
			}
	}
	for (const ShaderSocket& input : InfoOf(ShaderNodeKind::Output).Inputs)
		REQUIRE(graph.Connect({last, "Color", 1, input.Name}).IsOk());
	return graph;
}

std::string FirstProblem(const ShaderGraph& graph, const ShaderOutcome& outcome)
{
	if (outcome.Problems.empty())
		return "none";
	const ShaderProblem& first = outcome.Problems[0];
	const ShaderNode* node = graph.Find(first.Node);
	return std::format("{} {}: {}", node ? NameOf(node->Kind) : "?", first.Node, first.Message);
}

struct ShaderFixture : SessionFixture
{
	Tests::TemporaryFolder Folder;

	ShaderFixture() { REQUIRE(Editor->CreateProject(Folder.Path() / "Game", "Game").IsOk()); }

	AssetId Make(const ShaderGraph& graph, const char* path = "Rust.shader")
	{
		AnyValue content(TypeOf<ShaderGraph>());
		*static_cast<ShaderGraph*>(content.Data()) = graph;
		const Result<AssetId> made = Editor->Assets().Create(path, content);
		REQUIRE_MESSAGE(made.IsOk(), made.GetError().Describe());
		return *made;
	}
	void Change(AssetId id, const ShaderGraph& graph)
	{
		AnyValue content(TypeOf<ShaderGraph>());
		*static_cast<ShaderGraph*>(content.Data()) = graph;
		REQUIRE(Editor->Assets().WriteValues(id, content).IsOk());
	}
};

} // namespace

TEST_SUITE_BEGIN("ShaderMaker");

TEST_CASE("Every node compiles with everything that can be chosen in it")
{
	for (const auto& [isMuted, isOther] : {std::pair(false, false), {false, true}, {true, true}})
	{
		CAPTURE(isMuted);
		CAPTURE(isOther);
		const ShaderGraph graph = Everything(isMuted, isOther);
		const ShaderOutcome outcome = CompileGraph("Graph.hlsl", "PrepassPixel", WriteShader(graph));
		CHECK(FirstProblem(graph, outcome) == "none");
		CHECK(outcome.Code.size() > 1000);
	}
}

TEST_CASE("A mistake in somebody's own code is told at its node")
{
	ShaderGraph graph;
	ShaderNode own = MakeShaderNode(ShaderNodeKind::Expression);
	own.Id = 5;
	own.Code = "float3 sum = a + b;\nreturn summ;";
	graph.Nodes.push_back(own);
	REQUIRE(graph.Connect({5, "Vector", 1, "BaseColor"}).IsOk());
	const WrittenShader written = WriteShader(graph);
	const ShaderOutcome outcome = CompileGraph("Graph.hlsl", "SurfacePixel", written);
	CHECK(outcome.Code.empty());
	REQUIRE(outcome.Problems.size() == 1);
	CHECK(outcome.Problems[0].Node == 5);
	CHECK(outcome.Problems[0].Message.find("summ") != std::string::npos);
	CHECK(written.NodeOfLine[static_cast<size_t>(outcome.Problems[0].Line) - 1] == 5);

	// What is on the disk is none of its business.
	graph.Find(5)->Code = "\n#include \"C:/Windows/win.ini\"\nreturn a;";
	CHECK(CompileGraph("Graph.hlsl", "SurfacePixel", WriteShader(graph)).Code.empty());
}

TEST_CASE_FIXTURE(ShaderFixture, "Shaders are compiled when they change and kept for the next time")
{
	const AssetId id = Make(ShaderGraph());
	ShaderMaker& maker = Editor->Shaders();
	CHECK(maker.Of(id).Is == CompiledShaders::State::Making);
	maker.Finish();
	REQUIRE(maker.Of(id).Is == CompiledShaders::State::Ready);
	const WrittenShader plain = WriteShader(ShaderGraph());
	const CompiledShaders::Answer answer = maker.Find(id, plain);
	REQUIRE(answer.Shader);
	for (const std::vector<std::byte>& stage : answer.Shader->Stages)
		CHECK(stage.size() > 500);
	// A game finds the same without the editor.
	CHECK(KeptShaders(Editor->Assets()).Find(id, plain).Is == CompiledShaders::State::Ready);

	// Another number needs no compiling.
	ShaderGraph graph;
	graph.Nodes[0].Values.Set("Roughness", 0.1f);
	Change(id, graph);
	const uint64_t revision = maker.Revision();
	maker.Poll();
	CHECK_FALSE(maker.IsBusy());
	CHECK(maker.Revision() == revision);

	// Another node does. Until it is done there is no answer.
	ShaderNode own = MakeShaderNode(ShaderNodeKind::Expression);
	own.Id = 2;
	graph.Nodes.push_back(own);
	REQUIRE(graph.Connect({2, "Vector", 1, "BaseColor"}).IsOk());
	Change(id, graph);
	maker.Poll();
	CHECK(maker.Find(id, WriteShader(graph)).Is == CompiledShaders::State::Making);
	maker.Finish();
	CHECK(maker.Find(id, WriteShader(graph)).Is == CompiledShaders::State::Ready);
	CHECK(maker.Revision() != revision);

	graph.Find(2)->Code = "nonsense";
	Change(id, graph);
	maker.Finish();
	const ShaderMaker::Report report = maker.Of(id);
	CHECK(report.Is == CompiledShaders::State::Failed);
	REQUIRE(report.Problems.size() == 1);
	CHECK(report.Problems[0].Node == 2);
	CHECK(maker.Find(id, WriteShader(graph)).Problem.starts_with("Rust.shader, node 2: "));

	// Back to what is kept: nothing to do, also for another editor.
	graph.Find(2)->Code = own.Code;
	ShaderMaker next(Editor->Assets());
	CHECK(next.Find(id, WriteShader(graph)).Is == CompiledShaders::State::Ready);
	CHECK_FALSE(next.IsBusy());
}

TEST_CASE("Single nodes are compiled for as long as somebody asks for them")
{
	NodeShaders shaders;
	std::vector<WrittenShader> written;
	for (const ShaderNodeKind kind : {ShaderNodeKind::NoiseTexture, ShaderNodeKind::CheckerTexture,
			 ShaderNodeKind::VoronoiTexture, ShaderNodeKind::WaveTexture})
	{
		ShaderGraph graph;
		ShaderNode node = MakeShaderNode(kind);
		node.Id = 2;
		graph.Nodes.push_back(std::move(node));
		written.push_back(WriteShader(graph, {2, 0}));
	}
	for (const WrittenShader& each : written)
		CHECK_FALSE(shaders.Find(each));
	CHECK_FALSE(shaders.Poll());
	// From here on only the first and the last are looked at.
	bool hasNews = false;
	for (int i = 0; i < 3000 && shaders.IsBusy(); i++)
	{
		shaders.Find(written[0]);
		shaders.Find(written[3]);
		hasNews |= shaders.Poll();
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	REQUIRE_FALSE(shaders.IsBusy());
	CHECK(hasNews);
	for (const size_t seen : {size_t(0), size_t(3)})
	{
		const ShaderOutcome* made = shaders.Find(written[seen]);
		REQUIRE(made);
		CHECK(made->Problems.empty());
		CHECK_FALSE(made->Code.empty());
	}
	CHECK_FALSE(shaders.IsBusy());
	CHECK_FALSE(shaders.Find(written[2])); // It was still waiting then, so it was never made.
	CHECK(shaders.IsBusy());
}

TEST_SUITE_END();
