#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"
#include "Engine/Reflect/Value.h"
#include "Unit/GltfMaker.h"

#include <doctest/doctest.h>

#include <numeric>
#include <random>

using namespace Engine;
using Tests::Arm;
using Tests::GltfMaker;
using Tests::Opened;

TEST_SUITE_BEGIN("Animation");

namespace
{

float DegreesBetween(quat a, quat b)
{
	const quat difference = glm::conjugate(a) * b;
	return glm::degrees(
		2 * std::atan2(glm::length(vec3(difference.x, difference.y, difference.z)), std::abs(difference.w)));
}

} // namespace

// --- glTF ---

TEST_CASE("A glTF file gives a skeleton, a mesh that is bound to it and clips")
{
	Opened file(Arm().AsBinary());
	const auto skeleton = file.Load<Skeleton>("Skeleton");
	REQUIRE_EQ(skeleton->Joints.size(), 3);
	CHECK_EQ(skeleton->Joints[0].Name, "Armature");
	CHECK_EQ(skeleton->Joints[1].Parent, 0);
	CHECK_EQ(skeleton->Joints[2].Name, "Upper");
	CHECK_EQ(skeleton->Joints[2].Parent, 1);
	CHECK_EQ(skeleton->Joints[2].Rest.Position, vec3(0, 1, 0));
	CHECK_EQ(skeleton->Find("Upper"), 2);
	CHECK_EQ(skeleton->Find("Lowest"), -1);

	const auto mesh = file.Load<Mesh>("Sleeve");
	REQUIRE_EQ(mesh->SkinJoints.size(), 2);
	CHECK_EQ(mesh->SkinJoints[1].Name, "Upper");
	CHECK_EQ(mesh->SkinJoints[1].JointFromMesh[3], vec4(0, -1, 0, 1));
	REQUIRE_EQ(mesh->Skin.size(), 3);
	for (const VertexSkin& skin : mesh->Skin)
		CHECK_EQ(std::accumulate(skin.Weights.begin(), skin.Weights.end(), 0), 65535);
	CHECK_EQ(mesh->Skin[0].Weights[0], doctest::Approx(49151).epsilon(0.001));
	CHECK_EQ(mesh->Skin[0].Joints[1], 1);
	// The tip follows only the upper joint, which sees it a metre above itself, and one corner a metre below.
	CHECK_EQ(mesh->Skin[2].Joints[0], 1);
	CHECK_EQ(mesh->SkinJoints[1].Box.Max.y, 1);
	CHECK_EQ(mesh->SkinJoints[1].Box.Min.y, -1);

	const auto model = file.Load<Model>("Thing");
	REQUIRE_EQ(model->Nodes.size(), 1); // Joints that carry nothing are no entities.
	CHECK_EQ(model->Nodes[0].Name, "Sleeve");
	CHECK_EQ(model->Nodes[0].Place.Position, vec3(0));
	CHECK_EQ(model->Skeleton, file.Find("Skeleton", "Skeleton"));
	REQUIRE_EQ(model->Animations.size(), 1);
	CHECK_EQ(model->Animations[0].Name, "Wave");
	CHECK_EQ(model->Animations[0].Clip, file.Find("Animation", "Wave"));
}

TEST_CASE("A clip from glTF begins with its first key, and is played between the keys")
{
	Opened file(Arm().AsBinary());
	const auto skeleton = file.Load<Skeleton>("Skeleton");
	const auto clip = file.Load<Animation>("Wave");
	CHECK_EQ(clip->Seconds, 2);
	CHECK_EQ(clip->Skeleton, file.Find("Skeleton", "Skeleton"));
	const std::vector<int> tracks = BindTracks(*clip, *skeleton);
	REQUIRE_EQ(tracks, std::vector<int>{-1, 1, 0});

	const auto at = [&](size_t joint, float seconds)
	{ return Sample(*clip, skeleton->Joints[joint], tracks[joint], seconds); };
	CHECK_EQ(ToEulerDegrees(at(2, 0.5f).Rotation).z, doctest::Approx(45));
	CHECK_EQ(at(2, 0.5f).Position, vec3(0, 1, 0)); // No keys for it: as in the skeleton.
	CHECK_EQ(at(1, 0.5f).Position.z, 0);           // STEP stays until the next key.
	CHECK_EQ(at(1, 1).Position.z, 4);
	CHECK_EQ(at(1, 1.99f).Position.z, 4);
	CHECK_EQ(at(1, 7).Position.z, 8);

	AnimationPlayer player(file.Assets);
	const Animator animator{.Skeleton = file.Find("Skeleton", "Skeleton"),
		.Motions = {{"Wave", {{file.Find("Animation", "Wave")}}}},
		.Playing = "Wave",
		.Start = 1};
	std::vector<mat4> places;
	REQUIRE(player.PlaceJoints(animator, places));
	const vec4 tip = places.at(2) * vec4(0, 1, 0, 1); // The upper joint is turned by 90 degrees.
	CHECK_EQ(tip.x, doctest::Approx(-1));
	CHECK_EQ(tip.y, doctest::Approx(1));
	CHECK_EQ(tip.z, doctest::Approx(4));
}

TEST_CASE("Cubic splines of glTF are followed")
{
	GltfMaker maker;
	maker.Add(std::vector<float>{0, 2}, "SCALAR", 5126);
	// For each key the slope before it, its value, the slope after it.
	maker.Add(std::vector<vec3>{{0, 0, 0}, {0, 0, 0}, {3, 0, 0}, {-1, 0, 0}, {1, 0, 0}, {0, 0, 0}}, "VEC3", 5126);
	maker.Set("scenes", R"([{"nodes": [0]}])");
	maker.Set("nodes", R"([{"name": "Ball"}])");
	maker.Set("animations", R"([{"samplers": [{"input": 0, "output": 1, "interpolation": "CUBICSPLINE"}],
		"channels": [{"sampler": 0, "target": {"node": 0, "path": "translation"}}]}])");
	Opened file(maker.AsBinary());
	const auto clip = file.Load<Animation>("Animation");
	const AnimationChannel<vec3>& channel = clip->Tracks.at(0).Position;
	CHECK_GT(channel.Rate, 0);
	for (const float t : {0.0f, 0.25f, 0.5f, 0.8f, 1.0f})
	{
		const float t2 = t * t, t3 = t2 * t;
		CHECK_EQ(channel.At(t * 2).x,
			doctest::Approx((t3 - 2 * t2 + t) * 2 * 3 + (3 * t2 - 2 * t3) * 1 + (t3 - t2) * 2 * -1).epsilon(0.001));
	}
}

TEST_CASE("Joints whose names repeat get a number")
{
	GltfMaker maker = Arm();
	maker.Set("nodes", R"([{"name": "Bone", "children": [1, 3]},
		{"name": "Bone", "children": [2]}, {"name": "Bone", "translation": [0, 1, 0]},
		{"name": "Sleeve", "mesh": 0, "skin": 0}])");
	Opened file(maker.AsBinary());
	const auto skeleton = file.Load<Skeleton>("Skeleton");
	CHECK_EQ(skeleton->Joints[1].Name, "Bone 2");
	CHECK_EQ(skeleton->Joints[2].Name, "Bone 3");
	CHECK_EQ(file.Load<Mesh>("Sleeve")->SkinJoints[1].Name, "Bone 3");
	CHECK_EQ(file.Load<Animation>("Wave")->Tracks[0].Joint, "Bone 3");
}

TEST_CASE("Things that hang on a joint follow it")
{
	GltfMaker maker = Arm();
	maker.Set("cameras", R"([{"type": "perspective", "perspective": {"yfov": 1, "znear": 0.1}}])");
	maker.Set("nodes", R"([{"name": "Armature", "children": [1, 3], "translation": [0, 0, 7]},
		{"name": "Lower", "children": [2]}, {"name": "Upper", "translation": [0, 1, 0], "children": [4]},
		{"name": "Sleeve", "mesh": 0, "skin": 0},
		{"name": "Helmet", "camera": 0, "translation": [0, 0, 1], "children": [5]}, {"name": "Lens"}])");
	Opened file(maker.AsBinary());
	const auto model = file.Load<Model>("Thing");
	REQUIRE_EQ(model->Nodes.size(), 4);
	CHECK_EQ(model->Nodes[0].Name, "Upper");
	CHECK_EQ(model->Nodes[0].Joint, "Upper");
	CHECK_EQ(model->Nodes[0].Parent, -1);
	CHECK_EQ(model->Nodes[0].Place.Position, vec3(0, 1, 7));
	CHECK_EQ(model->Nodes[1].Name, "Helmet");
	CHECK_EQ(model->Nodes[1].Parent, 0);
	CHECK_EQ(model->Nodes[1].Joint, "");
	CHECK_EQ(model->Nodes[2].Parent, 1);
	CHECK_EQ(model->Nodes[3].Name, "Sleeve");
	CHECK_EQ(model->Nodes[3].Parent, -1);
}

TEST_CASE("More than four joints for a vertex: the strongest four")
{
	GltfMaker maker = Arm();
	const int joints = maker.Add(std::vector<uint8_t>{0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1}, "VEC4", 5121);
	const int weights =
		maker.Add(std::vector<vec4>{{0.1f, 0.2f, 0, 0}, {0.1f, 0.2f, 0, 0}, {0.1f, 0.2f, 0, 0}}, "VEC4", 5126);
	const int first = maker.Add(std::vector<vec4>(3, vec4(0.05f, 0.3f, 0.15f, 0.2f)), "VEC4", 5126);
	maker.Set("meshes", std::format(R"([{{"name": "Sleeve", "primitives": [{{"attributes": {{"POSITION": 0,
		"JOINTS_0": 1, "WEIGHTS_0": {}, "JOINTS_1": {}, "WEIGHTS_1": {}}}}}]}}])",
							first, joints, weights));
	Opened file(maker.AsBinary());
	const VertexSkin skin = file.Load<Mesh>("Sleeve")->Skin[0];
	CHECK_EQ(skin.Weights[0], doctest::Approx(0.3 / 0.85 * 65535).epsilon(0.001));
	CHECK_EQ(skin.Weights[3], doctest::Approx(0.15 / 0.85 * 65535).epsilon(0.001));
	CHECK_EQ(std::accumulate(skin.Weights.begin(), skin.Weights.end(), 0), 65535);
}

TEST_CASE("What is wrong with a skin or an animation is said")
{
	const auto failure = []<class T>(const char* list, const char* json, const char* name, T)
	{
		GltfMaker maker = Arm();
		maker.Set(list, json);
		return Opened(maker.AsBinary()).Failure<T>(name);
	};
	CHECK_EQ(failure("skins", R"([{"joints": [1, 9], "inverseBindMatrices": 3}])", "Sleeve", Mesh()),
		"a skin names the node 9, which is not in the scene");
	CHECK_EQ(failure("skins", R"([{"joints": [1, 2, 0], "inverseBindMatrices": 3}])", "Sleeve", Mesh()),
		"\"inverseBindMatrices\" has to have a matrix for each of the 3 joints");
	CHECK_EQ(failure("skins", R"([{"joints": [1]}])", "Sleeve", Mesh()), "a vertex follows joint 1 of 1");
	CHECK_EQ(failure("animations", R"([{"name": "Wave", "samplers": [{"input": 4, "output": 5}],
		"channels": [{"sampler": 3, "target": {"node": 2, "path": "rotation"}}]}])",
				 "Wave", Animation()),
		"there is no sampler 3: the animation has 1");
	CHECK_EQ(failure("animations", R"([{"name": "Wave", "samplers": [{"input": 4, "output": 5}],
		"channels": [{"sampler": 0, "target": {"node": 2, "path": "scale"}}]}])",
				 "Wave", Animation()),
		"a sampler has 3 times and 3 values of 4 numbers; it has to have 3 of 3");
	CHECK_EQ(failure("animations", R"([{"name": "Wave", "samplers": [{"input": 4, "output": 5, "interpolation": "X"}],
		"channels": [{"sampler": 0, "target": {"node": 2, "path": "rotation"}}]}])",
				 "Wave", Animation()),
		"\"interpolation\" has to be LINEAR, STEP or CUBICSPLINE, not X");
}

// --- channels ---

TEST_CASE("Channels find their keys, evenly spaced or not")
{
	for (const bool isEven : {true, false})
	{
		AnimationChannel<vec3> channel;
		for (int i = 0; i < 100; i++)
		{
			channel.Times.push_back(isEven ? static_cast<float>(i) / 30 : static_cast<float>(i * i) / 300);
			channel.Values.push_back(vec3(channel.Times.back() * 2, 1, 0));
		}
		channel.Finish();
		CHECK_EQ(channel.Rate, doctest::Approx(isEven ? 30 : 0));
		const float end = channel.Times.back();
		for (int i = -10; i < 1100; i++)
		{
			const float seconds = end * static_cast<float>(i) / 1000;
			CHECK_EQ(channel.At(seconds).x, doctest::Approx(std::clamp(seconds, 0.0f, end) * 2).epsilon(1e-4));
		}
	}
	AnimationChannel<quat> still{{0, 1, 2}, std::vector<quat>(3, quat(1, 0, 0, 0))};
	still.Finish();
	CHECK_EQ(still.Times.size(), 1);
	CHECK_EQ(still.At(1.5f), quat(1, 0, 0, 0));
}

// --- curves ---

TEST_CASE("Curves go as their keys say")
{
	Curve curve = {{.Seconds = 1, .Value = 10}, {.Seconds = 2, .Value = 20, .Way = KeyWay::Constant},
		{.Seconds = 3, .Value = 30, .Way = KeyWay::Curve}, {.Seconds = 4, .Value = 40}};
	CHECK_EQ(ValueAt(curve, 0, 5), 10);
	CHECK_EQ(ValueAt(curve, 1.5f, 5), 15);
	CHECK_EQ(ValueAt(curve, 2.9f, 5), 20);
	CHECK_EQ(ValueAt(curve, 3, 5), 30);
	CHECK_EQ(ValueAt(curve, 3.5f, 5), doctest::Approx(35).epsilon(0.05));
	CHECK_EQ(ValueAt(curve, 9, 5), 40);
	CHECK_EQ(ValueAt({}, 9, 5), 5);

	// Flat handles of a third of the way are the well-known soft step.
	Curve soft = {{.Seconds = 0, .Value = 0, .Way = KeyWay::Curve, .Out = HandleKind::Flat},
		{.Seconds = 1, .Value = 1, .In = HandleKind::Flat}};
	for (const float t : {0.1f, 0.3f, 0.5f, 0.9f})
		CHECK_EQ(ValueAt(soft, t, 0), doctest::Approx(t * t * (3 - 2 * t)).epsilon(1e-5));
	soft[0].Out = soft[1].In = HandleKind::Vector;
	CHECK_EQ(ValueAt(soft, 0.3f, 0), doctest::Approx(0.3));

	// Clamped handles never go beyond the keys beside them, however uneven those are.
	Curve steep = {{.Seconds = 0, .Value = 0, .Way = KeyWay::Curve}, {.Seconds = 1, .Value = 1, .Way = KeyWay::Curve},
		{.Seconds = 1.1f, .Value = 50, .Way = KeyWay::Curve}, {.Seconds = 3, .Value = 50}};
	float last = 0;
	for (int i = 0; i <= 300; i++)
	{
		const float value = ValueAt(steep, static_cast<float>(i) / 100, 0);
		CHECK_GE(value, last - 1e-4f);
		CHECK_LE(value, 50.0001f);
		last = value;
	}
}

TEST_CASE("Eased ways begin and end at their keys, slow where they are to be")
{
	const KeyWay ways[] = {KeyWay::Sinusoidal, KeyWay::Quadratic, KeyWay::Cubic, KeyWay::Quartic, KeyWay::Quintic,
		KeyWay::Exponential, KeyWay::Circular, KeyWay::Back, KeyWay::Bounce, KeyWay::Elastic};
	for (const KeyWay way : ways)
	{
		CAPTURE(way);
		const bool isDynamic = way >= KeyWay::Back;
		for (const KeyEase ease : {KeyEase::Automatic, KeyEase::In, KeyEase::Out, KeyEase::InOut})
		{
			CAPTURE(ease);
			CHECK_EQ(Eased(way, ease, 0), 0);
			CHECK_EQ(Eased(way, ease, 1), 1);
			float last = 0, low = 0, high = 1;
			for (int i = 1; i <= 2000; i++) // Without a jump, and always onwards if it is not to swing.
			{
				const float now = Eased(way, ease, static_cast<float>(i) / 2000);
				CHECK_LT(std::abs(now - last), 0.04f);
				if (!isDynamic)
					CHECK_GE(now, last - 1e-6f);
				last = now;
				low = std::min(low, now);
				high = std::max(high, now);
			}
			CHECK_EQ(low < -0.05f || high > 1.05f, way == KeyWay::Back || way == KeyWay::Elastic);
		}
		for (const float t : {0.1f, 0.35f, 0.5f, 0.8f})
		{
			CHECK_EQ(Eased(way, KeyEase::Out, t), doctest::Approx(1 - Eased(way, KeyEase::In, 1 - t)));
			CHECK_EQ(Eased(way, KeyEase::Automatic, t), Eased(way, isDynamic ? KeyEase::Out : KeyEase::In, t));
		}
		CHECK_EQ(Eased(way, KeyEase::InOut, 0.5f), doctest::Approx(0.5));
	}
	CHECK_EQ(Eased(KeyWay::Cubic, KeyEase::In, 0.5f), doctest::Approx(0.125));
	CHECK_EQ(Eased(KeyWay::Sinusoidal, KeyEase::In, 1.0f / 3), doctest::Approx(1 - std::sqrt(3.0) / 2));
	CHECK_EQ(Eased(KeyWay::Circular, KeyEase::In, 0.6f), doctest::Approx(0.2));
	// A ball that is dropped touches the ground at these times, and is a quarter as high after the first.
	for (const float touch : {1 / 2.75f, 2 / 2.75f, 2.5f / 2.75f})
		CHECK_EQ(Eased(KeyWay::Bounce, KeyEase::Out, touch), doctest::Approx(1).epsilon(1e-3));
	CHECK_EQ(Eased(KeyWay::Bounce, KeyEase::Out, 1.5f / 2.75f), doctest::Approx(0.75));

	// The stronger, the longer it waits.
	for (size_t i = 0; i < 5; i++)
		CHECK_GT(Eased(ways[i], KeyEase::In, 0.5f), Eased(ways[i + 1], KeyEase::In, 0.5f));
	Curve curve = {{.Seconds = 1, .Value = 10, .Way = KeyWay::Cubic, .Ease = KeyEase::Out}, {.Seconds = 3, .Value = 2}};
	CHECK_EQ(ValueAt(curve, 2, 0), doctest::Approx(3));
	CHECK_EQ(SetKey(curve, 2, 3).Ease, KeyEase::Out);
}

TEST_CASE("A key that is put into a curve laid by hand leaves it as it was")
{
	Curve curve = {
		{.Seconds = 0, .Value = 0, .Way = KeyWay::Curve, .Out = HandleKind::Free, .OutSeconds = 0.7f, .OutValue = 3},
		{.Seconds = 1,
			.Value = 1,
			.In = HandleKind::Aligned,
			.Out = HandleKind::Aligned,
			.InSeconds = -0.5f,
			.InValue = -2,
			.OutSeconds = 0.1f,
			.OutValue = 0.4f}};
	Curve cut = curve;
	const CurveKey& key = SetKey(cut, 0.4f, ValueAt(curve, 0.4f, 0));
	CHECK_EQ(key.Way, KeyWay::Curve);
	REQUIRE_EQ(cut.size(), 3);
	for (int i = 0; i <= 50; i++)
	{
		const float seconds = static_cast<float>(i) / 50;
		CHECK_EQ(ValueAt(cut, seconds, 0), doctest::Approx(ValueAt(curve, seconds, 0)).epsilon(1e-3));
	}
	// The same time again only changes the value.
	SetKey(cut, 0.4002f, 9);
	CHECK_EQ(cut.size(), 3);
	CHECK_EQ(cut[1].Value, 9);
	CHECK_EQ(RemoveKeys(cut, 0.3f, 0.5f), 1);
	CHECK_EQ(cut.size(), 2);
}

TEST_CASE("Baking gives what the curves say")
{
	AnimationCurves curves;
	curves.Seconds = 2;
	curves.Joints.push_back(
		{.Joint = "Arm", .RestPosition = {1, 2, 3}, .RestRotation = FromEulerDegrees({10, 20, 30})});
	JointCurves& joint = curves.Joints[0];
	joint.Position.X = {{0, 0, KeyWay::Curve}, {1, 5, KeyWay::Constant}, {2, 0}};
	joint.Position.Y = {{0.5f, 1, KeyWay::Elastic}, {1.5f, -1}};
	joint.Rotation.X = {{0, 0, KeyWay::Curve}, {2, 300}};
	joint.Rotation.Y = {{0, 0}, {1, -90, KeyWay::Constant}, {1.5f, 45}};
	const Animation clip = Bake(curves);
	REQUIRE_EQ(clip.Tracks.size(), 1);
	CHECK(clip.Tracks[0].Scale.IsEmpty());
	for (int i = 0; i <= 173; i++)
	{
		const float seconds = static_cast<float>(i) / 80;
		CAPTURE(seconds);
		const Placement expected = PlacementAt(joint, seconds);
		const vec3 position = clip.Tracks[0].Position.At(seconds);
		CHECK_LT(glm::distance(position, expected.Position), 0.005f);
		CHECK_EQ(position.z, doctest::Approx(3)); // No keys of its own: as it rests.
		CHECK_LT(DegreesBetween(clip.Tracks[0].Rotation.At(seconds), expected.Rotation), 0.2f);
	}
	CHECK_EQ(clip.Tracks[0].Position.At(1.999f).x, 5);
	CHECK_EQ(clip.Tracks[0].Position.At(2).x, 0);
}

TEST_CASE("A clip that becomes curves plays as before")
{
	std::mt19937 random(5);
	std::uniform_real_distribution<float> number(-1, 1);
	Animation clip;
	clip.Seconds = 3;
	clip.Events = {{0.5f, "Step"}};
	AnimationTrack& track = clip.Tracks.emplace_back();
	track.Joint = "Arm";
	track.Rest.Rotation = glm::normalize(quat(1, 0.4f, -0.2f, 0.7f));
	float seconds = 0;
	for (int i = 0; i < 40; i++)
	{
		track.Rotation.Times.push_back(seconds);
		track.Rotation.Values.push_back(
			glm::normalize(quat(number(random), number(random), number(random), number(random))));
		track.Position.Times.push_back(seconds);
		track.Position.Values.push_back({number(random), number(random), number(random)});
		seconds += 0.02f + std::abs(number(random)) * 0.1f;
		if (i % 7 == 3) // It stays, and jumps.
		{
			track.Position.Times.push_back(seconds);
			track.Position.Values.push_back(vec3(track.Position.Values.back()));
		}
	}
	const AnimationCurves curves = ToCurves(clip);
	CHECK_EQ(curves.Joints[0].Rotation.X.size(), 40);
	CHECK_EQ(curves.Joints[0].Position.X.size(), 40);
	CHECK_EQ(curves.Joints[0].Position.Y[3].Way, KeyWay::Constant);
	const Animation again = Bake(curves);
	CHECK_EQ(again.Events.size(), 1);
	for (int i = 0; i <= 1000; i++)
	{
		const float at = seconds * static_cast<float>(i) / 1000;
		CAPTURE(at);
		CHECK_LT(DegreesBetween(again.Tracks[0].Rotation.At(at), track.Rotation.At(at)), 0.05f);
		CHECK_LT(glm::distance(again.Tracks[0].Position.At(at), track.Position.At(at)), 1e-4f);
	}
}

TEST_CASE("Animation files hold the curves, short and readable")
{
	Opened file(Arm().AsBinary());
	const AssetImporter* importer = file.Assets.ImporterFor("Wave.animation");
	REQUIRE(importer);
	AnyValue content(*importer->Content);
	importer->MakeContent(file.Load<Animation>("Wave").get(), content.Data());
	AnimationCurves& curves = *static_cast<AnimationCurves*>(content.Data());
	curves.Find("Upper")->Rotation.Z[1].Way = KeyWay::Curve;
	curves.Events.push_back({0.25f, "Whoosh"});
	const Result<AssetId> made = file.Assets.Create("Wave.animation", content);
	REQUIRE_MESSAGE(made.IsOk(), made.GetError().Describe());
	const std::string text = *ReadTextFile(file.Folder / "Wave.animation");
	CHECK_NE(text.find("[1, 90, \"Curve\"]"), std::string::npos);
	CHECK_NE(text.find("[0, 0, \"Turn\"]"), std::string::npos);

	const std::shared_ptr<const Animation> clip = *file.Assets.Load<Animation>(*made);
	CHECK_EQ(clip->Seconds, 2);
	CHECK_EQ(clip->Events.at(0).Name, "Whoosh");
	const Result<AnyValue> read = file.Assets.ReadValues(*made);
	REQUIRE(read.IsOk());
	CHECK(AreEqual(*importer->Content, read->Data(), content.Data()));

	AnyValue wrong(*importer->Content, content.Data());
	const Result<void> set = SetFields(*importer->Content, wrong.Data(),
		*ReadJson(R"({"Joints[0].Rotation.X": [[0, 1], [2, 5], [1, 3]]})"), "Animation");
	REQUIRE_FALSE(set.IsOk());
	CHECK_NE(set.GetError().Message.find("[2] at 1 s comes after one at 2 s"), std::string::npos);
}

TEST_SUITE_END();
