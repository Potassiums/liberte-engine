// The Animation page's Timeline, as somebody uses it with a mouse and a keyboard. Nothing is drawn: that is in
// tests/Render.
#include "Editor/WindowFixture.h"
#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Animation/Animator.h"

#include <doctest/doctest.h>

#include <algorithm>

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
	CHECK(Has("Make Editable")); // Idle is a part of the model's file.

	// An animation that is clicked in the Content Browser is opened.
	Click("General");
	Rest();
	CHECK_FALSE(Ui::IsSeen(Ui::PanelId::Timeline));
	DoubleClick("Nod");
	Rest();
	CHECK(Ui::IsSeen(Ui::PanelId::Timeline));
	CHECK(Has("joint Head"));
	CHECK(Has("mark Head 15"));
	CHECK_FALSE(Has("Make Editable"));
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

TEST_CASE_FIXTURE(TimelineFixture, "A clip of a model is made editable, and the character plays that one")
{
	Click("clip Walk");
	Rest();
	const size_t before = Steps();
	Press(ImGuiKey_I); // It cannot be changed, which is said.
	CHECK_EQ(Steps(), before);
	CHECK_NE(Shared().LastRemark.Text.find("Make Editable"), std::string::npos);

	Click("Make Editable");
	Rest();
	CHECK(std::filesystem::exists(Folder / "Courtyard/Animations/Walk.animation"));
	const Animator& animator = Get<Animator>(Figure);
	const AssetId played = animator.Find("Walk")->Clips.front().Clip;
	CHECK_NE(played.ToText(), Walk);
	CHECK_EQ(Editor->Assets().Find(played)->Path, "Animations/Walk.animation");
	CHECK_FALSE(Has("Make Editable"));
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Get<Animator>(Figure).Find("Walk")->Clips.front().Clip.ToText(), Walk);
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

TEST_CASE_FIXTURE(TimelineFixture, "What somebody else changes is seen, and a clip that is gone is let go")
{
	OpenNod();
	Click("joint Head");
	Rest();
	Run("Animation.SetKeys", With(R"({"Animation": $1, "Keys": [["Head", "Rotation.X", 0.2, 5]]})", {Nod}));
	Rest();
	CHECK(Has("mark Head 6"));
	Run("File.Delete", R"({"Paths": ["Nod.animation"]})");
	Rest();
	CHECK_FALSE(Has("mark Head 6"));
	CHECK(Ui::IsSeen(Ui::PanelId::Timeline));
}

TEST_SUITE_END();
