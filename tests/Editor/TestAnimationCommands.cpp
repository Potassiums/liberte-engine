#include "Editor/FigureFixture.h"
#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("AnimationCommands");

TEST_CASE_FIXTURE(FigureFixture, "What is in a model with a skeleton is told")
{
	const Json model = Read(Model), mesh = Read(Parts.at("Mesh Mannequin")),
			   skeleton = Read(Parts.at("Skeleton Skeleton")), clip = Read(Parts.at("Animation Walk"));
	CHECK_EQ(model.Find("Facts")->Find("Skeleton")->AsString(), Parts.at("Skeleton Skeleton"));
	CHECK_EQ(model.Find("Facts")->Find("Animations")->AsArray().size(), 4);
	CHECK_EQ(mesh.Find("Facts")->Find("Joints")->AsInteger(), 60);
	const Json::Array& joints = skeleton.Find("Facts")->Find("Joints")->AsArray();
	REQUIRE_EQ(joints.size(), 60);
	CHECK(joints[0].Find("Parent")->IsNull());
	CHECK_EQ(joints[1].Find("Parent")->AsString(), "Hips");
	CHECK_EQ(clip.Find("Facts")->Find("Seconds")->AsReal(), doctest::Approx(1));

	const Json read = Run("Animation.Read", With(R"({"Animation": $1, "Most": 3})", {Parts.at("Animation Walk")}));
	CHECK_FALSE(read.Find("CanBeChanged")->AsBool());
	CHECK_EQ(read.Find("Joints")->AsArray().size(), 3);
	CHECK_GT(read.Find("Count")->AsInteger(), 40);
	CHECK_NE(FailureOf("Animation.SetKeys",
				 With(R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 0, 10]]})", {Parts.at("Animation Walk")}))
				 .find("the Animation 'Walk' is a part of Mannequin.glb and changes with that file only. Asset.Create"),
		std::string::npos);
	CHECK_NE(FailureOf("Animation.Read", With(R"({"Animation": $1})", {Model})).find("of the kind Model"),
		std::string::npos);
}

TEST_CASE_FIXTURE(FigureFixture, "A clip of a model becomes a file whose keys are changed and undone")
{
	const std::string walk = MakeClip("Clips/Walk.animation", Parts.at("Animation Walk"));
	const Json read = Read(walk);
	CHECK_FALSE(read.Find("Values")->Find("Joints")); // Those would be thousands of keys.
	CHECK_EQ(read.Find("Facts")->Find("Seconds")->AsReal(), doctest::Approx(1));
	const std::string before = Joint(walk, "Head");

	// A key between two others, on curves that turn together: the other two get one as well, and stay as they were.
	Run("Animation.SetKeys", With(R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 0.51, 40]]})", {walk}));
	const Json head = *ReadJson(Joint(walk, "Head"));
	const JointCurves old = *FromJson<JointCurves>(*ReadJson(before), "Head");
	const JointCurves now = *FromJson<JointCurves>(head, "Head");
	CHECK_EQ(now.Rotation.X.size(), old.Rotation.X.size() + 1);
	CHECK_EQ(now.Rotation.Y.size(), now.Rotation.X.size());
	CHECK_EQ(ValuesAt(now.Rotation, 0.51f, vec3(0)).x, doctest::Approx(40));
	CHECK_EQ(ValuesAt(now.Rotation, 0.51f, vec3(0)).y,
		doctest::Approx(ValuesAt(old.Rotation, 0.51f, vec3(0)).y).epsilon(0.001));
	Run("Edit.Undo");
	CHECK_EQ(Joint(walk, "Head"), before);
	Run("Edit.Redo");
	CHECK_EQ(Joint(walk, "Head"), WriteJson(head, JsonStyle::Compact));

	// All or none.
	const std::string failed = FailureOf("Animation.SetKeys",
		With(R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 0.2, 5], ["Haed", "Rotation.X", 0, 1]]})", {walk}));
	CHECK_NE(failed.find("Keys[1]: there is no joint 'Haed'. Did you mean 'Head'?"), std::string::npos);
	CHECK_EQ(Joint(walk, "Head"), WriteJson(head, JsonStyle::Compact));
	const auto failure = [&](const char* key)
	{ return FailureOf("Animation.SetKeys", With(std::format(R"({{"Animation": $1, "Keys": [{}]}})", key), {walk})); };
	CHECK_NE(failure(R"(["Head", "Turn.X", 0, 1])").find("there is no curve 'Turn.X'"), std::string::npos);
	CHECK_NE(
		failure(R"(["Head", "Rotation.X", 1.5, 1])").find("after the end of the animation at 1 s"), std::string::npos);
	CHECK_NE(failure(R"(["Head", "Rotation.X", 0, 1, "Smooth"])").find("one of Linear"), std::string::npos);
	CHECK_NE(failure(R"(["Head", "Scale.X", 0, 1, "Turn"])").find("only a Rotation"), std::string::npos);
	CHECK_NE(
		failure(R"(["Head", "Scale.X", 0, 1, "Cubic", "Slow"])").find("one of Automatic, In, Out"), std::string::npos);

	CHECK_GT(Run("Animation.RemoveKeys", With(R"({"Animation": $1, "Joint": "*Thumb*"})", {walk}))
				 .Find("Removed")
				 ->AsInteger(),
		0);
	CHECK_EQ(Joint(walk, "LeftThumb1"), "none");
	const Json removed = Run("Animation.RemoveKeys",
		With(R"({"Animation": $1, "Joint": "Head", "Curve": "Rotation.*", "From": 0.505, "To": 0.52})", {walk}));
	CHECK_EQ(removed.Find("Removed")->AsInteger(), 3);
}

TEST_CASE_FIXTURE(FigureFixture, "A locked clip refuses every change until it is unlocked")
{
	const std::string walk = MakeClip("Walk.animation", Parts.at("Animation Walk")), before = Joint(walk, "Head");
	const auto isLocked = [&]
	{ return Run("Animation.Read", With(R"({"Animation": $1, "Most": 0})", {walk})).Find("IsLocked")->AsBool(); };
	const auto isRefused = [&](const char* command, const char* arguments)
	{
		const std::string failure = FailureOf(command, With(arguments, {walk}));
		return failure.find("Walk is locked. Asset.Set with {\"IsLocked\": false}") != std::string::npos;
	};
	CHECK_FALSE(isLocked());
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"IsLocked": true}})", {walk}));
	CHECK(isLocked());
	CHECK(isRefused("Animation.SetKeys", R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 0.5, 40]]})"));
	CHECK(isRefused("Animation.SetCurves",
		R"({"Animation": $1, "Curves": [{"Joint": "Head", "Curve": "Position.Y", "Keys": [[0, 1]]}]})"));
	CHECK(isRefused("Animation.RemoveKeys", R"({"Animation": $1, "Joint": "Head"})"));
	CHECK(isRefused("Asset.Set", R"({"Asset": $1, "Values": {"Seconds": 3}})"));
	CHECK_EQ(Joint(walk, "Head"), before);

	Run("Edit.Undo"); // As any other change.
	CHECK_FALSE(isLocked());
	Run("Edit.Redo");
	CHECK(isLocked());
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"IsLocked": false, "Seconds": 3}})", {walk}));
	CHECK_FALSE(isLocked());
	Run("Animation.RemoveKeys", With(R"({"Animation": $1, "Joint": "Head"})", {walk}));
	CHECK_EQ(Joint(walk, "Head"), "none");
}

TEST_CASE_FIXTURE(FigureFixture, "A copy of a clip that was made here has the same keys, not what is played of them")
{
	const std::string walk = MakeClip("Walk.animation", Parts.at("Animation Walk"));
	Run("Animation.RemoveKeys", With(R"({"Animation": $1, "Joint": "Head"})", {walk}));
	Run("Animation.SetKeys", With(R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 0, 0, "Curve"],
		["Head", "Rotation.X", 0.5, 30, "Curve"], ["Head", "Rotation.X", 1, 0]]})",
								 {walk}));
	CHECK_EQ(Joint(MakeClip("Copy.animation", walk), "Head"), Joint(walk, "Head"));
}

TEST_CASE_FIXTURE(FigureFixture, "A key is eased, at the end that is asked for")
{
	const std::string walk = MakeClip("Walk.animation", Parts.at("Animation Walk"));
	Run("Animation.RemoveKeys", With(R"({"Animation": $1, "Joint": "Head"})", {walk}));
	Run("Animation.SetKeys", With(R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 0, 0, "Bounce", "InOut"],
		["Head", "Rotation.X", 1, 30, "Linear"]]})",
								 {walk}));
	const auto keys = [&]
	{ return WriteJson(*ReadJson(Joint(walk, "Head"))->Find("Rotation")->Find("X"), JsonStyle::Compact); };
	CHECK_NE(keys().find(R"("Bounce")"), std::string::npos);
	CHECK_NE(keys().find(R"("InOut"])"), std::string::npos);
	Run("Animation.SetKeys", With(R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 0, 5]]})", {walk}));
	CHECK_NE(keys().find(R"("InOut"])"), std::string::npos); // It goes on as it did.
}

TEST_CASE_FIXTURE(FigureFixture, "Whole curves are put in place of others, with their handles")
{
	const std::string walk = MakeClip("Walk.animation", Parts.at("Animation Walk"));
	const std::string before = Joint(walk, "Head"), neck = Joint(walk, "Neck");
	Run("Animation.SetCurves", With(R"({"Animation": $1, "Curves": [
		{"Joint": "Head", "Curve": "Rotation.X", "Keys": [[0, 0, "Curve", "Flat", "Free", 0, 0, 0.1, 5], [1, 30]]},
		{"Joint": "Head", "Curve": "Rotation.Y", "Keys": []}]})",
								   {walk}));
	const Json head = *ReadJson(Joint(walk, "Head"));
	CHECK_EQ(WriteJson(*head.Find("Rotation")->Find("X"), JsonStyle::Compact),
		R"([[0,0,"Curve","Flat","Free",0,0,0.1,5],[1,30]])");
	CHECK(head.Find("Rotation")->Find("Y")->AsArray().empty());
	CHECK_FALSE(head.Find("Rotation")->Find("Z")->AsArray().empty()); // It was not named.
	CHECK_EQ(Joint(walk, "Neck"), neck);
	Run("Edit.Undo");
	CHECK_EQ(Joint(walk, "Head"), before);

	const auto failure = [&](const char* curve)
	{
		return FailureOf(
			"Animation.SetCurves", With(std::format(R"({{"Animation": $1, "Curves": [{}]}})", curve), {walk}));
	};
	CHECK_NE(
		failure(R"({"Joint": "Head", "Curve": "Bend.X", "Keys": []})").find("Curves[0]: there is no curve 'Bend.X'"),
		std::string::npos);
	CHECK_NE(failure(R"({"Joint": "Head", "Curve": "Rotation.X", "Keys": [[0.5, 1], [0.2, 1]]})")
				 .find("Keys[1] at 0.2 s has to come after the one before it"),
		std::string::npos);
	CHECK_NE(failure(R"({"Joint": "Head", "Curve": "Position.X", "Keys": [[0.5, 1, "Turn"]]})").find("only a Rotation"),
		std::string::npos);
	CHECK_NE(failure(R"({"Joint": "Tail", "Curve": "Position.X", "Keys": [[0.5, 1]]})").find("no joint 'Tail'"),
		std::string::npos);
	CHECK_EQ(Joint(walk, "Head"), before);
}

TEST_CASE_FIXTURE(FigureFixture, "A clip is made from nothing")
{
	const std::string nod =
		Run("Asset.Create", With(R"({"Path": "Nod.animation", "Values": {"Skeleton": $1, "Seconds": 0.5,
				"Events": [{"Seconds": 0.25, "Name": "Nodded"}]}})",
								{Parts.at("Skeleton Skeleton")}))
			.Find("Asset")
			->AsString();
	Run("Animation.SetKeys", With(R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 0, 0, "Curve"],
		["Head", "Rotation.X", 0.25, 30], ["Head", "Rotation.X", 0.5, 0], ["Hips", "Position.Y", 0, 0.5]]})",
								 {nod}));
	const Json head = *ReadJson(Joint(nod, "Head"));
	CHECK_EQ(WriteJson(*head.Find("Rotation")->Find("X"), JsonStyle::Compact),
		R"([[0,0,"Curve"],[0.25,30,"Curve"],[0.5,0,"Curve"]])");
	// Position goes from how the joint rests, so that the two curves without keys leave it there.
	const JointCurves hips = *FromJson<JointCurves>(*ReadJson(Joint(nod, "Hips")), "Hips");
	CHECK_EQ(PlacementAt(hips, 0.2f).Position.y, 0.5f);
	CHECK_EQ(PlacementAt(hips, 0.2f).Position.x, hips.RestPosition.x);

	// Whole curves, and events that would come after the end.
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Joints[0].Rotation.X": [[0, 0], [0.5, 90]]}})", {nod}));
	CHECK_NE(FailureOf("Asset.Set", With(R"({"Asset": $1, "Values": {"Seconds": 0.1}})", {nod})).find("Nodded"),
		std::string::npos);
}

TEST_CASE_FIXTURE(FigureFixture, "A character that is placed plays, and what it does can be read")
{
	const std::string figure =
		Run("Model.Place", With(R"({"Model": $1, "Position": [5, 0, 0]})", {Model})).Find("Entity")->AsString();
	CHECK_EQ(Get<Animator>(figure).Playing, "Idle");
	CHECK_EQ(Get<Animator>(figure).Motions.size(), 4);
	const std::string step = MakeClip("Step.animation", Parts.at("Animation Walk"));
	Run("Asset.Set",
		With(
			R"({"Asset": $1, "Values": {"Events": [{"Seconds": 0.1, "Name": "Left"}, {"Seconds": 0.6, "Name": "Right"}]}})",
			{step}));
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Motions[1].Clips[0].Clip": $2,
				"Motions[3].Loops": false, "Motions[3].Next": "Walk", "Playing": "Wave"}})",
							 {figure, step}));
	const std::string sword = Run("Entity.Create", With(R"({"Name": "Sword", "Parent": $1, "Components":
		{"JointAttachment": {"Joint": "RightHand"}}})",
													   {figure}))
								  .Find("Entity")
								  ->AsString();

	const auto read = [&] { return Run("Animator.Read", With(R"({"Entity": $1, "Joints": "RightHand"})", {figure})); };
	const auto placeOf = [&](const std::string& entity)
	{
		const Json answer = Run("Entity.Read", With(R"({"Entities": [$1]})", {entity}));
		return WriteJson(*answer.Find("Entities")->AsArray()[0].Find("InWorld")->Find("Position"));
	};
	Json now = read();
	CHECK(now.Find("Tracks")->AsArray().empty());
	const std::string handAtFirst = WriteJson(*now.Find("Joints")->AsArray().at(0).Find("Position"));
	CHECK_EQ(placeOf(sword), handAtFirst);

	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 30})");
	now = read();
	CHECK_EQ(now.Find("Tracks")->AsArray().at(0).Find("Seconds")->AsReal(), doctest::Approx(0.5));
	CHECK_EQ(now.Find("Tracks")->AsArray().at(0).Find("Length")->AsReal(), doctest::Approx(2));
	CHECK_NE(WriteJson(*now.Find("Joints")->AsArray().at(0).Find("Position")), handAtFirst);
	CHECK_NE(placeOf(sword), handAtFirst);
	Run("Play.Step", R"({"Frames": 145})"); // Waving has ended after two seconds, and walking goes on for almost one.
	now = read();
	CHECK_EQ(now.Find("Playing")->AsString(), "Walk");
	const Json::Array& events = now.Find("Events")->AsArray();
	REQUIRE_EQ(events.size(), 2);
	CHECK_EQ(events[0].Find("Name")->AsString(), "Left");
	CHECK_EQ(events[1].Find("Motion")->AsString(), "Walk");
	const int64_t between = events[1].Find("Step")->AsInteger() - events[0].Find("Step")->AsInteger();
	CHECK_LE(std::abs(between - 30), 1); // Where a step begins just at an event, rounding decides.
	Run("Play.Stop");
	CHECK(read().Find("Tracks")->AsArray().empty());
	CHECK_NE(FailureOf("Animator.Read", With(R"({"Entity": $1})", {sword})).find("\"Sword\" has no Animator"),
		std::string::npos);
}

TEST_SUITE_END();
