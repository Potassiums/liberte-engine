#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Core/Log.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Game/Simulation.h"
#include "Engine/Render/PlaceModel.h"
#include "Engine/Render/RenderScene.h"
#include "Unit/GltfMaker.h"

#include <doctest/doctest.h>

using namespace Engine;

TEST_SUITE_BEGIN("Animator");

namespace
{

// The arm of the glTF tests, and clips that lift its lower joint evenly from one height to another.
struct Stage : Tests::Opened
{
	Stage()
		: Opened(Tests::Arm().AsBinary()),
		  Player(Assets)
	{
		Log::SetEcho(false);
		AddEngineComponents(Components);
		Character.Skeleton = Find("Skeleton", "Skeleton");
		Character.FadeSeconds = 0;
	}

	AssetId MakeClip(const std::string& name, float seconds, float from, float to,
		std::vector<AnimationEvent> events = {}, const char* joint = "Lower")
	{
		AnimationCurves curves{.Skeleton = Character.Skeleton, .Seconds = seconds, .Events = std::move(events)};
		JointCurves& moved = curves.Joints.emplace_back();
		moved.Joint = joint;
		moved.Position.Y = {{0, from}, {seconds, to}};
		const std::string path = name + ".animation";
		const Result<AssetId> made = Assets.Create(path, AnyValue(*Assets.ImporterFor(path)->Content, &curves));
		REQUIRE_MESSAGE(made.IsOk(), made.GetError().Describe());
		return *made;
	}
	Motion& AddMotion(const std::string& name, float seconds, float from, float to,
		std::vector<AnimationEvent> events = {}, bool loops = true)
	{
		const AssetId clip = MakeClip(name, seconds, from, to, std::move(events));
		return Character.Motions.emplace_back(Motion{.Name = name, .Clips = {{clip}}, .Loops = loops});
	}
	// How high the lower joint is.
	float Height()
	{
		std::vector<mat4> places;
		REQUIRE(Player.PlaceJoints(Character, places));
		return places[1][3].y;
	}
	void Advance(float seconds) { Player.Advance(Character, seconds, ++Step); }
	std::string TakeEvents()
	{
		std::string out;
		for (const MotionEvent& event : Character.Events)
			out += (out.empty() ? "" : " ") + event.Name;
		Character.Events.clear();
		return out;
	}
	std::string LastWarning() const
	{
		const std::vector<LogEntry> entries = Log::ReadAfter(FirstEntry);
		return entries.empty() ? "" : entries.back().Message;
	}

	ComponentRegistry Components;
	AnimationPlayer Player;
	Animator Character;
	uint64_t Step = 0;
	uint64_t FirstEntry = Log::LastNumber();
};

} // namespace

TEST_CASE_FIXTURE(Stage, "A motion is played and begins again")
{
	AddMotion("Lift", 2, 0, 4);
	CHECK_EQ(Height(), 0); // Told to play nothing, it stands as its skeleton does.
	Advance(1);
	CHECK(Character.Tracks.empty());
	Character.Playing = "Lift";
	Advance(0.5f);
	CHECK_EQ(Height(), doctest::Approx(1));
	Advance(1);
	CHECK_EQ(Height(), doctest::Approx(3));
	Advance(1);
	CHECK_EQ(Height(), doctest::Approx(1));
	Character.Speed = 0.5f;
	Character.Motions[0].Speed = 3;
	Advance(0.5f);
	CHECK_EQ(Height(), doctest::Approx(2.5));
	Character.Speed = 0;
	Advance(5);
	CHECK_EQ(Height(), doctest::Approx(2.5));
	Character.Play("Lift");
	Character.Speed = 1;
	Advance(0);
	CHECK_EQ(Height(), doctest::Approx(0));
}

TEST_CASE_FIXTURE(Stage, "Where it begins is seen before the game is played")
{
	AddMotion("Lift", 2, 0, 4);
	Character.Playing = "Lift";
	Character.Start = 2.5f;
	CHECK_EQ(Height(), doctest::Approx(1)); // Half a second into the second round.
	Advance(0.5f);
	CHECK_EQ(Height(), doctest::Approx(2));
	Character.Tracks.clear();
	Character.Motions[0].Loops = false;
	CHECK_EQ(Height(), doctest::Approx(4));
}

TEST_CASE_FIXTURE(Stage, "One that does not loop stays as it ended, or goes on to the next")
{
	AddMotion("Lift", 1, 0, 4, {}, false);
	AddMotion("Stay", 1, 7, 7);
	Character.Playing = "Lift";
	Advance(0.5f);
	Advance(5);
	CHECK_EQ(Height(), doctest::Approx(4));
	CHECK_EQ(Character.Playing, "Lift");
	Character.Motions[0].Next = "Stay";
	Character.Play("Lift");
	Advance(0.75f);
	CHECK_EQ(Character.Playing, "Lift");
	Advance(0.25f);
	CHECK_EQ(Character.Playing, "Stay");
	CHECK_EQ(Height(), doctest::Approx(4));
	Advance(0.1f);
	CHECK_EQ(Height(), doctest::Approx(7));
}

TEST_CASE_FIXTURE(Stage, "Naming another motion fades it in")
{
	AddMotion("Low", 1, 0, 0);
	AddMotion("High", 1, 8, 8);
	AddMotion("Middle", 1, 4, 4);
	Character.FadeSeconds = 0.4f;
	Character.Playing = "Low";
	Advance(0.1f);
	CHECK_EQ(Character.Tracks.size(), 1); // The first one needs no fading.
	Character.Playing = "High";
	for (const double share : {0.15625, 0.5, 0.84375, 1.0}) // Slow at both ends.
	{
		Advance(0.1f);
		CHECK_EQ(Height(), doctest::Approx(8 * share));
	}
	CHECK_EQ(Character.Tracks.size(), 1);

	// Changed again halfway: no jump.
	Character.Playing = "Low";
	Advance(0.2f);
	CHECK_EQ(Height(), doctest::Approx(4));
	Character.Playing = "High";
	Advance(0.0001f);
	CHECK_EQ(Height(), doctest::Approx(4).epsilon(0.01));
	CHECK_EQ(Character.Tracks.size(), 3);
	for (int i = 0; i < 20; i++) // Whatever is asked of it, it does not hoard.
	{
		Character.Playing = i % 2 ? "High" : "Middle";
		Advance(0.01f);
		CHECK_LE(Character.Tracks.size(), 4);
	}
	Advance(0.4f);
	CHECK_EQ(Height(), doctest::Approx(8));
}

TEST_CASE_FIXTURE(Stage, "A motion that is taken up again while it fades goes on where it is")
{
	AddMotion("Lift", 10, 0, 10);
	AddMotion("Low", 1, 0, 0);
	Character.FadeSeconds = 1;
	Character.Playing = "Lift";
	Advance(5);
	Character.Playing = "Low";
	Advance(0.5f);
	Character.Playing = "Lift";
	Advance(0.5f);
	CHECK_EQ(Character.Tracks.back().Phase, doctest::Approx(0.6));
	Advance(0.5f);
	CHECK_EQ(Height(), doctest::Approx(6.5));
}

TEST_CASE_FIXTURE(Stage, "Clips are blended by a parameter and kept in step")
{
	// Three clips of different lengths that all rise to their height at the end of a round.
	Motion move{.Name = "Move"};
	move.Clips = {{MakeClip("Run", 1, 0, 8), 6}, {MakeClip("Stand", 4, 0, 0), 0}, {MakeClip("Walk", 2, 0, 4), 2}};
	Character.Motions = {move};
	Character.Playing = "Move";
	const Motion& moving = Character.Motions[0];
	const auto blend = [&](float value)
	{
		Character.Motions[0].Blend = value;
		return Player.SecondsOf(Character, moving);
	};
	CHECK_EQ(blend(0), 4);
	CHECK_EQ(blend(-5), 4); // Beyond the last there is nothing to blend with.
	CHECK_EQ(blend(1), 3);
	CHECK_EQ(blend(2), 2);
	CHECK_EQ(blend(4), 1.5f);
	CHECK_EQ(blend(60), 1);

	blend(4);
	Advance(0.75f); // Half a round, for both of them.
	CHECK_EQ(Character.Tracks[0].Phase, doctest::Approx(0.5));
	CHECK_EQ(Height(), doctest::Approx(3));
	blend(1); // Another blend changes the speed, not how far through the round it is.
	CHECK_EQ(Height(), doctest::Approx(1));
	Advance(0.3f);
	CHECK_EQ(Character.Tracks[0].Phase, doctest::Approx(0.6));
}

TEST_CASE_FIXTURE(Stage, "Events come at their time, once each round")
{
	AddMotion("Walk", 1, 0, 1, {{0, "Left"}, {0.5f, "Right"}});
	Character.Playing = "Walk";
	int left = 0, right = 0;
	for (int i = 1; i <= 600; i++) // Ten rounds.
	{
		Advance(1.0f / 60);
		for (const MotionEvent& event : Character.Events)
		{
			CHECK_EQ(event.Step, Step);
			CHECK_EQ(event.Motion, "Walk");
			(event.Name == "Left" ? left : right)++;
			// Rounding may put it one step later, never earlier.
			const uint64_t due = event.Name == "Left" ? static_cast<uint64_t>(left - 1) * 60 + 1
													  : static_cast<uint64_t>(right - 1) * 60 + 31;
			CHECK_GE(event.Step + 1, due);
			CHECK_LE(event.Step, due + 1);
		}
		Character.Events.clear();
	}
	CHECK_GE(left, 10);
	CHECK_LE(left, 11);
	CHECK_EQ(right, 10);

	Character.Tracks.clear();
	Advance(2.25f); // A step longer than the clip.
	CHECK_EQ(TakeEvents(), "Left Right Left Right Left");
	for (int i = 0; i < 100; i++)
		Advance(1);
	CHECK_EQ(Character.Events.size(), 32);
}

TEST_CASE_FIXTURE(Stage, "Events of what ends, of what fades and of what is blended")
{
	AddMotion("Strike", 1, 0, 1, {{0, "Swing"}, {1, "Landed"}}, false);
	AddMotion("Walk", 1, 0, 1, {{0.25f, "Step"}});
	Character.FadeSeconds = 10;
	Character.Playing = "Strike";
	Advance(0.5f);
	CHECK_EQ(TakeEvents(), "Swing");
	Advance(0.5f);
	CHECK_EQ(TakeEvents(), "Landed");
	Advance(0.5f);
	CHECK_EQ(TakeEvents(), "");
	Character.Playing = "Walk";
	Advance(0.5f);
	CHECK_EQ(TakeEvents(), "Step");
	Character.Play("Strike");
	Advance(0.9f); // Walking fades out and tells no more.
	CHECK_EQ(TakeEvents(), "Swing");

	Motion move{.Name = "Move"};
	move.Clips = {
		{MakeClip("Slow", 1, 0, 1, {{0.5f, "SlowStep"}}), 0}, {MakeClip("Fast", 1, 0, 1, {{0.5f, "FastStep"}}), 1}};
	Character.Motions.push_back(move);
	for (const float blend : {0.2f, 0.8f})
	{
		Character.Motions.back().Blend = blend;
		Character.Play("Move");
		Advance(0.9f);
		CHECK_EQ(TakeEvents(), blend < 0.5f ? "SlowStep" : "FastStep"); // Not one for each foot of each clip.
	}
}

TEST_CASE_FIXTURE(Stage, "What cannot be played is said once, and the character stands")
{
	Character.Playing = "Fly";
	Advance(0.1f);
	CHECK_NE(LastWarning().find("no motion of that name"), std::string::npos);
	const uint64_t said = Log::LastNumber();
	Advance(0.1f);
	CHECK_EQ(Log::LastNumber(), said);

	Character.Motions = {{.Name = "Empty"}, {.Name = "Fly", .Clips = {{AssetId{77}}}}};
	Character.Playing = "Empty";
	Advance(0.1f);
	CHECK_EQ(Height(), 0);
	CHECK_NE(LastWarning().find("there is no asset"), std::string::npos); // All are read when it begins.
	Character.Playing = "Fly";
	Advance(0.1f);
	CHECK_EQ(Height(), 0);
	Character.Motions.push_back({.Name = "Other", .Clips = {{MakeClip("Other", 1, 5, 5, {}, "Tail")}}});
	Character.Playing = "Other";
	Advance(0.1f);
	CHECK_EQ(Height(), 0);
	CHECK_NE(LastWarning().find("moves none of the joints"), std::string::npos);
	Character.Skeleton = AssetId{78};
	std::vector<mat4> places(5);
	CHECK_FALSE(Player.PlaceJoints(Character, places));
	CHECK(places.empty());
	Advance(0.1f);
	// A motion that is taken away while it is played.
	Character.Motions.clear();
	Advance(0.1f);
	CHECK(Character.Tracks.empty());
}

TEST_CASE_FIXTURE(Stage, "A clip that is changed is played as it is now")
{
	AddMotion("Lift", 1, 0, 1);
	Character.Playing = "Lift";
	Advance(0.5f);
	CHECK_EQ(Height(), doctest::Approx(0.5));
	const AssetId clip = Character.Motions[0].Clips[0].Clip;
	AnyValue content = Assets.ReadValues(clip).Take();
	static_cast<AnimationCurves*>(content.Data())->Joints[0].Position.Y[1].Value = 3;
	REQUIRE(Assets.WriteValues(clip, content).IsOk());
	CHECK_EQ(Height(), doctest::Approx(1.5));
}

// --- in a world ---

TEST_CASE_FIXTURE(Stage, "A model with a skeleton becomes a character, and what hangs on its joints follows")
{
	auto world = std::make_unique<World>(Components);
	const Entity whole = PlaceModel(*world, *Load<Model>("Thing"), "Hero");
	world->TryGet<Transform>(whole)->Position = vec3(10, 0, 0);
	Animator& animator = *world->TryGet<Animator>(whole);
	CHECK_EQ(animator.Playing, "Wave");
	CHECK_EQ(animator.Skeleton, Character.Skeleton);
	animator.Motions = {{.Name = "Lift", .Clips = {{MakeClip("Lift", 2, 0, 4)}}}};
	animator.Playing = "Lift";
	animator.Start = 0.5f;

	const Entity between = world->Create("Between", whole);
	world->Add<Transform>(between, {vec3(0, 0, 3), FromEulerDegrees({0, 90, 0}), vec3(2)});
	const Entity sword = world->Create("Sword", between);
	world->Add<JointAttachment>(sword, {"Upper"});
	const Entity tip = world->Create("Tip", sword);
	world->Add<Transform>(tip, {vec3(0, 0.5f, 0), quat(1, 0, 0, 0), vec3(1)});
	world->Add<MeshRenderer>(tip, {AssetId{5}, {}, true});
	const Entity lost = world->Create("Lost", whole);
	world->Add<Transform>(lost, {vec3(1, 2, 3), quat(1, 0, 0, 0), vec3(1)});
	world->Add<JointAttachment>(lost, {"Tail"});

	// In a scene that is not played it is seen where it will begin, and nothing is changed.
	const auto placeOfTip = [&](const World& shown)
	{
		const RenderScene scene = GatherScene(shown, Player);
		REQUIRE_EQ(scene.Things.size(), 2);
		REQUIRE_EQ(scene.Characters.size(), 1);
		CHECK_EQ(scene.Things[0].Character, 0);
		const vec3 place(scene.Things[1].WorldFromLocal[3]);
		CHECK_LT(glm::distance(place, vec3(WorldMatrix(shown, tip, Player)[3])), 1e-5f);
		CHECK_LT(glm::distance(vec3(WorldMatrix(shown, lost, Player)[3]), vec3(11, 2, 3)), 1e-5f);
		return place;
	};
	CHECK_LT(glm::distance(placeOfTip(*world), vec3(10, 1 + 1 + 0.5f, 0)), 1e-5f);
	CHECK_NE(LastWarning().find("\"Lost\" is to hang on the joint 'Tail'"), std::string::npos);
	CHECK_FALSE(world->Has<Transform>(sword));

	Simulation game(world->Copy(), Assets, ProjectSettings(), MakeEngineSystems());
	for (int i = 0; i < 30; i++)
		game.Step();
	CHECK_LT(glm::distance(placeOfTip(game.Content()), vec3(10, 2 + 1 + 0.5f, 0)), 1e-4f);
	// Scripts find it there too, without asking for poses.
	CHECK_LT(glm::distance(vec3(WorldMatrix(game.Content(), tip)[3]), vec3(10, 3.5f, 0)), 1e-4f);
	CHECK_EQ(FromMatrix(WorldMatrix(game.Content(), sword)).Scale.x, doctest::Approx(1));
}

TEST_CASE_FIXTURE(Stage, "A character that hangs on a joint of another")
{
	World world(Components);
	const AssetId lift = MakeClip("Lift", 1, 2, 2);
	const Animator animator{.Skeleton = Character.Skeleton, .Motions = {{"Lift", {{lift}}}}, .Playing = "Lift"};
	const Entity horse = world.Create("Horse"), rider = world.Create("Rider", horse), hat = world.Create("Hat", rider);
	world.Add<Animator>(horse, animator);
	world.Add<Animator>(rider, animator);
	world.Add<JointAttachment>(rider, {"Upper"});
	world.Add<JointAttachment>(hat, {"Upper"});
	CHECK_EQ(WorldMatrix(world, hat, Player)[3].y, doctest::Approx(6));
	Player.Advance(world, 0.1f, 1);
	CHECK_EQ(WorldMatrix(world, hat)[3].y, doctest::Approx(6));
}

TEST_SUITE_END();
