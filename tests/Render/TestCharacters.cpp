#include "Engine/Game/Simulation.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"
#include "Unit/GltfMaker.h"

#include <doctest/doctest.h>

using namespace Engine;
using Tests::CheckAgainstReference;
using Tests::Stage;

TEST_SUITE_BEGIN("Characters");

namespace
{

constexpr const char* s_Mannequin = "Mannequin/Mannequin.glb";

void SetGround(Stage& stage)
{
	stage.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Roughness = 0.9f}, vec3(0), vec3(0), vec3(30));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-45, 40, 0)));
}

Animator& PutFigure(Stage& stage, vec3 position, const char* playing, float start = 0)
{
	const Entity figure = stage.PutModel(s_Mannequin);
	stage.Scene->TryGet<Transform>(figure)->Position = position;
	Animator& animator = *stage.Scene->TryGet<Animator>(figure);
	animator.Playing = playing;
	animator.Start = start;
	return animator;
}

} // namespace

TEST_CASE("A figure walks and runs")
{
	Stage stage({"Mannequin"});
	SetGround(stage);
	for (int i = 0; i < 5; i++)
	{
		PutFigure(stage, vec3(-2.4f + 1.2f * static_cast<float>(i), 0, 0), "Walk", 0.2f * static_cast<float>(i));
		PutFigure(stage, vec3(-3 + 1.5f * static_cast<float>(i), 0, -2.5f), "Run", 0.14f * static_cast<float>(i));
	}
	stage.Look(vec3(3, 1.9f, 3.7f), vec3(0.1f, 0.75f, -0.7f));
	const Image first = stage.Picture();
	CHECK_EQ(CheckAgainstReference("Walking", first), "");
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 10);
	CHECK_EQ(CheckAgainstReference("WalkingNormals", stage.Picture({640, 360}, RenderShow::Normals)), "");

	// More of them come and go, and the first are as they were.
	std::vector<Entity> more;
	for (int i = 0; i < 25; i++)
		more.push_back(stage.PutModel(s_Mannequin));
	CHECK_NE(stage.Picture().Pixels, first.Pixels);
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 35);
	for (const Entity entity : more)
		stage.Scene->Destroy(entity);
	CHECK_EQ(stage.Picture().Pixels, first.Pixels);

	// Those that nobody sees cost nothing.
	stage.Scene->Remove<DirectionalLight>(stage.Find("Sun"));
	stage.Look(vec3(0, 1, 5), vec3(0, 1, 10));
	stage.Picture({64, 64});
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Motions are blended by a speed and faded into each other")
{
	Stage stage({"Mannequin"});
	SetGround(stage);
	const auto clip = [&](const char* name) { return MotionClip{stage.Id(s_Mannequin, "Animation", name)}; };
	for (int i = 0; i < 3; i++)
	{
		Animator& animator = PutFigure(stage, vec3(-2.4f + 1.1f * static_cast<float>(i), 0, 0), "Move");
		Motion move{.Name = "Move", .Clips = {clip("Walk"), clip("Run")}, .Blend = 1.4f + 1.3f * static_cast<float>(i)};
		move.Clips[0].At = 1.4f;
		move.Clips[1].At = 4;
		animator.Motions.push_back(move);
	}
	// From standing to waving, at three times.
	for (int i = 0; i < 3; i++)
	{
		Animator& animator = PutFigure(stage, vec3(0.9f + 0.9f * static_cast<float>(i), 0, 0), "Idle");
		animator.FadeSeconds = 1;
		animator.Speed = 0.4f + 0.4f * static_cast<float>(i);
		animator.Motions.at(3).Loops = false;
		animator.Motions.at(3).Next = "Idle";
	}
	// A box that is held in a hand, below another entity to make it harder.
	Entity figure = Entity::None;
	stage.Scene->Each<Animator>([&](Entity entity, Animator&) { figure = entity; });
	const Entity turned = stage.Put("Turned", vec3(1, 2, 3), vec3(10, 20, 30), vec3(1), figure);
	const Entity hand = stage.Put("Hand", vec3(0), vec3(0), vec3(1), turned);
	stage.Scene->Add<JointAttachment>(hand, {"RightHand"});
	const Entity box = stage.Put("Box", "Cube", {.Color = vec4(0.7f, 0.1f, 0.05f, 1)}, vec3(-0.12f, -0.02f, 0.06f),
		vec3(0), vec3(0.05f, 0.05f, 0.4f));
	stage.Scene->SetParent(box, hand);

	std::vector<System> systems = MakeEngineSystems();
	systems.push_back({"Waver", "test", [](StepContext& context)
		{
			if (context.Step == 20)
				context.Content.Each<Animator>(
					[](Entity, Animator& animator)
					{
						if (animator.Playing == "Idle")
							animator.Playing = "Wave";
					});
		}});
	Simulation game(stage.Scene->Copy(), stage.Assets, ProjectSettings(), std::move(systems));
	for (int i = 0; i < 65; i++)
		game.Step();
	stage.Scene = game.Content().Copy();
	stage.Look(vec3(0.1f, 1.4f, 4.4f), vec3(0.1f, 0.9f, 0));
	CHECK_EQ(CheckAgainstReference("Motions", stage.Picture()), "");
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What joints move looks like what an entity moves")
{
	Stage stage({"Showcase"});
	Tests::GltfMaker plate;
	plate.Document.Set("extensionsUsed", Json::MakeArray({}));
	const mat4 bind = ToMatrix({vec3(0.3f, -0.2f, 0.1f), FromEulerDegrees({20, -35, 60}), vec3(1)});
	plate.Add(std::vector<vec3>{{-1, 1, 0}, {-1, -1, 0}, {1, -1, 0}, {1, 1, 0}}, "VEC3", 5126);
	plate.Add(std::vector<vec3>(4, vec3(0, 0, 1)), "VEC3", 5126);
	plate.Add(std::vector<vec2>{{0, 0}, {0, 1}, {1, 1}, {1, 0}}, "VEC2", 5126);
	plate.Add(std::vector<vec4>{{1, 1, 1, 1}, {1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}}, "VEC4", 5126);
	plate.Add(std::vector<uint8_t>(16, 0), "VEC4", 5121);
	plate.Add(std::vector<vec4>(4, vec4(1, 0, 0, 0)), "VEC4", 5126);
	plate.Add(std::vector<uint16_t>{0, 1, 2, 0, 2, 3}, "SCALAR", 5123);
	plate.Add(std::vector<mat4>{bind}, "MAT4", 5126);
	plate.Set("meshes", R"([{"name": "Plate", "primitives": [{"indices": 6, "attributes":
		{"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2, "COLOR_0": 3, "JOINTS_0": 4, "WEIGHTS_0": 5}}]}])");
	plate.Set("skins", R"([{"joints": [1], "inverseBindMatrices": 7}])");
	plate.Set("scenes", R"([{"nodes": [0, 1]}])");
	const Placement rest{vec3(0.4f, 0.1f, -0.5f), FromEulerDegrees({-30, 50, 10}), vec3(1, 1.4f, 0.6f)};
	const quat& turn = rest.Rotation;
	plate.Set("nodes", std::format(R"([{{"name": "Plate", "mesh": 0, "skin": 0}}, {{"name": "Bone",
		"translation": [0.4, 0.1, -0.5], "rotation": [{}, {}, {}, {}], "scale": [1, 1.4, 0.6]}}])",
						   turn.x, turn.y, turn.z, turn.w));
	REQUIRE(WriteFile(stage.Folder / "Showcase/Plate.glb", plate.AsBinary()).IsOk());
	stage.Assets.Refresh();

	const Entity skinned = stage.PutModel("Showcase/Plate.glb");
	const Entity still = stage.Put("Still", rest.Position);
	*stage.Scene->TryGet<Transform>(still) = {rest.Position, rest.Rotation, rest.Scale};
	const Placement bound = FromMatrix(bind);
	const Entity mesh = stage.Scene->Create("Plate", still);
	stage.Scene->Add<Transform>(mesh, {bound.Position, bound.Rotation, bound.Scale});
	const AssetId plateMesh = stage.Id("Showcase/Plate.glb", "Mesh", "Plate");
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-20, 30, 0)));
	stage.Put("Wall", "Cube", {.Roughness = 1}, vec3(0, 0, -3), vec3(0), vec3(12, 12, 0.1f));
	stage.Look(vec3(0.5f, 0.5f, 5), vec3(0));

	for (const MaterialMode mode : {MaterialMode::Opaque, MaterialMode::Cutout, MaterialMode::Transparent})
	{
		CAPTURE(static_cast<int>(mode));
		Material material{.Color = vec4(1, 1, 1, 0.8f), .Roughness = 0.4f};
		material.Mode = mode;
		material.NormalTexture = stage.Id("Showcase/TileNormal.png");
		material.IsTwoSided = true;
		const MeshRenderer renderer{plateMesh, {stage.Add("Plate", material)}, true};
		*stage.Scene->TryGet<MeshRenderer>(stage.Scene->ChildrenOf(skinned)[0]) = renderer;
		stage.Scene->Remove<Animator>(skinned);
		const Image unmoved = stage.Picture();
		stage.Scene->Add<Animator>(skinned, {.Skeleton = stage.Id("Showcase/Plate.glb", "Skeleton", "Skeleton")});
		const Image moved = stage.Picture();
		CHECK_EQ(stage.Renderer->Statistics().Skinned, 1);
		*stage.Scene->TryGet<MeshRenderer>(stage.Scene->ChildrenOf(skinned)[0]) = {};
		stage.Scene->Add<MeshRenderer>(mesh, renderer);
		const Image expected = stage.Picture();
		CHECK_EQ(stage.Renderer->Statistics().Skinned, 0);
		stage.Scene->Remove<MeshRenderer>(mesh);

		const auto different = [&](const Image& one)
		{
			int count = 0;
			for (size_t i = 0; i < one.Pixels.size(); i++)
				count += std::abs(int(one.Pixels[i]) - int(expected.Pixels[i])) > 3;
			return count;
		};
		CHECK_LT(different(moved), 100); // Of 920,000: an edge may fall a hair to the side.
		CHECK_GT(different(unmoved), 50000);
	}

	// The file changes: the mesh and the skeleton that are drawn are the new ones.
	*stage.Scene->TryGet<MeshRenderer>(stage.Scene->ChildrenOf(skinned)[0]) = {plateMesh, {}, true};
	const Image before = stage.Picture();
	plate.Set("nodes", R"([{"name": "Plate", "mesh": 0, "skin": 0}, {"name": "Bone", "translation": [0, 0, -9]}])");
	REQUIRE(WriteFile(stage.Folder / "Showcase/Plate.glb", plate.AsBinary()).IsOk());
	stage.Assets.Refresh();
	CHECK_NE(stage.Picture().Pixels, before.Pixels);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
