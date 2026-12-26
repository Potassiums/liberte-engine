// The Animation page's Timeline, as somebody uses it with a mouse and a keyboard. Nothing is drawn: that is in
// tests/Render.
#include "Editor/WindowFixture.h"
#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Animation/Animator.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <utility>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

// A project with the mannequin, which stands in the scene, and a clip Nod that can be changed: one second long, with
// keys of the head at the frames 0, 15 and 30.
struct TimelineFixture : WindowFixture
{
	std::string Figure, Nod, Walk;

	explicit TimelineFixture(ImVec2 size = {1600, 1200})
		: WindowFixture(false, size)
	{
		MakeProject();
		HalveBelowViewport();
		const std::string source = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin/Mannequin.glb");
		const Json imported = Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})));
		const Json& file = imported.Find("Assets")->AsArray().at(0);
		std::string skeleton;
		for (const Json& part : file.Find("Parts")->AsArray())
		{
			if (part.Find("Kind")->AsString() == "Skeleton")
				skeleton = part.Find("Asset")->AsString();
			if (part.Find("Name")->AsString() == "Walk")
				Walk = part.Find("Asset")->AsString();
		}
		Figure =
			Run("Model.Place", With(R"({"Model": $1})", {file.Find("Asset")->AsString()})).Find("Entity")->AsString();
		Nod = Run("Asset.Create", With(R"({"Path": "Nod.animation", "Values": {"Skeleton": $1}})", {skeleton}))
				  .Find("Asset")
				  ->AsString();
		Run("Animation.SetKeys", With(R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 0, 0],
			["Head", "Rotation.X", 0.5, 30], ["Head", "Rotation.X", 1, 0]]})",
									 {Nod}));
		Run("Selection.Set", With(R"({"Entities": [$1]})", {Figure}));
		Click("Animation");
		Rest();
	}
	void OpenNod()
	{
		Click("clip Nod");
		Rest();
	}
	Curve CurveOf(const char* joint, int axis = 0)
	{
		const Json read = Run("Animation.Read", With(R"({"Animation": $1, "Joint": $2})", {Nod, joint}));
		const Json::Array& joints = read.Find("Joints")->AsArray();
		return joints.empty() ? Curve() : FromJson<JointCurves>(joints[0], joint)->Rotation[axis];
	}
	std::vector<int> FramesOf(const char* joint, int axis = 0)
	{
		std::vector<int> frames;
		for (const CurveKey& key : CurveOf(joint, axis))
			frames.push_back(static_cast<int>(std::lround(key.Seconds * 30)));
		return frames;
	}
	std::string Played() const { return Get<Animator>(Figure).Find("Walk")->Clips.front().Clip.ToText(); }
	std::string PathOf(const std::string& asset) const { return Editor->Assets().Find(*AssetId::Parse(asset))->Path; }
	bool IsThere(const char* path) const { return std::filesystem::exists(Folder / "Courtyard" / path); }
	// The clip that is open is a file of the project: that can be deleted, a part of a model's file cannot.
	bool ShowsOwn() const { return Item("##delete clip").IsEnabled; }
	size_t Steps() const { return Editor->GetHistory().Position(); }
	std::string LastStep() const { return Editor->GetHistory().Steps()[Steps() - 1].Label; }
	// A frame on the rows of keys and on the curves: from where two keys are drawn.
	float FrameToX(float frame) const
	{
		const float first = PlaceOf("mark Head 0").x, last = PlaceOf("mark Head 30").x;
		return first + (last - first) * frame / 30;
	}
	void TypeInto(std::string_view field, const char* text)
	{
		DoubleClick(field);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
		Press(ImGuiKey_Enter);
		Rest();
	}
};

} // namespace

TEST_SUITE_BEGIN("Timeline");

TEST_CASE_FIXTURE(TimelineFixture, "The Animation page shows what the selected character plays")
{
	CHECK(Ui::IsSeen(Ui::PanelId::Timeline));
	CHECK_FALSE(Ui::IsSeen(Ui::PanelId::Browser));
	CHECK(Ui::IsSeen(Ui::PanelId::Viewport));
	CHECK(Has("Mannequin###character")); // Whose clips these are.
	CHECK(Has("clip Idle"));
	CHECK(Has("clip Nod"));
	CHECK(Has("joint Hips"));
	CHECK_FALSE(ShowsOwn()); // Idle is a part of the model's file.
	CHECK(Item("##lock clip").IsEnabled);
	CHECK_FALSE(Has("Make Editable"));

	// An animation that is clicked in the Content Browser is opened.
	Click("General");
	Rest();
	CHECK_FALSE(Ui::IsSeen(Ui::PanelId::Timeline));
	DoubleClick("Nod");
	Rest();
	CHECK(Ui::IsSeen(Ui::PanelId::Timeline));
	CHECK(Has("joint Head"));
	CHECK(Has("mark Head 15"));
	CHECK(ShowsOwn());
}

TEST_CASE_FIXTURE(TimelineFixture, "Without a character it says what to do")
{
	Run("Entity.Delete", With(R"({"Entities": [$1]})", {Figure}));
	Run("Asset.Refresh");
	Shared().Show(Ui::PanelId::Timeline);
	Rest();
	CHECK(Ui::IsSeen(Ui::PanelId::Timeline)); // And nothing falls over.
	Run("Edit.Undo");
	Rest();
	Run("Selection.Set", R"({"Entities": []})");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {Figure}));
	Rest();
	CHECK(Has("clip Idle"));
}

TEST_CASE_FIXTURE(TimelineFixture, "Keys are dragged, and that is one step")
{
	OpenNod();
	Click("joint Head");
	Rest();
	const size_t before = Steps();
	// On the rows: along the frames, and onto whole ones.
	const ImVec2 at = PlaceOf("mark Head 15");
	MoveTo(at);
	Button(true);
	MoveTo({FrameToX(17), at.y});
	MoveTo({FrameToX(20.3f), at.y});
	CHECK_EQ(FramesOf("Head"), std::vector{0, 15, 30}); // Not before the button is let go.
	CHECK_EQ(Steps(), before);
	Button(false);
	Rest();
	CHECK_EQ(FramesOf("Head"), std::vector{0, 20, 30});
	CHECK_EQ(CurveOf("Head")[1].Value, 30);
	CHECK_EQ(Steps(), before + 1);
	CHECK_EQ(LastStep(), "Move a key: Head, Rotation X (Nod)");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(FramesOf("Head"), std::vector{0, 15, 30});
	CHECK(Has("mark Head 15"));

	// Esc takes a drag back, and there is no step.
	MoveTo(at);
	Button(true);
	MoveTo({FrameToX(24), at.y});
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(FramesOf("Head"), std::vector{0, 15, 30});
	CHECK_EQ(Steps(), before);

	// On the curves the value goes along. With Shift only what it goes further.
	const ImVec2 key = PlaceOf("key Rotation X 15");
	const float eachPixel = 30 / (PlaceOf("key Rotation X 0").y - key.y);
	MoveTo(key);
	Button(true);
	MoveTo({key.x + 4, key.y + 20});
	Hold(ImGuiMod_Shift, true);
	MoveTo({key.x + 6, key.y + 40});
	Button(false);
	Hold(ImGuiMod_Shift, false);
	Rest();
	CHECK_EQ(FramesOf("Head"), std::vector{0, 15, 30});
	CHECK_EQ(CurveOf("Head")[1].Value, doctest::Approx(30 - 40 * eachPixel).epsilon(0.01));
}

TEST_CASE_FIXTURE(TimelineFixture, "Keys are chosen, moved by a typed number, scaled, copied and deleted")
{
	OpenNod();
	Click("joint Head");
	Rest();
	Press(ImGuiKey_A);
	const ImRect curves = Item("curves").Place;
	MoveTo({curves.Max.x - 60, curves.Max.y - 40});
	Press(ImGuiKey_G); // Three keys, from the middle of nowhere.
	Press(ImGuiKey_Y);
	Press(ImGuiKey_1);
	Press(ImGuiKey_0);
	Press(ImGuiKey_Enter);
	Rest();
	REQUIRE_EQ(FramesOf("Head"), std::vector{0, 15, 30});
	CHECK_EQ(CurveOf("Head")[0].Value, doctest::Approx(10));
	CHECK_EQ(CurveOf("Head")[1].Value, doctest::Approx(40));
	CHECK_EQ(LastStep(), "Move 3 keys: Head, Rotation X (Nod)");
	Press(ImGuiKey_S);
	Press(ImGuiKey_X); // Along the frames, about their middle.
	Press(ImGuiKey_Period);
	Press(ImGuiKey_4);
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(FramesOf("Head"), std::vector{9, 15, 21});

	// One of them, by a click; and to another joint.
	Press(ImGuiKey_Home); // It is higher now than what was seen.
	Rest();
	Click("key Rotation X 15");
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	CHECK_EQ(Shared().LastRemark.Text, "Copied 1 key");
	Click("joint Neck");
	Rest();
	Click("ruler");
	Rest();
	Press(ImGuiMod_Shift | ImGuiKey_LeftArrow);
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	CHECK_EQ(LastStep(), "Paste 1 key at 0 (Nod)");
	REQUIRE_EQ(FramesOf("Neck"), std::vector{0});
	CHECK_EQ(CurveOf("Neck")[0].Value, doctest::Approx(40));
	Press(ImGuiKey_Delete);
	Rest();
	CHECK(FramesOf("Neck").empty());

	// In a box, with Shift more of them.
	Click("joint Head");
	Rest();
	const ImVec2 mark = PlaceOf("mark Head 9");
	Drag({mark.x - 20, mark.y - 9}, {mark.x + 12, mark.y + 9});
	Press(ImGuiKey_X);
	Rest();
	CHECK_EQ(FramesOf("Head"), std::vector{15, 21});
}

TEST_CASE_FIXTURE(TimelineFixture, "The menu of a key says how it goes on, and turns, mirrors and moves it")
{
	OpenNod();
	Click("joint Head");
	Rest();
	const auto open = [&](const char* more)
	{
		Click("key Rotation X 15", 1);
		Rest();
		Click(more);
		Rest();
	};
	Click("key Rotation X 15", 1);
	Rest();
	for (const char* const entry :
		{"Copy", "Paste", "Paste Flipped", "Handle Type", "Interpolation Mode", "Easing Type", "Insert Keyframes",
			"Duplicate", "Delete Keyframes", "Mirror", "Snap", "Select All", "Show All", "Show Selected"})
		CHECK_MESSAGE(Has(entry), entry);
	CHECK_FALSE(Item("Paste Flipped").IsEnabled); // Nothing was copied.
	Press(ImGuiKey_Escape);

	open("Interpolation Mode");
	for (const char* const way : {"Constant", "Linear", "Bézier", "Turn", "Sinusoidal", "Quintic", "Elastic"})
		CHECK_MESSAGE(Has(way), way);
	Click("Bounce");
	Rest();
	CHECK_EQ(CurveOf("Head")[1].Way, KeyWay::Bounce);
	CHECK_EQ(CurveOf("Head")[0].Way, KeyWay::Linear);
	CHECK_EQ(LastStep(), "Bounce: Head, Rotation X (Nod)");
	CHECK_FALSE(Has("Insert Keyframes")); // The menu is closed.
	open("Easing Type");
	Click("Ease In and Out");
	Rest();
	CHECK_EQ(CurveOf("Head")[1].Ease, KeyEase::InOut);
	CHECK(Has("Ease In and Out###key easing")); // Also in the bar.
	Press(ImGuiMod_Ctrl | ImGuiKey_E);
	Rest();
	Click("Ease In");
	Rest();
	CHECK_EQ(CurveOf("Head")[1].Ease, KeyEase::In);
	open("Handle Type");
	Click("Auto Clamped");
	Rest();
	CHECK_EQ(CurveOf("Head")[1].Way, KeyWay::Curve);
	CHECK_EQ(CurveOf("Head")[1].Out, HandleKind::AutoClamped);

	open("Snap");
	Click("Selection to Current Frame"); // That is 0: the key there gives way.
	Rest();
	CHECK_EQ(FramesOf("Head"), std::vector{0, 30});
	Run("Edit.Undo");
	Rest();
	const size_t before = Steps();
	open("Mirror");
	Click("By Times over Current Frame"); // The clip begins there.
	Rest();
	CHECK_EQ(Steps(), before);
	CHECK_EQ(Shared().LastRemark.Text, "On the other side of frame 0 the clip has no room for them");
	Press(ImGuiMod_Ctrl | ImGuiKey_M);
	Rest();
	Click("By Values over Zero Value");
	Rest();
	CHECK_EQ(CurveOf("Head")[1].Value, -30);

	Press(ImGuiKey_Home);
	Rest();
	open("Duplicate"); // It hangs at the mouse until a click.
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	ClickAt({mouse.x + FrameToX(5) - FrameToX(0), mouse.y});
	Rest();
	CHECK_EQ(FramesOf("Head"), std::vector{0, 15, 20, 30});
}

TEST_CASE_FIXTURE(TimelineFixture, "A chosen key has handles, also where the way is straight")
{
	OpenNod();
	Click("joint Head");
	Rest();
	CHECK_FALSE(Has("handle out 15"));
	Click("key Rotation X 15");
	Rest();
	REQUIRE(Has("handle out 15"));
	REQUIRE(Has("handle in 15"));
	const size_t before = Steps();
	const ImVec2 out = PlaceOf("handle out 15");
	Drag(out, {out.x, PlaceOf("key Rotation X 15").y - 20});
	Rest();
	CHECK_EQ(Steps(), before + 1);
	const Curve curve = CurveOf("Head");
	CHECK_EQ(curve[1].Way, KeyWay::Curve);
	CHECK_EQ(curve[1].Out, HandleKind::Free);
	CHECK_GT(curve[1].OutValue, 0);
	CHECK_EQ(curve[2].In, HandleKind::Vector);
	CHECK_EQ(curve[0].Way, KeyWay::Linear); // The other side stays.
	CHECK_EQ(curve[1].Value, 30);
	CHECK_EQ(FramesOf("Head"), std::vector{0, 15, 30});
}

TEST_CASE_FIXTURE(TimelineFixture, "A key that is dragged stops over another one, and as high as it")
{
	// Between two frames, as clips from files have them.
	Run("Animation.SetKeys",
		With(R"({"Animation": $1, "Keys": [["Head", "Rotation.Y", 0.675, 12], ["Head", "Rotation.Y", 0.9, 12]]})",
			{Nod}));
	OpenNod();
	Click("joint Head");
	Rest();
	const float other = PlaceOf("key Rotation Y 20.25").x;
	const auto drag = [&](ImVec2 to, bool hasCtrl)
	{
		const ImVec2 key = PlaceOf("key Rotation X 15");
		MoveTo(key);
		Button(true);
		MoveTo({(key.x + to.x) / 2, to.y});
		Hold(ImGuiMod_Ctrl, hasCtrl);
		MoveTo(to);
		MoveTo(to);
	};
	const auto drop = [&]
	{
		Button(false);
		Hold(ImGuiMod_Ctrl, false);
		Rest();
	};
	const float high = PlaceOf("key Rotation X 15").y;
	drag({other - 4, high + 3}, false);
	CHECK(Has("in line")); // A line from one to the other.
	drop();
	CHECK_FALSE(Has("in line"));
	CHECK_EQ(CurveOf("Head")[1].Seconds, doctest::Approx(0.675));
	Run("Edit.Undo");
	Rest();

	// As high as the one it stands over.
	drag({other + 3, PlaceOf("key Rotation Y 20.25").y + 4}, false);
	drop();
	CHECK_EQ(CurveOf("Head")[1].Seconds, doctest::Approx(0.675));
	CHECK_EQ(CurveOf("Head")[1].Value, 12);
	Run("Edit.Undo");
	Rest();

	drag({other - 4, high + 3}, true); // With Ctrl it goes where the mouse is.
	CHECK_FALSE(Has("in line"));
	drop();
	CHECK_NE(CurveOf("Head")[1].Seconds, doctest::Approx(0.675));
	CHECK_NE(CurveOf("Head")[1].Seconds, doctest::Approx(20.0 / 30));
	Run("Edit.Undo");
	Rest();

	// What it stops at is chosen beside the magnet.
	Click("##keys snap to");
	Rest();
	Click("Other Keys");
	Rest();
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(Editor->UserPreferences().Timeline.SnapKeys);
	drag({other - 4, high + 3}, false);
	drop();
	CHECK_EQ(CurveOf("Head")[1].Seconds, doctest::Approx(20.0 / 30));
}

TEST_CASE_FIXTURE(TimelineFixture, "Keys are pasted flipped, onto the joint of the other side")
{
	Run("Animation.SetKeys", With(R"({"Animation": $1, "Keys": [["LeftUpperArm", "Rotation.X", 0, 25]]})", {Nod}));
	OpenNod();
	Click("joint LeftUpperArm");
	Rest();
	Press(ImGuiKey_A);
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	Press(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_V);
	Rest();
	CHECK_NE(LastStep().find("flipped at 0 (Nod)"), std::string::npos);
	CHECK_FALSE(CurveOf("RightUpperArm").empty());
	CHECK(Has("mark RightUpperArm 0")); // One sees where it went.
}

TEST_CASE_FIXTURE(TimelineFixture, "A changed number is loose until a key holds it")
{
	OpenNod();
	Click("joint Head");
	Rest();
	const size_t before = Steps();
	TypeInto("value Rotation Y", "20");
	CHECK_EQ(Steps(), before);
	CHECK(CurveOf("Head", 1).empty());
	Press(ImGuiMod_Ctrl | ImGuiKey_Z); // It goes first, and no step of the history.
	Rest();
	CHECK_EQ(Steps(), before);

	TypeInto("value Rotation Y", "20");
	Click("##set key");
	Rest();
	CHECK_EQ(Steps(), before + 1);
	REQUIRE_EQ(CurveOf("Head", 1).size(), 1);
	CHECK_EQ(CurveOf("Head", 1)[0].Value, doctest::Approx(20));

	// With automatic keys there is one at once.
	Click("##auto key");
	Press(ImGuiMod_Shift | ImGuiKey_RightArrow);
	TypeInto("value Rotation Y", "-10");
	CHECK_EQ(Steps(), before + 2);
	REQUIRE_EQ(CurveOf("Head", 1).size(), 2);
	CHECK_EQ(CurveOf("Head", 1)[1].Seconds, doctest::Approx(1));
	CHECK_EQ(CurveOf("Head", 1)[1].Value, doctest::Approx(-10));
	Click("key here Rotation Y"); // It has one: away with it.
	Rest();
	CHECK_EQ(CurveOf("Head", 1).size(), 1);
}

TEST_CASE_FIXTURE(TimelineFixture, "The first change of a model's clip makes its own file, which the character plays")
{
	const char* const made = "Animations/Walk.animation";
	Click("clip Walk");
	Rest();
	Click("joint Hips");
	Rest();
	const size_t before = Steps();
	// Looking, playing, choosing and copying make no file.
	Press(ImGuiKey_Space);
	Rest();
	Press(ImGuiKey_Space);
	Press(ImGuiKey_A);
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	Press(ImGuiMod_Shift | ImGuiKey_LeftArrow);
	for (int i = 0; i < 3; i++)
		Press(ImGuiKey_RightArrow);
	Click("##auto key");
	Rest();
	CHECK_EQ(Steps(), before);
	CHECK_FALSE(IsThere("Animations"));
	CHECK_FALSE(ShowsOwn());

	TypeInto("value Rotation Y", "20");
	CHECK(IsThere(made));
	CHECK_EQ(Steps(), before + 1); // All of it.
	CHECK_EQ(LastStep(), "Key Hips: Rotation at 3 (Walk)");
	CHECK_NE(Played(), Walk);
	CHECK_EQ(PathOf(Played()), made);
	CHECK(ShowsOwn());
	CHECK_EQ(Shared().LastRemark.Text, std::string(made) + " is a file of the project now, and Mannequin plays it");
	CHECK(Has("clip Walk (Mannequin)")); // The other one of that name.

	// What comes then goes into the same file, at the same frame.
	TypeInto("value Rotation Y", "25");
	CHECK_EQ(Steps(), before + 2);
	CHECK_EQ(LastStep(), "Key Hips: Rotation at 3 (Walk)");
	CHECK_FALSE(IsThere("Animations/Walk 2.animation"));
	const std::string own = Played();
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Played(), own);
	CHECK(ShowsOwn());

	// The first one is taken back with the file: the model's clip is there again. And done again.
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Steps(), before);
	CHECK_EQ(Played(), Walk);
	CHECK_FALSE(ShowsOwn());
	Run("Edit.Redo");
	Rest();
	CHECK_EQ(Played(), own);
	CHECK(ShowsOwn());
	Run("Edit.Undo");
	Rest();
	CHECK_EQ(Played(), Walk);

	// The file stays, so another change makes another one.
	TypeInto("value Rotation Y", "30");
	CHECK_EQ(Steps(), before + 1);
	CHECK_EQ(PathOf(Played()), "Animations/Walk 2.animation");
	CHECK(ShowsOwn());
}

TEST_CASE_FIXTURE(TimelineFixture, "A model's clip is shown again when its own file was undone while nobody looked")
{
	Run("Scene.Save", R"({"Path": "Scenes/Yard.scene"})");
	for (const bool isFirstStep : {false, true}) // Then the one that takes its place looks like a later one.
	{
		if (isFirstStep)
		{
			Run("Scene.Open", R"({"Path": "Scenes/Yard.scene", "DiscardChanges": true})");
			Run("Selection.Set", With(R"({"Entities": [$1]})", {Figure}));
			Rest();
			REQUIRE_EQ(Steps(), 0);
		}
		Click(Has("clip Walk (Mannequin)") ? "clip Walk (Mannequin)" : "clip Walk"); // Not the file of the first time.
		Rest();
		Click("joint Hips");
		Rest();
		TypeInto("value Rotation Y", "20");
		Click("##set key");
		Rest();
		REQUIRE(ShowsOwn());
		while (Played() != Walk)
			Run("Edit.Undo");
		Run("Entity.Rename", With(R"({"Entity": $1, "Name": "Mannequin"})", {Figure}));
		Run("Entity.Create", R"({"Name": "Other"})");
		Run("Selection.Set", With(R"({"Entities": [$1]})", {Figure}));
		Rest();
		CHECK_EQ(Played(), Walk);
		CHECK_FALSE(ShowsOwn());
	}
}

TEST_CASE_FIXTURE(TimelineFixture, "What is done again is done as a whole, or not at all if its file is gone")
{
	Click("clip Walk");
	Rest();
	Click("joint Hips");
	Rest();
	Click("##auto key");
	TypeInto("value Rotation Y", "20");
	REQUIRE(IsThere("Animations/Walk.animation"));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	Run("File.Delete", R"({"Paths": ["Animations/Walk.animation"]})");
	Rest();
	CHECK_NE(FailureOf("Edit.Redo").find("deleted since"), std::string::npos);
	Rest();
	CHECK_EQ(Played(), Walk);
	CHECK(Has("joint Hips"));
	CHECK_FALSE(ShowsOwn());
}

TEST_CASE_FIXTURE(TimelineFixture, "A key that is chosen may go in the same picture in which it would be drawn")
{
	OpenNod();
	Click("joint Head");
	Rest();
	ClickAt(PlaceOf("key Rotation X 15"));
	Rest();
	Press(ImGuiKey_Home);
	for (int i = 0; i < 15; i++)
		Press(ImGuiKey_RightArrow);
	Rest();
	Click("key here Rotation X"); // It has one at this frame: a click deletes it.
	Rest();
	CHECK_EQ(FramesOf("Head"), std::vector{0, 30});

	Press(ImGuiKey_A);
	Rest();
	Click("clip Walk"); // Another clip has none of those that are chosen.
	Rest();
	CHECK_FALSE(ShowsOwn());
}

TEST_CASE_FIXTURE(TimelineFixture, "Keys go to the nearest whole second that the clip has")
{
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Seconds": 1.6}})", {Nod}));
	Run("Animation.SetKeys",
		With(R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 1.5333, 8], ["Head", "Rotation.X", 1.6, 9]]})",
			{Nod}));
	OpenNod();
	Click("joint Head");
	Rest();
	REQUIRE_EQ(FramesOf("Head"), std::vector{0, 15, 30, 46, 48});
	Click("mark Head 46");
	Rest();
	Press(ImGuiMod_Shift | ImGuiKey_S);
	Rest();
	Click("Selection to Nearest Second");
	Rest();
	CHECK_EQ(FramesOf("Head"), std::vector{0, 15, 30, 48}); // Not at the end, where it would lie on the last one.
	CHECK_EQ(CurveOf("Head")[2].Value, 8);
	CHECK_EQ(CurveOf("Head")[3].Value, 9);
}

TEST_CASE_FIXTURE(TimelineFixture, "The line between two keys goes when somebody else ends the drag")
{
	Run("Animation.SetKeys", With(R"({"Animation": $1, "Keys": [["Head", "Rotation.Y", 0.675, 12]]})", {Nod}));
	OpenNod();
	Click("joint Head");
	Rest();
	const ImVec2 key = PlaceOf("key Rotation X 15");
	MoveTo(key);
	Button(true);
	MoveTo({(key.x + PlaceOf("key Rotation Y 20.25").x) / 2, key.y});
	MoveTo({PlaceOf("key Rotation Y 20.25").x - 3, key.y});
	MoveTo({PlaceOf("key Rotation Y 20.25").x - 3, key.y});
	REQUIRE(Has("in line"));
	Run("Animation.SetKeys", With(R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 0.2, 5]]})", {Nod}));
	Rest();
	CHECK_FALSE(Has("in line"));
	Button(false);
	Rest();
	CHECK_FALSE(Has("in line"));
}

TEST_CASE_FIXTURE(TimelineFixture, "Every change of a model's clip makes its own file: keys, length, fewer keys, name")
{
	Click("clip Walk");
	Rest();
	Click("joint Hips");
	Rest();
	const size_t before = Steps();
	const auto takeBack = [&]
	{
		CHECK_EQ(Steps(), before + 1);
		CHECK_NE(Played(), Walk);
		CHECK(ShowsOwn());
		Run("Edit.Undo");
		Rest();
		CHECK_EQ(Played(), Walk);
		CHECK_FALSE(ShowsOwn());
	};
	Press(ImGuiKey_A);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK(LastStep().starts_with("Delete "));
	takeBack();

	Click("clip length");
	Rest();
	TypeInto("##new length", "20");
	CHECK_EQ(LastStep(), "Length of Walk");
	const Json read = Run("Animation.Read", With(R"({"Animation": $1, "Joint": "Hips"})", {Played()}));
	CHECK_EQ(read.Find("Seconds")->AsReal(), doctest::Approx(20.0 / 30));
	Press(ImGuiKey_Escape);
	Rest();
	takeBack();

	Click("##fewer keys");
	Rest();
	Click("Whole Clip");
	Click("Reduce");
	Rest();
	CHECK_EQ(LastStep(), "Fewer keys: the whole clip (Walk)");
	CHECK_NE(Shared().LastRemark.Text.find(" now instead of "), std::string::npos);
	CHECK_NE(Shared().LastRemark.Text.find(" is a file of the project now"), std::string::npos);
	takeBack();

	Click("##edit clip");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Stroll");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_FALSE(Has("##name of clip"));
	CHECK_EQ(LastStep(), "Rename Walk to Stroll");
	CHECK_EQ(PathOf(Played()), "Animations/Stroll.animation");
	CHECK(Has("clip Stroll"));
	takeBack();
}

TEST_CASE_FIXTURE(TimelineFixture, "A locked clip stays as it is until it is unlocked")
{
	OpenNod();
	Click("joint Head");
	Rest();
	const size_t before = Steps();
	const auto isRefused = [&](const char* name)
	{
		Rest();
		return std::exchange(Shared().LastRemark, {}).Text == std::string(name) + " is locked";
	};
	Click("##lock clip");
	Rest();
	CHECK_EQ(Steps(), before + 1);
	CHECK_EQ(LastStep(), "Lock Nod");
	const ImVec2 at = PlaceOf("mark Head 15");
	Drag(at, {at.x + 60, at.y});
	CHECK(isRefused("Nod"));
	Press(ImGuiKey_A);
	Press(ImGuiKey_Delete);
	CHECK(isRefused("Nod"));
	Press(ImGuiKey_I);
	CHECK(isRefused("Nod"));
	Click("value Rotation X");
	CHECK(isRefused("Nod"));
	Click("clip length");
	CHECK(isRefused("Nod"));
	Click("##edit clip");
	CHECK(isRefused("Nod"));
	CHECK_FALSE(Has("##name of clip"));
	Click("##delete clip");
	CHECK(isRefused("Nod"));
	CHECK_EQ(FramesOf("Head"), std::vector{0, 15, 30});
	CHECK_EQ(Steps(), before + 1);

	// In the list as well, and back and forth.
	Click("lock clip Nod");
	Rest();
	CHECK_EQ(LastStep(), "Unlock Nod");
	Run("Edit.Undo");
	Rest();
	Press(ImGuiKey_A);
	Press(ImGuiKey_Delete);
	CHECK(isRefused("Nod"));
	Run("Edit.Undo");
	Rest();
	Press(ImGuiKey_A);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK(FramesOf("Head").empty());

	// One of a model's file has no place for it: whoever locked it has it in their preferences.
	Click("clip Walk");
	Rest();
	const size_t after = Steps();
	Click("##lock clip");
	Rest();
	const std::vector<LockedClip>& locked = Editor->UserPreferences().LockedClips;
	REQUIRE_EQ(locked.size(), 1);
	CHECK_EQ(locked[0].Clip.ToText(), Walk);
	Press(ImGuiKey_A);
	Press(ImGuiKey_Delete);
	CHECK(isRefused("Walk"));
	CHECK_EQ(Steps(), after);
	CHECK_FALSE(IsThere("Animations"));
	Click("##lock clip");
	Rest();
	CHECK(Editor->UserPreferences().LockedClips.empty());
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Steps(), after + 1);
	CHECK(IsThere("Animations/Walk.animation"));
}

TEST_CASE_FIXTURE(TimelineFixture, "A clip is locked in its project, and not in a copy of that")
{
	Run("Scene.Save", R"({"Path": "Scenes/Yard.scene"})");
	Click("clip Walk");
	Rest();
	Click("##lock clip");
	Rest();
	const std::vector<LockedClip>& locked = Editor->UserPreferences().LockedClips;
	REQUIRE_EQ(locked.size(), 1);
	std::filesystem::copy(Folder / "Courtyard", Folder / "Copy", std::filesystem::copy_options::recursive);
	Run("Project.Open", With(R"({"Folder": $1, "DiscardChanges": true})", {PathToUtf8(Folder / "Copy")}));
	Run("Scene.Open", R"({"Path": "Scenes/Yard.scene"})");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {Figure}));
	Rest();
	Click("clip Walk");
	Rest();
	Click("##lock clip"); // It was open, so this closes it.
	Rest();
	REQUIRE_EQ(locked.size(), 2);
	CHECK_EQ(locked[0].Clip, locked[1].Clip);
	Click("##lock clip");
	Rest();
	REQUIRE_EQ(locked.size(), 1);
	CHECK_EQ(locked[0].Folder, PathToUtf8(Folder / "Courtyard"));
}

TEST_CASE_FIXTURE(TimelineFixture, "Another character may be chosen whose bones and clips are others")
{
	const std::string source = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Projects/Features/Models/Arm.glb");
	const std::string arm = Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})))
								.Find("Assets")
								->AsArray()
								.at(0)
								.Find("Asset")
								->AsString();
	const auto take = [&](const std::string& character)
	{
		Click("Mannequin###character");
		Rest();
		Click("Arm###character " + character);
		Rest();
	};
	for (const bool hasSide : {true, false})
	{
		OpenNod();
		Click("joint Head");
		Rest();
		ClickAt(PlaceOf("key Rotation X 15"));
		Rest();
		Click("##clip list"); // Without the list and then without the side, nothing else looks before the keys do.
		if (!hasSide)
			Click("##timeline side");
		Rest();
		take(arm);
		CHECK_FALSE(Has("joint Head"));
		CHECK(Has("joint Upper"));
		Click("##clip list");
		Run("Selection.Set", R"({"Entities": []})");
		Rest();
		Run("Selection.Set", With(R"({"Entities": [$1]})", {Figure}));
		Rest();
		CHECK(Has("Mannequin###character"));
	}
}

TEST_CASE_FIXTURE(TimelineFixture, "Clips are copied, renamed and deleted, from the bar and from the menu")
{
	std::vector<std::string> thrown;
	Editor->SetTrash(
		[&](const std::filesystem::path& path) -> Result<void>
		{
			thrown.push_back(PathToUtf8(path.filename()));
			std::filesystem::remove_all(path);
			return {};
		});
	const size_t before = Steps();
	Click("clip Walk");
	Rest();
	Click("##duplicate clip");
	Rest();
	CHECK(IsThere("Animations/Walk.animation"));
	CHECK(ShowsOwn());
	CHECK_EQ(Shared().LastRemark.Text, "Animations/Walk.animation is a copy of Walk");
	CHECK_EQ(Played(), Walk); // The character goes on as before.

	// A copy of a locked one is there to be changed.
	OpenNod();
	Click("##lock clip");
	Rest();
	Click("##duplicate clip");
	Rest();
	REQUIRE(IsThere("Nod 2.animation"));
	CHECK(Has("mark Head 15"));
	Press(ImGuiKey_A);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_FALSE(Has("mark Head 15"));
	CHECK_EQ(FramesOf("Head"), std::vector{0, 15, 30});
	CHECK_EQ(Steps(), before + 2);

	Click("##edit clip");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Yes/No");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_NE(Shared().LastRemark.Text.find("A name cannot have"), std::string::npos);
	REQUIRE(Has("##name of clip")); // For another one.
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Yes");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(IsThere("Yes.animation"));
	CHECK_FALSE(IsThere("Nod 2.animation"));
	CHECK(Has("clip Yes"));
	Click("##edit clip");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("No");
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(Has("##name of clip"));
	CHECK(IsThere("Yes.animation"));

	Click("##delete clip");
	Rest();
	REQUIRE(Has("Cancel"));
	Press(ImGuiKey_Escape);
	Rest();
	CHECK(IsThere("Yes.animation"));
	Click("clip Yes", 1);
	Rest();
	Click("Delete");
	Rest();
	REQUIRE(Has("Cancel"));
	Press(ImGuiKey_Enter);
	Rest();
	REQUIRE_FALSE(thrown.empty());
	CHECK_EQ(thrown[0], "Yes.animation");
	CHECK_FALSE(Has("clip Yes"));
	CHECK(Has("##lock clip")); // Its own is open again, out of the model's file.
	CHECK_FALSE(ShowsOwn());

	// The menu of one that is not open. A part of a model's file cannot be deleted.
	Click("clip Run", 1);
	Rest();
	CHECK(Has("Lock"));
	CHECK(Has("Duplicate"));
	CHECK(Has("Add to the Character"));
	CHECK(Has("Show in Content Browser"));
	CHECK_FALSE(Item("Delete").IsEnabled);
	Click("Rename");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Hurry");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(IsThere("Animations/Hurry.animation"));
	CHECK(ShowsOwn());

	Run("Play.Start", R"({"Paused": true})");
	Rest();
	for (const char* const button : {"##lock clip", "##duplicate clip", "##edit clip", "##delete clip"})
		CHECK_FALSE(Item(button).IsEnabled);
	Run("Play.Stop");
}

TEST_CASE_FIXTURE(TimelineFixture, "In a narrow bar a clip's name gets shorter, then its buttons go, the lock last")
{
	Run("Asset.Create", With(R"({"Path": "A nod that means yes and no and perhaps.animation", "From": $1})", {Nod}));
	Rest();
	Click("clip A nod that means yes and no and perhaps");
	Rest();
	const float whole = Item("clip name").Place.GetWidth();
	float shortest = whole;
	const char* last = "";
	for (float wide = Size.x; wide >= 700; wide -= 50)
	{
		CAPTURE(wide);
		Size.x = wide;
		Rest();
		REQUIRE(Has("##lock clip"));
		last = "##lock clip";
		bool isCut = false;
		for (const char* const button : {"##duplicate clip", "##edit clip", "##delete clip"})
		{
			if (!Has(button))
			{
				isCut = true;
				continue;
			}
			CHECK_FALSE(isCut); // None without those before it.
			CHECK_LE(Item(last).Place.Max.x, Item(button).Place.Min.x);
			last = button;
		}
		if (!isCut)
			shortest = Item("clip name").Place.GetWidth();
		const char* const first = Has("##to start")       ? "##to start"
								  : Has("##previous key") ? "##previous key"
														  : "##frame back";
		CHECK_LE(Item(last).Place.Max.x, Item(first).Place.Min.x);
	}
	CHECK_LT(shortest, whole);
	CHECK_EQ(std::string_view(last), "##lock clip");
	Click("##lock clip", 1); // The menu has them still.
	Rest();
	for (const char* const entry : {"Duplicate", "Rename", "Delete"})
		CHECK(Has(entry));
}

TEST_CASE_FIXTURE(TimelineFixture, "It plays, within the range, and stops on a whole frame")
{
	OpenNod();
	Click("joint Head");
	Rest();
	Click("ruler");
	Rest();
	Press(ImGuiMod_Shift | ImGuiKey_LeftArrow);
	Press(ImGuiKey_Space);
	CHECK(Window->IsAwake());
	for (int i = 0; i < 12; i++)
		Step();
	Press(ImGuiKey_Space);
	Rest();
	Press(ImGuiKey_I);
	Rest();
	const std::vector<int> frames = FramesOf("Head");
	REQUIRE_EQ(frames.size(), 4);
	CHECK_GT(frames[1], 4); // A sixtieth of a second for each picture, at thirty frames in a second.
	CHECK_LT(frames[1], 12);
	CHECK_EQ(CurveOf("Head")[1].Seconds * 30, doctest::Approx(frames[1]));

	Press(ImGuiKey_UpArrow); // To the next key.
	Press(ImGuiKey_I);
	Rest();
	CHECK_EQ(FramesOf("Head").size(), 4);
}

TEST_CASE_FIXTURE(TimelineFixture, "Locked curves stay as they are, and hidden ones are not touched")
{
	OpenNod();
	Click("joint Head");
	Rest();
	MoveTo(PlaceOf("channel Rotation X"));
	Click("lock Rotation X");
	Rest();
	const size_t before = Steps();
	const ImVec2 at = PlaceOf("mark Head 15");
	Drag(at, {at.x + 60, at.y});
	Press(ImGuiKey_A);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(FramesOf("Head"), std::vector{0, 15, 30});
	CHECK_EQ(Steps(), before);
	Click("lock Rotation X");
	Click("hide Rotation X");
	Rest();
	CHECK_FALSE(Has("mark Head 15"));
	Click("hide Rotation X");
	Rest();
	CHECK(Has("mark Head 15"));
}

TEST_CASE_FIXTURE(TimelineFixture, "The page comes back as it was left, and works at every size")
{
	OpenNod();
	Click("joint Head");
	Rest();
	Click("General");
	Rest();
	Click("Animation");
	Rest();
	CHECK(Has("mark Head 15")); // The same clip and the same joint.
	for (const ImVec2 size : {ImVec2(900, 600), ImVec2(640, 420), ImVec2(2560, 1440), ImVec2(400, 300)})
	{
		Size = size;
		Rest();
	}
	Size = {1600, 1200};
	Rest();
	CHECK(Has("mark Head 15"));

	for (const Ui::PanelId panel : {Ui::PanelId::AnimationGraph, Ui::PanelId::StateMachine, Ui::PanelId::Timeline})
	{
		CHECK_FALSE(Ui::IsSeen(Ui::PanelId::Browser));
		Shared().IsOpen[static_cast<size_t>(panel)] = false;
		Rest();
	}
	CHECK(Ui::IsSeen(Ui::PanelId::Browser)); // A page without a panel is left.
	Click("Animation");
	Rest();
	CHECK(Ui::IsSeen(Ui::PanelId::Timeline));
}

TEST_CASE_FIXTURE(TimelineFixture, "How long a clip is and how many frames a second has are set where they are written")
{
	OpenNod();
	Click("clip length");
	Rest();
	REQUIRE(Has("##new length"));
	const ImGuiWindow* popup = ImGui::GetCurrentContext()->OpenPopupStack.back().Window;
	REQUIRE(popup);
	CHECK_GE(popup->Rect().Max.y, Item("##new rate").Place.Max.y + 4); // The last row is not cut off.
	TypeInto("##new length", "45");
	const Json read = Run("Animation.Read", With(R"({"Animation": $1})", {Nod}));
	CHECK_EQ(read.Find("Seconds")->AsReal(), doctest::Approx(1.5));
}

TEST_CASE_FIXTURE(TimelineFixture, "What somebody else changes is seen, and a clip that is gone is let go")
{
	OpenNod();
	Click("joint Head");
	Rest();
	Run("Animation.SetKeys", With(R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 0.23333, 5]]})", {Nod}));
	Rest();
	CHECK(Has("mark Head 7"));
	CHECK(ShowsOwn());
	Run("File.Delete", R"({"Paths": ["Nod.animation"]})");
	Rest();
	CHECK_FALSE(Has("mark Head 7")); // Those of its model have keys in every second frame.
	CHECK(Has("##lock clip"));
	CHECK_FALSE(ShowsOwn());
	CHECK(Ui::IsSeen(Ui::PanelId::Timeline));
}

TEST_SUITE_END();
