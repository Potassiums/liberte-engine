#include "Editor/ShaderGraph/ShaderMaker.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Log.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Render/NodePictures.h"
#include "Engine/ShaderGraph/ShaderNodes.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>

using namespace Engine;
using Engine::Editor::ShaderMaker;
using Tests::CheckAgainstReference;
using Tests::Stage;

namespace
{

struct GraphStage : Stage // With the editor's compiler.
{
	explicit GraphStage(std::initializer_list<const char*> folders = {})
		: Stage(folders),
		  Maker(Assets)
	{
		Renderer->TakeShadersFrom(Maker);
	}
	~GraphStage() { Renderer.reset(); } // It asks the other one.

	AssetId AddShader(const std::string& name, const ShaderGraph& graph)
	{
		AnyValue content(TypeOf<ShaderGraph>());
		*static_cast<ShaderGraph*>(content.Data()) = graph;
		const std::string file = name + ".shader";
		if (const AssetEntry* there = Assets.FindFile(file))
		{
			REQUIRE(Assets.WriteValues(there->Id, content).IsOk());
			return there->Id;
		}
		const Result<AssetId> made = Assets.Create(file, content);
		REQUIRE_MESSAGE(made.IsOk(), made.GetError().Describe());
		return *made;
	}
	Image Drawn(uvec2 size = {640, 360})
	{
		Maker.Finish();
		return Picture(size);
	}

	ShaderMaker Maker;
};

uint32_t Add(ShaderGraph& graph, ShaderNodeKind kind, std::initializer_list<Json::Member> values = {})
{
	ShaderNode node = MakeShaderNode(kind);
	node.Id = graph.FreeId();
	for (const Json::Member& value : values)
		node.Values.Set(value.Name, value.Value);
	graph.Nodes.push_back(std::move(node));
	return graph.Nodes.back().Id;
}

void Wire(ShaderGraph& graph, uint32_t from, const char* output, uint32_t to, const char* input)
{
	const Result<void> good = graph.Connect({from, output, to, input});
	REQUIRE_MESSAGE(good.IsOk(), good.GetError().Describe());
}

int LargestDifference(const Image& a, const Image& b)
{
	int largest = 0;
	for (size_t i = 0; i < a.Pixels.size(); i++)
		largest = std::max(largest, std::abs(int(a.Pixels[i]) - int(b.Pixels[i])));
	return largest;
}

PostEffects Plain()
{
	PostEffects effects;
	effects.Tone = Tonemapper::None;
	effects.Bloom = 0;
	effects.Occlusion = 0;
	effects.AntiAliasing = false;
	return effects;
}

// A cube before the eye that shows its colour as it is.
void SetCube(Stage& stage, const Material& material)
{
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0)});
	stage.Look(vec3(0, 0, 3), vec3(0));
	stage.Put("Cube", "Cube", material, vec3(0));
}

std::array<int, 3> MiddleOf(const Image& image)
{
	const uint8_t* pixel = image.At(image.Width / 2 + 2, image.Height / 2 + 2);
	return {pixel[0], pixel[1], pixel[2]};
}

} // namespace

TEST_SUITE_BEGIN("Shaders");

TEST_CASE("The nodes of a material look like the material")
{
	GraphStage stage({"Showcase", "Skies"});
	stage.PutModel("Showcase/Showcase.gltf");
	stage.SetSky({.Texture = stage.Id("Skies/kloofendal_48d_partly_cloudy_puresky.hdr"), .Intensity = 0.5f});
	const Image before = stage.Picture();
	int count = 0;
	std::map<AssetId, AssetId> replaced;
	stage.Scene->Each<MeshRenderer>(
		[&](Entity, MeshRenderer& renderer)
		{
			const std::shared_ptr<const Mesh> mesh = *stage.Assets.Load<Mesh>(renderer.Mesh);
			renderer.Materials.resize(mesh->Parts.size());
			for (size_t i = 0; i < mesh->Parts.size(); i++)
			{
				const AssetId old = renderer.Materials[i] ? renderer.Materials[i] : mesh->Parts[i].Material;
				AssetId& now = replaced[old];
				if (!now)
				{
					const std::string name = "Nodes" + std::to_string(count++);
					Material material = **stage.Assets.Load<Material>(old);
					ShaderGraph graph = ShaderGraphOf(material);
					// What is painted on the corners of a mesh is not in its material, and so not in its nodes either.
					if (stage.Assets.Find(old)->Name == "Clay")
					{
						const Json base = *graph.Output().Values.Find("BaseColor");
						const uint32_t painted = Add(graph, ShaderNodeKind::VertexColor),
									   mix = Add(graph, ShaderNodeKind::Mix,
										   {{"Blend", "Multiply"}, {"Factor", 1}, {"B", base}});
						Wire(graph, painted, "Color", mix, "A");
						Wire(graph, mix, "Color", 1, "BaseColor");
					}
					material.Shader = stage.AddShader(name, graph);
					now = stage.Add(name, material);
				}
				renderer.Materials[i] = now;
			}
		});
	REQUIRE(count >= 5);
	const Image after = stage.Drawn();
	// All of it: colours, normal maps, holes with their shadows, glass, glow, both sides, and mirrored things.
	CHECK_EQ(CheckAgainstReference("Showcase", after, stage.WithTextures()), "");
	CHECK_LE(LargestDifference(before, after), 12);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Materials out of nodes alone")
{
	GraphStage stage;
	stage.Put("Floor", "Plane", {.Color = vec4(0.4f, 0.4f, 0.4f, 1), .Roughness = 0.9f}, vec3(0), vec3(0), vec3(20));
	const auto put = [&](const char* name, const char* shape, const ShaderGraph& graph, vec3 position,
						 MaterialMode mode = MaterialMode::Opaque)
	{
		Material material{.Mode = mode};
		material.Shader = stage.AddShader(name, graph);
		stage.Put(name, shape, material, position, vec3(0, 30, 0));
	};
	ShaderGraph rust; // Two colours by a noise, rough where it is brown, and bumpy.
	{
		const uint32_t place = Add(rust, ShaderNodeKind::TextureCoordinate);
		const uint32_t noise = Add(rust, ShaderNodeKind::NoiseTexture, {{"Scale", 4}, {"Detail", 5}});
		const uint32_t ramp = Add(rust, ShaderNodeKind::ColorRamp);
		rust.Find(ramp)->Stops = {{0.45f, vec4(0.6f, 0.62f, 0.65f, 1)}, {0.55f, vec4(0.35f, 0.1f, 0.03f, 1)}};
		const uint32_t metal =
			Add(rust, ShaderNodeKind::MapRange, {{"FromMin", 0.45f}, {"FromMax", 0.55f}, {"ToMin", 1}, {"ToMax", 0}});
		const uint32_t rough = Add(rust, ShaderNodeKind::MapRange,
			{{"FromMin", 0.45f}, {"FromMax", 0.55f}, {"ToMin", 0.25f}, {"ToMax", 0.95f}});
		const uint32_t bump = Add(rust, ShaderNodeKind::Bump, {{"Distance", 0.05f}});
		Wire(rust, place, "Object", noise, "Vector");
		Wire(rust, noise, "Factor", ramp, "Factor");
		Wire(rust, noise, "Factor", metal, "Value");
		Wire(rust, noise, "Factor", rough, "Value");
		Wire(rust, noise, "Factor", bump, "Height");
		Wire(rust, ramp, "Color", 1, "BaseColor");
		Wire(rust, metal, "Value", 1, "Metallic");
		Wire(rust, rough, "Value", 1, "Roughness");
		Wire(rust, bump, "Normal", 1, "Normal");
	}
	put("Rust", "Sphere", rust, vec3(-2.4f, 0.5f, 0));
	ShaderGraph tiles;
	{
		const uint32_t checker = Add(tiles, ShaderNodeKind::CheckerTexture,
			{{"Scale", 4}, {"Color1", Json::MakeArray({0.8f, 0.8f, 0.75f})},
				{"Color2", Json::MakeArray({0.02f, 0.1f, 0.12f})}});
		Wire(tiles, checker, "Color", 1, "BaseColor");
		tiles.Find(1)->Values.Set("Roughness", 0.15f);
	}
	put("Tiles", "Cube", tiles, vec3(-1.2f, 0.5f, 0));
	ShaderGraph cells; // Holes where the cells' middles are.
	{
		const uint32_t voronoi = Add(cells, ShaderNodeKind::VoronoiTexture, {{"Scale", 6}});
		const uint32_t more = Add(cells, ShaderNodeKind::Math, {{"Operation", "GreaterThan"}, {"B", 0.3f}});
		Wire(cells, voronoi, "Distance", more, "A");
		Wire(cells, more, "Value", 1, "Alpha");
		cells.Find(1)->Values.Set("BaseColor", Json::MakeArray({0.7f, 0.5f, 0.1f}));
	}
	put("Cells", "Cube", cells, vec3(0, 0.5f, 0), MaterialMode::Cutout);
	ShaderGraph glow; // Brighter toward its edge.
	{
		const uint32_t fresnel = Add(glow, ShaderNodeKind::Fresnel, {{"IOR", 1.3f}});
		const uint32_t waves = Add(glow, ShaderNodeKind::WaveTexture, {{"Scale", 3}, {"Distortion", 1}});
		const uint32_t mix = Add(glow, ShaderNodeKind::Mix, {{"Blend", "Screen"}, {"Factor", 1}});
		Wire(glow, fresnel, "Factor", mix, "A");
		Wire(glow, waves, "Factor", mix, "B");
		Wire(glow, mix, "Color", 1, "Alpha");
		glow.Find(1)->Values.Set("BaseColor", Json::MakeArray({0.05f, 0.3f, 0.6f}));
		glow.Find(1)->Values.Set("EmissionColor", Json::MakeArray({0.1f, 0.5f, 1}));
		glow.Find(1)->Values.Set("EmissionStrength", 0.6f);
	}
	put("Glow", "Sphere", glow, vec3(1.2f, 0.5f, 0), MaterialMode::Transparent);
	ShaderGraph normals; // The world's X, Y and Z as colours.
	{
		const uint32_t geometry = Add(normals, ShaderNodeKind::Geometry),
					   own = Add(normals, ShaderNodeKind::Expression);
		normals.Find(own)->Code = "a * 0.5 + 0.5";
		Wire(normals, geometry, "Normal", own, "A");
		Wire(normals, own, "Vector", 1, "BaseColor");
	}
	put("Normals", "Cone", normals, vec3(2.4f, 0.5f, 0));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-40, 50, 0)));
	stage.Look(vec3(0.3f, 2.2f, 5), vec3(0, 0.45f, 0));
	CHECK_EQ(CheckAgainstReference("Shaders", stage.Drawn(), stage.WithTextures()), "");
	CHECK_FALSE(stage.Renderer->Statistics().HasMotion);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();

// A suite of its own: with AddressSanitizer the compiler takes so long that all of them are too much for one.
TEST_SUITE_BEGIN("ShaderChanges");

TEST_CASE("One shader for several materials, and one that moves")
{
	GraphStage stage;
	ShaderGraph graph;
	const uint32_t own = Add(graph, ShaderNodeKind::MaterialValues);
	Wire(graph, own, "Color", 1, "EmissionColor");
	graph.Find(1)->Values.Set("EmissionStrength", 1);
	graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({0, 0, 0}));
	Material material{.IsUnlit = true, .Color = vec4(1, 0, 0, 1)};
	material.Shader = stage.AddShader("Own", graph);
	SetCube(stage, material);
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{255, 0, 0});
	material.Color = vec4(0, 1, 0, 1);
	const AssetId green = stage.Add("Green", material);
	stage.Scene->TryGet<MeshRenderer>(stage.Find("Cube"))->Materials = {green};
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{0, 255, 0});
	CHECK_FALSE(stage.Maker.IsBusy());

	const uint32_t time = Add(graph, ShaderNodeKind::Time, {{"Speed", 0.5f}});
	Wire(graph, time, "Fraction", 1, "EmissionColor");
	stage.AddShader("Own", graph);
	stage.Maker.Finish();
	const auto at = [&](double seconds)
	{
		const Result<Image> image = stage.Renderer->Picture(GatherScene(*stage.Scene, stage.Renderer->Animations()),
			RenderView{.Eye = stage.Eye, .Clock = seconds, .Dither = false}, {64, 64});
		REQUIRE(image.IsOk());
		return MiddleOf(*image)[0];
	};
	CHECK(at(0) == 0);
	CHECK(at(1) == 188); // Half the light, as a screen shows it.
	CHECK(stage.Renderer->Statistics().HasMotion);
	CHECK(at(2) == 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Particles that are meshes give their colour to the nodes")
{
	GraphStage stage;
	SetCube(stage, {});
	ShaderGraph graph;
	const uint32_t painted = Add(graph, ShaderNodeKind::VertexColor);
	Wire(graph, painted, "Color", 1, "EmissionColor");
	graph.Find(1)->Values.Set("EmissionStrength", 1);
	graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({0, 0, 0}));
	Material material;
	material.Shader = stage.AddShader("Painted", graph);

	using Kind = ParticleModuleKind;
	ParticleEmitter one{.Loops = false, .Rate = ParticleNumber::Always(0), .Bursts = {{.Count = 1}}};
	one.Start = {MakeParticleModule(Kind::Life, LifeModule{ParticleNumber::Always(10)}),
		MakeParticleModule(Kind::Size, SizeModule{ParticleNumber::Always(1)}),
		MakeParticleModule(Kind::Color, ColorModule{ParticleColor::Always({1, 0, 1, 1})})};
	one.Look = {
		.Kind = ParticleDrawKind::Mesh, .Mesh = BuiltInMesh("Cube"), .Material = stage.Add("Painted", material)};
	const ParticleEffect effect{.Emitters = {one}};
	REQUIRE(MakeParticleEffectImporter().WriteContent(stage.Assets.Folder() / "One.particles", &effect).IsOk());
	REQUIRE(stage.Assets.Refresh().empty());
	const Entity cube = stage.Find("Cube");
	stage.Scene->Remove<MeshRenderer>(cube);
	stage.Scene->Add<ParticleSource>(cube, {.Effect = stage.Id("One.particles")});
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{255, 0, 255});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A shader that comes into the picture later has its numbers too")
{
	GraphStage stage;
	AssetId materials[2];
	for (int i = 0; i < 2; i++)
	{
		ShaderGraph graph;
		graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({i, 1, 0}));
		Material material{.IsUnlit = true};
		material.Shader = stage.AddShader(i == 0 ? "First" : "Second", graph);
		materials[i] = stage.Add(i == 0 ? "Green" : "Yellow", material);
	}
	SetCube(stage, {});
	stage.Scene->TryGet<MeshRenderer>(stage.Find("Cube"))->Materials = {materials[0]};
	for (const AssetId material : materials)
		stage.Maker.Of((*stage.Assets.Load<Material>(material))->Shader); // Both are compiled from the start.
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{0, 255, 0});
	// Nothing in the project changes from here on, as in a game that puts something new into its scene.
	stage.Scene->TryGet<MeshRenderer>(stage.Find("Cube"))->Materials = {materials[1]};
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{255, 255, 0});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What is shown while a shader is made, and when that fails")
{
	GraphStage stage;
	Log::SetEcho(false);
	ShaderGraph graph;
	graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({0, 0, 1}));
	Material material{.IsUnlit = true, .Color = vec4(1, 0, 0, 1)};
	material.Shader = stage.AddShader("Paint", graph);
	SetCube(stage, material);
	CHECK(MiddleOf(stage.Picture({64, 64})) == std::array{255, 0, 0}); // The material without it.
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{0, 0, 255});
	// A number is there at once.
	graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({0, 1, 0}));
	stage.AddShader("Paint", graph);
	CHECK(MiddleOf(stage.Picture({64, 64})) == std::array{0, 255, 0});

	// The last one that could be compiled stays.
	const uint32_t own = Add(graph, ShaderNodeKind::Expression);
	graph.Find(own)->Code = "nonsense";
	Wire(graph, own, "Vector", 1, "BaseColor");
	stage.AddShader("Paint", graph);
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{0, 255, 0});
	graph.Find(own)->Code = "float3(1, 1, 0)";
	stage.AddShader("Paint", graph);
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{255, 255, 0});

	// A game has only what was kept.
	Result<std::unique_ptr<SceneRenderer>> game = SceneRenderer::Create(*stage.Card, stage.Assets);
	REQUIRE(game.IsOk());
	const auto played = [&]
	{ return MiddleOf(*(*game)->Picture(GatherScene(*stage.Scene, (*game)->Animations()), stage.Eye, {64, 64})); };
	CHECK(played() == std::array{255, 255, 0});
	graph.Find(own)->Code = "nonsense";
	stage.AddShader("Paint", graph);
	game->reset();
	game = SceneRenderer::Create(*stage.Card, stage.Assets);
	const std::array<int, 3> missing = played();
	CHECK((missing == std::array{255, 0, 255} || missing[1] == 0));
	Log::SetEcho(true);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What comes out of single nodes is drawn into squares of one texture")
{
	GraphStage stage;
	ShaderGraph graph;
	const uint32_t place = Add(graph, ShaderNodeKind::TextureCoordinate),
				   paint = Add(graph, ShaderNodeKind::Color, {{"Color", Json::MakeArray({0, 1, 0})}}),
				   own = Add(graph, ShaderNodeKind::MaterialValues), time = Add(graph, ShaderNodeKind::Time);
	const AssetId material = stage.Add("Red", {.Color = vec4(1, 0, 0, 1)});
	nvrhi::IDevice* device = stage.Card->Nvrhi();
	const nvrhi::TextureHandle texture = device->createTexture(nvrhi::TextureDesc()
			.setWidth(128)
			.setHeight(64)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(texture));
	const nvrhi::CommandListHandle commands = device->createCommandList();
	const auto draw = [&](std::initializer_list<uint32_t> nodes, AssetId of, double clock)
	{
		std::vector<WrittenShader> written;
		std::vector<Editor::ShaderOutcome> made;
		for (const uint32_t node : nodes)
		{
			written.push_back(WriteShader(graph, {node, 0}));
			made.push_back(Editor::CompileGraph("NodePicture.hlsl", "PicturePixel", written.back()));
			REQUIRE(made.back().Problems.empty());
		}
		std::vector<NodePicture> pictures;
		for (uint32_t i = 0; i < written.size(); i++)
			pictures.push_back(
				{.Code = made[i].Code, .Graph = &graph, .Written = &written[i], .Corner = {i * 32, 16}, .Size = 32});
		commands->open();
		commands->clearTextureFloat(texture, nvrhi::AllSubresources, nvrhi::Color(0, 0, 1, 1));
		stage.Renderer->DrawNodes(commands, target, pictures, of, clock);
		commands->close();
		device->executeCommandList(commands);
		return stage.Card->ReadBack(texture).Take();
	};
	const auto at = [](const Image& image, uint32_t x, uint32_t y)
	{ return std::array<int, 3>{image.At(x, y)[0], image.At(x, y)[1], image.At(x, y)[2]}; };

	const Image image = draw({place, paint, own}, material, 0);
	// The place on the mesh, from the upper left corner on: 1.5 / 32 is 61 of 255 on a screen, and 30.5 / 32 is 250.
	CHECK(at(image, 1, 17) == std::array{61, 61, 0});
	CHECK(at(image, 30, 17) == std::array{250, 61, 0});
	CHECK(at(image, 1, 46) == std::array{61, 250, 0});
	CHECK(at(image, 40, 30) == std::array{0, 255, 0});
	CHECK(at(image, 80, 30) == std::array{255, 0, 0}); // Of the material it is shown for.
	for (const auto& [x, y] : {std::pair{0u, 15u}, {0u, 48u}, {96u, 30u}})
		CHECK(at(image, x, y) == std::array{0, 0, 255}); // Nothing beside the squares.

	// For a shader without a material, everything a material has of its own is plain.
	CHECK(at(draw({own}, stage.AddShader("Alone", graph), 0), 10, 30) == std::array{255, 255, 255});
	CHECK(at(draw({time}, material, 0), 10, 30) == std::array{0, 0, 0});
	CHECK(at(draw({time}, material, 3), 10, 30) == std::array{255, 255, 255});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("The line around something follows the holes that nodes make")
{
	GraphStage stage;
	ShaderGraph graph;
	const uint32_t place = Add(graph, ShaderNodeKind::TextureCoordinate),
				   parts = Add(graph, ShaderNodeKind::SeparateXyz);
	const uint32_t left = Add(graph, ShaderNodeKind::Math, {{"Operation", "LessThan"}, {"B", 0}});
	Wire(graph, place, "Object", parts, "Vector");
	Wire(graph, parts, "X", left, "A");
	Wire(graph, left, "Value", 1, "Alpha");
	Material material{.Mode = MaterialMode::Cutout, .IsUnlit = true};
	material.Shader = stage.AddShader("Half", graph);
	SetCube(stage, material);
	stage.Maker.Finish();
	RenderView view{.Eye = stage.Eye, .Dither = false};
	view.Overlay.MainOutlined = {stage.Find("Cube")};
	const Result<Image> image =
		stage.Renderer->Picture(GatherScene(*stage.Scene, stage.Renderer->Animations()), view, {128, 128});
	REQUIRE(image.IsOk());
	const auto blueAt = [&](uint32_t x) { return int(image->At(x, 64)[2]) - int(image->At(x, 64)[0]); };
	int edge = 0; // In the middle of the cube, where the half that is there ends.
	for (uint32_t x = 60; x < 70; x++)
		edge = std::max(edge, blueAt(x));
	CHECK_GT(edge, 60);
	CHECK_LT(blueAt(100), 10);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
