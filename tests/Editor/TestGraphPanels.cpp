// The Animation Graph and the State Machine, as somebody uses them with a mouse and a keyboard. Nothing is drawn: that
// is in tests/Render.
#include "Editor/WalkingGraph.h"
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Animation/GraphNodes.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <format>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct PanelFixture : WindowFixture
{
	WalkingGraph Hero;

	explicit PanelFixture(const char* panel = "Animation Graph")
		: WindowFixture(false, {1600, 1300}, 1, MakeEngineSystems()) // Characters move in its games.
	{
		MakeProject();
		HalveBelowViewport();
		Hero = PlaceWalkingFigure(*this);
		Click("Animation");
		Rest();
		ClickTab(panel);
		Rest();
	}

	AnimationGraph Graph() { return **Editor->Assets().Load<AnimationGraph>(*AssetId::Parse(Hero.Graph)); }
	const GraphNode* FindKind(const AnimationGraph& graph, GraphNodeKind kind, uint32_t state = 0) const
	{
		const auto found = std::ranges::find_if(
			graph.Nodes, [&](const GraphNode& node) { return node.Kind == kind && node.State == state; });
		return found == graph.Nodes.end() ? nullptr : &*found;
	}
	const GraphState* FindState(const AnimationGraph& graph, std::string_view name) const
	{
		const auto found = std::ranges::find(graph.States, name, &GraphState::Name);
		return found == graph.States.end() ? nullptr : &*found;
	}
	size_t Steps() const { return Editor->GetHistory().Position(); }
	std::string LastStep() const { return Editor->GetHistory().Steps()[Steps() - 1].Label; }
	void Undo()
	{
		Run("Edit.Undo");
		Rest();
	}
	void TypeInto(std::string_view field, const char* text)
	{
		DoubleClick(field);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
		Press(ImGuiKey_Enter);
		Rest();
	}
	// A free place on the canvas, by shares of it: away from what lies on it at the left and in the lower right corner.
	ImVec2 OnCanvas(float x, float y) const
	{
		const ImRect place = Item("canvas").Place;
		return {place.Min.x + place.GetWidth() * x, place.Min.y + place.GetHeight() * y};
	}
	std::string Said() { return Shared().LastRemark.Text; }
};

struct StatesFixture : PanelFixture
{
	StatesFixture()
		: PanelFixture("State Machine")
	{
	}
	size_t CountOut(uint32_t from)
	{
		const AnimationGraph graph = Graph();
		return size_t(std::ranges::count(graph.Transitions, from, &GraphTransition::From));
	}
};

} // namespace

TEST_SUITE_BEGIN("GraphPanels");

TEST_CASE_FIXTURE(PanelFixture, "The Animation Graph shows what the selected character plays")
{
	CHECK(Ui::IsSeen(Ui::PanelId::AnimationGraph));
	CHECK(Has("Hero###graph"));
	CHECK(Has("node Moves"));
	CHECK(Has("node One Shot"));
	CHECK(Has("parameter Speed"));
	CHECK(Has("out Moves"));
	CHECK(Has("in One Shot.Pose"));

	// The nodes of a state are one step in, and Backspace leads out again.
	DoubleClick("node Moves");
	Rest();
	CHECK(Ui::IsSeen(Ui::PanelId::StateMachine));
	CHECK(Has("Move"));
	DoubleClick("Move");
	Rest();
	CHECK(Ui::IsSeen(Ui::PanelId::AnimationGraph));
	CHECK(Has("node Blend 1D"));
	CHECK_FALSE(Has("node Moves"));
	MoveTo(OnCanvas(0.6f, 0.9f));
	Press(ImGuiKey_Backspace);
	Rest();
	CHECK(Ui::IsSeen(Ui::PanelId::StateMachine));
	Press(ImGuiKey_Backspace);
	Rest();
	CHECK(Has("node Moves"));

	// A graph that is clicked in the Content Browser is opened, too.
	Click("General");
	Rest();
	DoubleClick("Hero");
	Rest();
	CHECK(Ui::IsSeen(Ui::PanelId::AnimationGraph));
}

TEST_CASE_FIXTURE(PanelFixture, "Nodes are added by a menu, by words and out of what is dragged")
{
	const size_t before = Steps(), nodes = Graph().Nodes.size();
	MoveTo(OnCanvas(0.6f, 0.9f));
	Press(ImGuiMod_Shift | ImGuiKey_A);
	Rest();
	Click("Switch");
	Rest();
	CHECK_EQ(Steps(), before + 1);
	CHECK_EQ(LastStep(), "Add Switch");
	CHECK(FindKind(Graph(), GraphNodeKind::Switch));

	MoveTo(OnCanvas(0.6f, 0.9f));
	Press(ImGuiMod_Shift | ImGuiKey_A);
	Rest();
	Type("run");
	Rest();
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(LastStep(), "Add Run");
	REQUIRE_EQ(Graph().Nodes.size(), nodes + 2);
	CHECK_EQ(Graph().Nodes.back().Clip.ToText(), Hero.Clips["Run"]);

	// A parameter becomes a node, or goes into the input that it is dropped on.
	Drag(PlaceOf("parameter Speed"), OnCanvas(0.7f, 0.92f));
	Rest();
	CHECK_EQ(LastStep(), "Add Speed");
	CHECK_EQ(Graph().Nodes.back().Parameter, "Speed");
	Drag(PlaceOf("parameter Wave"), PlaceOf("in Switch.Switch"));
	Rest();
	const AnimationGraph graph = Graph();
	const GraphWire* wire = graph.WireInto(FindKind(graph, GraphNodeKind::Switch)->Id, "Switch");
	REQUIRE(wire);
	CHECK_EQ(graph.Find(wire->From)->Parameter, "Wave");

	for (size_t now = Steps(); now > before; now--)
		Undo();
	CHECK_EQ(Graph().Nodes.size(), nodes);
}

TEST_CASE_FIXTURE(PanelFixture, "Wires are drawn, taken off and left in the open")
{
	const auto wire = [&](const char* input) { return Graph().WireInto(13, input) != nullptr; };
	REQUIRE(wire("Once"));
	const size_t before = Steps();
	Drag(PlaceOf("in One Shot.Once"), OnCanvas(0.6f, 0.92f)); // Taken off, and let go.
	Rest();
	CHECK_FALSE(wire("Once"));
	CHECK_EQ(Steps(), before + 1);
	Drag(PlaceOf("out Idle"), PlaceOf("in One Shot.Once"));
	Rest();
	CHECK(wire("Once"));
	CHECK_EQ(Steps(), before + 2);

	// A pose does not go where a number belongs.
	Drag(PlaceOf("out Moves"), PlaceOf("in One Shot.Trigger"));
	Rest();
	CHECK_EQ(Graph().WireInto(13, "Trigger")->From, 15);

	// Let go in the open, it asks what is to go there.
	Undo();
	Drag(PlaceOf("in One Shot.Once"), OnCanvas(0.55f, 0.92f));
	Rest();
	Press(ImGuiKey_Escape);
	Rest();
	Undo();
	CHECK(wire("Once"));
}

TEST_CASE_FIXTURE(PanelFixture, "What is framed does not lie below the parameters")
{
	const auto isBeside = [&](const std::string& what) { return Item(what).Place.Min.x > Item("##Speed").Place.Max.x; };
	CHECK(isBeside("node Moves")); // As it was opened,
	MoveTo(OnCanvas(0.6f, 0.9f));
	Press(ImGuiKey_Home);
	Rest();
	CHECK(isBeside("node Moves")); // and later.
	CHECK(isBeside("node Nod"));
}

TEST_CASE_FIXTURE(PanelFixture, "Escape closes the menu of nodes, or first clears what is searched for")
{
	const auto open = [&]
	{
		MoveTo(OnCanvas(0.6f, 0.9f));
		Press(ImGuiMod_Shift | ImGuiKey_A);
		Rest();
		REQUIRE(Has("Expression"));
	};
	open();
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(Has("Expression"));
	open();
	Type("Exp");
	Rest();
	Press(ImGuiKey_Escape);
	Rest();
	CHECK(Has("Expression"));
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(Has("Expression"));
}

TEST_CASE_FIXTURE(PanelFixture, "Nodes are moved, copied, folded and deleted, each in one step")
{
	const size_t before = Steps();
	const vec2 was = Graph().Find(14)->Position;
	const ImVec2 at = PlaceOf("node Idle");
	MoveTo(at);
	Button(true);
	MoveTo({at.x + 40, at.y + 30});
	MoveTo({at.x + 80, at.y + 60});
	CHECK_EQ(Graph().Find(14)->Position, was); // Not before the button is let go.
	Button(false);
	Rest();
	CHECK_NE(Graph().Find(14)->Position, was);
	CHECK_EQ(Steps(), before + 1);

	const size_t nodes = Graph().Nodes.size();
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	MoveTo(OnCanvas(0.6f, 0.9f));
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	CHECK_EQ(Graph().Nodes.size(), nodes + 1);
	CHECK_EQ(Graph().Nodes.back().Clip.ToText(), Hero.Clips["Idle"]);
	Press(ImGuiKey_H);
	Rest();
	CHECK(Graph().Nodes.back().IsFolded);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Graph().Nodes.size(), nodes);
	CHECK_EQ(Steps(), before + 4);

	// The Output stays, whatever is chosen.
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Press(ImGuiKey_Delete);
	Rest();
	const AnimationGraph rest = Graph();
	REQUIRE(FindKind(rest, GraphNodeKind::Output));
	CHECK_FALSE(rest.Find(10));
	CHECK(rest.States.empty());
	Undo();
	CHECK_EQ(Graph().States.size(), 3);
	CHECK(Has("node Moves"));
}

TEST_CASE_FIXTURE(PanelFixture, "The poses of a blend are moved along its line")
{
	DoubleClick("node Moves");
	Rest();
	DoubleClick("Move");
	Rest();
	const auto points = [&] { return Graph().Find(40)->Points; };
	REQUIRE_EQ(points().size(), 2);
	const size_t before = Steps();
	const ImVec2 at = PlaceOf("point Blend 1D.2"), first = PlaceOf("point Blend 1D.1");
	Drag(at, {at.x - (at.x - first.x) / 2, at.y});
	Rest();
	CHECK_EQ(Steps(), before + 1);
	CHECK_LT(points()[1].x, 3.0f);
	CHECK_GT(points()[1].x, 1.4f);
	Undo();
	CHECK_EQ(points()[1].x, 3.2f);

	// A click on the line tries out how it is there: that is the parameter that goes into it, and no step.
	TypeInto("##Speed", "2");
	CHECK_EQ(Steps(), before);
	Click("node Blend 1D");
	Rest();
	Click("New Input");
	Rest();
	CHECK_EQ(points().size(), 3);
	MoveTo(PlaceOf("remove input 1"));
	ImGui::GetIO().AddMouseWheelEvent(0, -10); // Down to the last one.
	Rest();
	Click("remove input 3");
	Rest();
	CHECK_EQ(points().size(), 2);
	CHECK(Graph().WireInto(40, "2"));
}

TEST_CASE_FIXTURE(PanelFixture, "Parameters are made, renamed and deleted in their box")
{
	const auto names = [&]
	{
		std::string all;
		for (const GraphParameter& parameter : Graph().Parameters)
			all += parameter.Name + " ";
		return all;
	};
	REQUIRE_EQ(names(), "Speed Wave Nod ");
	Click("##new parameter");
	Rest();
	Click("Switch");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Aiming");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(names(), "Speed Wave Nod Aiming ");

	// What names it goes along with its name.
	DoubleClick("parameter Speed");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Pace");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(names(), "Pace Wave Nod Aiming ");
	CHECK_EQ(Graph().FindTransition(30)->Condition, "Pace > 0.1");
	CHECK_EQ(Graph().Find(43)->Parameter, "Pace");
	Undo();
	CHECK_EQ(Graph().FindTransition(30)->Condition, "Speed > 0.1");

	Click("parameter Aiming", 1);
	Rest();
	Click("Delete");
	Rest();
	CHECK_EQ(names(), "Speed Wave Nod ");

	// Trying out changes nothing of the project, until one wants to begin there.
	const size_t before = Steps();
	TypeInto("##Speed", "2.5");
	CHECK_EQ(Steps(), before);
	Click("parameter Speed", 1);
	Rest();
	Click("Make This the Start Value");
	Rest();
	CHECK_EQ(Graph().FindParameter("Speed")->Start, 2.5f);
}

TEST_CASE_FIXTURE(PanelFixture, "A Two Bone IK is given its start bone and a rotation")
{
	const size_t before = Steps();
	MoveTo(OnCanvas(0.45f, 0.6f));
	Press(ImGuiMod_Shift | ImGuiKey_A);
	Rest();
	Type("two bone");
	Rest();
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(LastStep(), "Add Two Bone IK");
	const auto limb = [&] { return *FindKind(Graph(), GraphNodeKind::TwoBoneIK); };
	const uint32_t id = limb().Id;
	Click("Two Bone IK.Joint");
	Rest();
	Type("left thigh");
	Rest();
	Click("joint LeftThigh");
	Rest();
	CHECK_EQ(limb().Joint, "LeftThigh");
	CHECK_EQ(Steps(), before + 2);

	// A rotation is typed in degrees, and they stay as they were typed.
	const auto isTurned = [](quat turn, vec3 degrees)
	{ return std::abs(glm::dot(turn, FromEulerDegrees(degrees))) > 0.99999f; };
	TypeInto("##Two Bone IK.TargetRotation y", "200");
	CHECK(isTurned(QuatOf(limb(), "TargetRotation"), {0, 200, 0}));
	TypeInto("##Two Bone IK.TargetRotation x", "10");
	CHECK(isTurned(QuatOf(limb(), "TargetRotation"), {10, 200, 0}));
	CHECK_EQ(Steps(), before + 4);

	// It goes into nothing but a Quat, and the parameter that is made for it begins with what was there.
	Drag(PlaceOf("out Moves"), PlaceOf("in Two Bone IK.TargetRotation"));
	Rest();
	CHECK_EQ(Graph().WireInto(id, "TargetRotation"), nullptr);
	Drag(PlaceOf("in Two Bone IK.TargetRotation"), OnCanvas(0.3f, 0.93f));
	Rest();
	CHECK_FALSE(Has("Expression"));
	Click("New Parameter TargetRotation");
	Rest();
	Press(ImGuiKey_Escape); // Its name can be typed at once.
	Rest();
	const AnimationGraph graph = Graph();
	const GraphWire* wire = graph.WireInto(id, "TargetRotation");
	REQUIRE(wire);
	const GraphParameter* turn = graph.FindParameter(graph.Find(wire->From)->Parameter);
	REQUIRE(turn);
	CHECK(turn->Kind == ParameterKind::Quat);
	CHECK(isTurned(turn->StartQuat, {10, 200, 0}));

	// Trying it out changes nothing of the project, until one wants to begin there.
	const size_t made = Steps();
	const std::string name = turn->Name;
	TypeInto("##" + name + " z", "30");
	CHECK_EQ(Steps(), made);
	Click("parameter " + name, 1);
	Rest();
	Click("Make This the Start Value");
	Rest();
	CHECK(isTurned(Graph().FindParameter(name)->StartQuat, {10, 200, 30}));

	// Details has it as well, and a character of its own keeps only what is different.
	const auto kept = [&]
	{
		const World& world = Editor->Shown();
		return world.TryGet<Animator>(world.Find(*EntityId::Parse(Hero.Figure)))->Parameters;
	};
	const auto typeInDetails = [&](const char* label, const char* text)
	{
		const float y = PlaceOf("Details/" + name).y;
		std::optional<ImVec2> at;
		for (const Ui::ItemBook::Item& item : Book.Items())
			if (item.Window == "Details" && item.Label == label && item.Place.Min.y < y && item.Place.Max.y > y)
				at = item.Place.GetCenter();
		REQUIRE(at);
		ClickAt(*at);
		Rest();
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
		Press(ImGuiKey_Enter);
		Rest();
	};
	CHECK(kept().empty());
	typeInDetails("##z", "0");
	REQUIRE_EQ(kept().size(), 1);
	CHECK_LT(std::abs(ToEulerDegrees(kept()[0].AsQuat(), vec3(10, 200, 0)).z), 0.1f);
	CHECK(isTurned(Graph().FindParameter(name)->StartQuat, {10, 200, 30}));
	typeInDetails("##z", "30"); // As the graph says: then it is not its own any more.
	CHECK(kept().empty());
}

TEST_CASE_FIXTURE(PanelFixture, "A Look At is given its joint, its axes and a target")
{
	const size_t before = Steps();
	MoveTo(OnCanvas(0.45f, 0.75f));
	Press(ImGuiMod_Shift | ImGuiKey_A);
	Rest();
	Type("look");
	Rest();
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(LastStep(), "Add Look At");
	const auto look = [&] { return *FindKind(Graph(), GraphNodeKind::LookAt); };
	const uint32_t id = look().Id;

	Click("Look At.Joint");
	Rest();
	Type("head");
	Rest();
	Click("joint Head");
	Rest();
	CHECK_EQ(look().Joint, "Head");
	CHECK_EQ(Steps(), before + 2);

	// Without a wire its three numbers are typed.
	TypeInto("##Look At.LookAtTarget y", "1.5");
	CHECK_EQ(Vec3Of(look(), "LookAtTarget"), vec3(0, 1.5f, 0));
	CHECK_EQ(Steps(), before + 3);

	// A Vec3 goes into nothing but a Vec3. Let go in the open, only what fits is offered.
	Drag(PlaceOf("out Moves"), PlaceOf("in Look At.LookAtTarget"));
	Rest();
	CHECK_EQ(Graph().WireInto(id, "LookAtTarget"), nullptr);
	Drag(PlaceOf("in Look At.LookAtTarget"), OnCanvas(0.3f, 0.93f));
	Rest();
	CHECK(Has("New Parameter LookAtTarget"));
	CHECK_FALSE(Has("Expression"));
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_EQ(Steps(), before + 3);

	// The parameter that is made for it begins where the numbers were.
	Drag(PlaceOf("in Look At.LookAtTarget"), OnCanvas(0.3f, 0.93f));
	Rest();
	Click("New Parameter LookAtTarget");
	Rest();
	Press(ImGuiKey_Escape); // Its name can be typed at once.
	Rest();
	const AnimationGraph graph = Graph();
	const GraphWire* wire = graph.WireInto(id, "LookAtTarget");
	REQUIRE(wire);
	const GraphParameter* target = graph.FindParameter(graph.Find(wire->From)->Parameter);
	REQUIRE(target);
	CHECK(target->Kind == ParameterKind::Vec3);
	CHECK_EQ(target->StartVec3, vec3(0, 1.5f, 0));

	// Trying it out changes nothing of the project, until one wants to begin there.
	const size_t made = Steps();
	const std::string name = target->Name;
	TypeInto("##" + name + " x", "3");
	CHECK_EQ(Steps(), made);
	Click("parameter " + name, 1);
	Rest();
	Click("Make This the Start Value");
	Rest();
	CHECK_EQ(Graph().FindParameter(name)->StartVec3, vec3(3, 1.5f, 0));

	// Details has it as well, and a character of its own keeps only what is different.
	const auto kept = [&]
	{
		const World& world = Editor->Shown();
		return world.TryGet<Animator>(world.Find(*EntityId::Parse(Hero.Figure)))->Parameters;
	};
	const auto findIn = [&](std::string_view label) -> const Ui::ItemBook::Item*
	{
		const float y = PlaceOf("Details/" + name).y;
		for (const Ui::ItemBook::Item& item : Book.Items())
			if (item.Window == "Details" && item.Label == label && item.Place.Min.y < y && item.Place.Max.y > y)
				return &item;
		return nullptr;
	};
	REQUIRE(findIn("##z"));
	ClickAt(findIn("##z")->Place.GetCenter());
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("7");
	Press(ImGuiKey_Enter);
	Rest();
	REQUIRE_EQ(kept().size(), 1);
	CHECK_EQ(kept()[0].AsVec3(), vec3(3, 1.5f, 7));
	CHECK_EQ(Graph().FindParameter(name)->StartVec3, vec3(3, 1.5f, 0));
	REQUIRE(findIn("##reset"));
	ClickAt(findIn("##reset")->Place.GetCenter());
	Rest();
	CHECK(kept().empty());
}

TEST_CASE_FIXTURE(PanelFixture, "While a game is played it shows the game's character and changes nothing")
{
	Run("Play.Start", R"({"Paused": true})");
	Rest();
	const size_t before = Steps();
	ClickAt(OnCanvas(0.6f, 0.9f));
	Press(ImGuiMod_Shift | ImGuiKey_A);
	Rest();
	CHECK_FALSE(Has("Switch"));
	Click("node Idle");
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Steps(), before);
	CHECK(Graph().Find(14));

	// Its parameters are those of the game.
	TypeInto("##Speed", "3");
	Run("Play.Step", R"({"Frames": 30})");
	Rest();
	const Json read = Run("Animator.Read", With(R"({"Entity": $1})", {Hero.Figure}));
	CHECK_EQ(read.Find("Graph")->Find("Parameters")->Find("Speed")->AsReal(), 3);
	ClickTab("State Machine");
	Rest();
	CHECK(Has("share of Move"));
	CHECK_FALSE(Has("share of Stand"));
	Run("Play.Stop");
	Rest();
	CHECK(Has("Move"));
}

TEST_CASE_FIXTURE(PanelFixture, "A game that ends while something is typed takes its character along")
{
	Run("Play.Start", R"({"Paused": true})");
	Rest();
	DoubleClick("##Speed");
	Type("2");
	MoveTo(PlaceOf("Outliner/Mannequin"));
	Run("Play.Stop");
	Button(true); // The Outliner takes it before the panel is drawn, and that waits for the number then.
	Button(false);
	Rest();
	CHECK(Has("node One Shot"));
	CHECK_FALSE(Has("share of Move"));
}

TEST_CASE_FIXTURE(PanelFixture, "The two panels work at every size")
{
	for (const char* panel : {"Animation Graph", "State Machine"})
	{
		ClickTab(panel);
		for (const ImVec2 size : {ImVec2(900, 600), ImVec2(640, 420), ImVec2(2560, 1440), ImVec2(400, 300)})
		{
			Size = size;
			Rest();
		}
		Size = {1600, 1300};
		Rest();
	}
	CHECK(Has("Stand"));
}

namespace
{

// Something with a JointAttachment, beside a figure and not below it.
struct HangingFixture : WindowFixture
{
	WalkingGraph Hero;
	std::string Lamp;

	HangingFixture()
	{
		MakeProject();
		PlaceMannequin(*this, Hero);
		Lamp = Create("Lamp");
		Run("Component.Add", With(R"({"Entities": [$1], "Component": "JointAttachment"})", {Lamp}));
		Run("Selection.Set", With(R"({"Entities": [$1]})", {Lamp}));
		Rest();
	}
	const JointAttachment& Hook() const { return Get<JointAttachment>(Lamp); }
	// Opens the list of what the row of this field can be, and looks for `words` in it.
	void OpenList(const std::string& field, std::string_view button, const char* words)
	{
		const float y = PlaceOf("Details/" + field).y;
		for (const Ui::ItemBook::Item& item : Book.Items())
			if (item.Window == "Details" && item.Label.ends_with(button) && item.Place.Min.y < y &&
				item.Place.Max.y > y)
			{
				ClickAt(item.Place.GetCenter());
				Rest();
				Type(words);
				Rest();
				return;
			}
		FAIL("there is no list in the row of ", field);
	}
	void Undo()
	{
		Run("Edit.Undo");
		Rest();
	}
};

} // namespace

TEST_CASE_FIXTURE(HangingFixture, "What hangs on a joint gets its Target and the joint from lists")
{
	const std::string figure = std::format("Mannequin###{}", Hero.Figure), joint = "RightHand###choice RightHand";
	OpenList("Joint", "##value", "");
	CHECK_FALSE(Has(joint)); // It hangs on nobody yet.
	Press(ImGuiKey_Escape);
	Rest();

	OpenList("Target", "###entity", "");
	CHECK(Has(figure));
	CHECK_FALSE(Has(std::format("Lamp###{}", Lamp))); // It has no Animator.
	Click(figure);
	Rest();
	CHECK_EQ(Hook().Target.ToText(), Hero.Figure);
	OpenList("Joint", "##value", "right hand");
	CHECK_FALSE(Has("LeftHand###choice LeftHand"));
	Click(joint);
	Rest();
	CHECK_EQ(Hook().Joint, "RightHand");
	CHECK_EQ(
		FromMatrix(WorldMatrix(Editor->Shown(), Editor->Shown().Find(*EntityId::Parse(Lamp)), Editor->Animations()))
			.Position.y,
		doctest::Approx(1).epsilon(0.5)); // At the height of a hand.
	Undo();
	CHECK_EQ(Hook().Joint, "");
	Undo();
	CHECK_FALSE(Hook().Target);

	// Below the figure it needs no Target.
	Run("Entity.Reparent", With(R"({"Entities": [$1], "Parent": $2})", {Lamp, Hero.Figure}));
	Rest();
	OpenList("Joint", "##value", "right hand");
	CHECK(Has(joint));
	Press(ImGuiKey_Escape); // The words first, then the list.
	Press(ImGuiKey_Escape);
	Rest();

	// Several get the same one.
	const std::string other = Create("Other", Hero.Figure);
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "JointAttachment"})", {other}));
	Run("Selection.Set", With(R"({"Entities": [$1, $2]})", {other, Lamp}));
	Rest();
	OpenList("Joint", "##value", "right hand");
	Click(joint);
	Rest();
	CHECK_EQ(Hook().Joint, "RightHand");
	CHECK_EQ(Get<JointAttachment>(other).Joint, "RightHand");
}

TEST_CASE_FIXTURE(HangingFixture, "What hangs on a joint by its position only is turned by its rings")
{
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "JointAttachment", "Values": {"Target": $2,
			"Joint": "RightHand", "SkipRotation": true}})",
							 {Lamp, Hero.Figure}));
	Run("View.Frame", With(R"({"Entities": [$1]})", {Lamp}));
	Press(ImGuiKey_E);
	Rest();
	const quat before = Get<Transform>(Lamp).Rotation;
	const size_t steps = Editor->GetHistory().Position();
	const ImVec2 ring = PlaceOf("Viewport/Rotate Y");
	Drag(ring, {ring.x + 60, ring.y});
	Rest();
	CHECK_LT(std::abs(glm::dot(Get<Transform>(Lamp).Rotation, before)), 0.999f);
	CHECK_EQ(Editor->GetHistory().Position(), steps + 1);
	CHECK_EQ(Get<Transform>(Lamp).Position, vec3(0));
}

TEST_CASE_FIXTURE(PanelFixture, "Details lists the parameters of an Animator's graph, each with its value")
{
	Run("AnimationGraph.Add",
		With(R"({"Graph": $1, "Parameters": [{"Name": "OnGround", "Kind": "Switch", "Start": 1}]})", {Hero.Graph}));
	Rest();
	// In the row of one of them.
	const auto findIn = [&](const std::string& parameter, std::string_view label) -> const Ui::ItemBook::Item*
	{
		const float y = PlaceOf("Details/" + parameter).y;
		for (const Ui::ItemBook::Item& item : Book.Items())
			if (item.Window == "Details" && item.Label == label && item.Place.Min.y < y && item.Place.Max.y > y)
				return &item;
		return nullptr;
	};
	const auto press = [&](const std::string& parameter, std::string_view label)
	{
		const Ui::ItemBook::Item* item = findIn(parameter, label);
		REQUIRE(item);
		ClickAt(item->Place.GetCenter());
		Rest();
	};
	const auto type = [&](const char* text)
	{
		press("Speed", "##value");
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
		Press(ImGuiKey_Enter);
		Rest();
	};
	const auto setAt = [&](const std::string& entity)
	{
		std::string text;
		const World& world = Editor->Shown();
		for (const AnimatorParameter& each : world.TryGet<Animator>(world.Find(*EntityId::Parse(entity)))->Parameters)
			text += std::format("{}{} {:g}", text.empty() ? "" : ", ", each.Name, each.Value);
		return text;
	};
	for (const char* name : {"Speed", "Wave", "Nod", "OnGround"}) // As scripts have to write them.
		CHECK(Has("Details/" + std::string(name)));
	CHECK_FALSE(Has("Details/Parameters")); // The list itself is not shown beside them.
	CHECK_FALSE(findIn("Speed", "##reset"));

	const size_t before = Steps();
	type("2.5");
	CHECK_EQ(setAt(Hero.Figure), "Speed 2.5");
	CHECK_EQ(Steps(), before + 1);
	press("OnGround", "##value");
	CHECK_EQ(setAt(Hero.Figure), "OnGround 0, Speed 2.5"); // By their names: another order would mean the same.
	CHECK_EQ(Graph().FindParameter("OnGround")->Start, 1); // The graph stays as it is: others play it too.
	type("9");                                             // More than its limit.
	CHECK_EQ(setAt(Hero.Figure), "OnGround 0, Speed 4");

	// Back to what the graph says: then nothing of it is kept, and it follows the graph again.
	press("Speed", "##reset");
	CHECK_EQ(setAt(Hero.Figure), "OnGround 0");
	CHECK_FALSE(findIn("Speed", "##reset"));
	press("OnGround", "##value");
	CHECK_EQ(setAt(Hero.Figure), "");
	Undo();
	CHECK_EQ(setAt(Hero.Figure), "OnGround 0");

	// Several characters: only what is changed becomes the same.
	const std::string other = Run("Entity.Duplicate", With(R"({"Entities": [$1]})", {Hero.Figure}))
								  .Find("Entities")
								  ->AsArray()
								  .at(0)
								  .AsString();
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Parameters": []}})", {other}));
	Run("Selection.Set", With(R"({"Entities": [$1, $2]})", {Hero.Figure, other}));
	Rest();
	const size_t both = Steps();
	type("3");
	CHECK_EQ(setAt(Hero.Figure), "OnGround 0, Speed 3");
	CHECK_EQ(setAt(other), "Speed 3");
	CHECK_EQ(Steps(), both + 1);
	Undo();
	CHECK_EQ(setAt(Hero.Figure), "OnGround 0");
	CHECK_EQ(setAt(other), "");

	// What the graph does not have is said, and can be taken out.
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Parameters": [{"Name": "Gone", "Value": 1}]}})",
			{other}));
	Run("Selection.Set", With(R"({"Entities": [$1]})", {other}));
	Rest();
	Click("Details/##take out Gone");
	Rest();
	CHECK_EQ(setAt(other), "");
	CHECK_FALSE(Has("Details/##take out Gone"));

	// A copy of a prefab goes by what the prefab says, not the graph, and by itself in each of them.
	Run("Component.Set",
		With(
			R"({"Entities": [$1], "Component": "Animator", "Values": {"Parameters": [{"Name": "Speed", "Value": 3}]}})",
			{Hero.Figure}));
	Run("Prefab.Create", With(R"({"Entity": $1, "Path": "Hero.prefab"})", {Hero.Figure}));
	const std::string copy =
		Run("Prefab.Place", With(R"({"Prefab": $1})", {Editor->Assets().FindFile("Hero.prefab")->Id.ToText()}))
			.Find("Entity")
			->AsString();
	Run("Selection.Set", With(R"({"Entities": [$1]})", {copy}));
	Rest();
	CHECK_EQ(setAt(copy), "Speed 3");
	CHECK_FALSE(findIn("Speed", "##reset"));
	type("2");
	CHECK_EQ(setAt(copy), "Speed 2");
	CHECK(findIn("Speed", "##reset"));
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Parameters[OnGround]": {"Name": "OnGround"}}})",
			{Hero.Figure}));
	Run("Prefab.Apply", With(R"({"Entity": $1})", {Hero.Figure}));
	Rest();
	CHECK_EQ(setAt(copy), "OnGround 0, Speed 2");
	CHECK_FALSE(findIn("OnGround", "##reset"));
	press("Speed", "##reset");
	CHECK_EQ(setAt(copy), "OnGround 0, Speed 3");
	press("OnGround", "##value"); // As the graph says is something of its own, too.
	CHECK_EQ(setAt(copy), "Speed 3");
	CHECK(findIn("OnGround", "##reset"));
	press("OnGround", "##reset");
	CHECK_EQ(setAt(copy), "OnGround 0, Speed 3");
	CHECK(Run("Prefab.Changes", With(R"({"Entity": $1})", {copy})).Find("Changes")->AsArray().empty());

	// Without a graph there is nothing to tell it.
	Run("Selection.Set", With(R"({"Entities": [$1]})", {other}));
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Graph": null}})", {other}));
	Rest();
	CHECK_FALSE(Has("Details/graph parameters"));
	CHECK_FALSE(Has("Details/OnGround"));
}

TEST_CASE_FIXTURE(PanelFixture, "A model's clip that a graph plays gets its own file there as well")
{
	const auto count = [&](const std::string& clip)
	{
		const AnimationGraph graph = Graph();
		return std::ranges::count(graph.Nodes, *AssetId::Parse(clip), &GraphNode::Clip);
	};
	const std::string walk = Hero.Clips["Walk"];
	REQUIRE_EQ(count(walk), 1);
	Shared().Show(Ui::PanelId::Timeline);
	Rest();
	Click("clip Walk");
	Rest();
	const size_t before = Editor->GetHistory().Position();
	Press(ImGuiKey_A);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Editor->GetHistory().Position(), before + 1); // All of it.
	CHECK_EQ(count(walk), 0);
	std::string made;
	for (const AssetEntry* entry : Editor->Assets().All())
		if (entry->Path == "Animations/Walk.animation")
			made = entry->Id.ToText();
	REQUIRE_FALSE(made.empty());
	CHECK_EQ(count(made), 1);
	CHECK_NE(Shared().LastRemark.Text.find("plays it"), std::string::npos);
	Run("Edit.Undo");
	Rest();
	CHECK_EQ(count(walk), 1);
	CHECK_FALSE(Item("##delete clip").IsEnabled); // The model's again.

	// One that the graph does not have is played by nobody, although it is among the motions.
	Run("AnimationGraph.Set",
		With(R"({"Graph": $1, "Parts": [{"Id": 41, "Clip": $2}]})", {Hero.Graph, Hero.Clips["Run"]}));
	Rest();
	Press(ImGuiKey_A);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_NE(Shared().LastRemark.Text.find("is a file of the project now"), std::string::npos);
	CHECK_EQ(Shared().LastRemark.Text.find("plays it"), std::string::npos);
}

TEST_CASE_FIXTURE(PanelFixture, "A graph does not get a clip again whose file is gone")
{
	const auto count = [&](const std::string& clip)
	{
		const AnimationGraph graph = Graph();
		return std::ranges::count(graph.Nodes, *AssetId::Parse(clip), &GraphNode::Clip);
	};
	// So the step changes files only, and nothing of the scene.
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Motions": []}})", {Hero.Figure}));
	Shared().Show(Ui::PanelId::Timeline);
	Rest();
	Click("clip Walk");
	Rest();
	Press(ImGuiKey_A);
	Press(ImGuiKey_Delete);
	Rest();
	REQUIRE_EQ(count(Hero.Clips["Walk"]), 0);
	Run("Edit.Undo");
	Rest();
	Run("File.Delete", R"({"Paths": ["Animations/Walk.animation"]})");
	Rest();
	CHECK_NE(FailureOf("Edit.Redo").find("deleted since"), std::string::npos);
	CHECK_EQ(count(Hero.Clips["Walk"]), 1);
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("StatesPanel");

TEST_CASE_FIXTURE(StatesFixture, "The State Machine shows the states and goes through them")
{
	for (const char* name : {"Entry", "Any state", "Stand", "Move", "Greet", "arrow Stand > Move", "arrow Move > Stand",
			 "arrow Any state > Greet", "arrow Greet > Stand"})
	{
		INFO(name);
		CHECK(Has(name));
	}
	CHECK(Has("share of Stand"));
	CHECK_FALSE(Has("share of Move"));
	TypeInto("##Speed", "2");
	CHECK(Has("share of Move"));
	for (int i = 0; i < 20; i++)
		Step();
	CHECK_FALSE(Has("share of Stand"));
	Click("Wave"); // The trigger's button.
	Rest();
	CHECK(Has("share of Greet"));
	const size_t before = Steps();
	Click("Stand", 1);
	Rest();
	Click("Go to This State Now");
	for (int i = 0; i < 20; i++)
		Step();
	CHECK_FALSE(Has("share of Greet"));
	CHECK_EQ(Steps(), before);
}

TEST_CASE_FIXTURE(StatesFixture, "A double click makes a state, and its name is typed at once")
{
	const size_t before = Steps();
	const ImVec2 at = OnCanvas(0.55f, 0.92f);
	ClickAt(at);
	ClickAt(at);
	Rest();
	CHECK_EQ(LastStep(), "New state");
	REQUIRE(Has("##state name"));
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Fall");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(Steps(), before + 2);
	const AnimationGraph graph = Graph();
	REQUIRE(FindState(graph, "Fall"));
	CHECK_FALSE(Has("##state name"));
	CHECK(Has("Fall"));
	CHECK(graph.OutputOf(FindState(graph, "Fall")->Id)); // It has nodes of its own.

	// A name that is taken is made another one, and that is said.
	Click("Fall");
	Press(ImGuiKey_F2);
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Stand");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_FALSE(FindState(Graph(), "Fall"));
	CHECK_EQ(Graph().States.size(), 4);
	CHECK_NE(Said().find("There is a state Stand already"), std::string::npos);
	CHECK_EQ(Graph().FindState(20)->Name, "Stand");
}

TEST_CASE_FIXTURE(StatesFixture, "Arrows are drawn from edge to state, and given a condition at the side")
{
	const size_t before = Steps(), out = CountOut(22);
	Drag(PlaceOf("edge of Greet"), PlaceOf("Move"));
	Rest();
	CHECK_EQ(Steps(), before + 1);
	REQUIRE_EQ(CountOut(22), out + 1);
	CHECK(Has("arrow Greet > Move"));
	const uint32_t made = Graph().Transitions.back().Id;
	CHECK(Graph().Transitions.back().Condition.empty());

	// It is chosen at once.
	DoubleClick("condition");
	Type("Speed > 1 and time > 0.5");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(Graph().FindTransition(made)->Condition, "Speed > 1 and time > 0.5");
	TypeInto("##transition length", "0.5");
	CHECK_EQ(Graph().FindTransition(made)->Seconds, 0.5f);
	TypeInto("##priority", "3");
	CHECK_EQ(Graph().FindTransition(made)->Priority, 3);
	Click("Linear");
	Rest();
	CHECK_EQ(Graph().FindTransition(made)->Curve, TransitionCurve::Linear);
	Click("The End");
	Rest();
	CHECK_EQ(Graph().FindTransition(made)->Wait, TransitionWait::Finished);
	Click("transition off");
	Rest();
	CHECK(Graph().FindTransition(made)->IsOff);
	CHECK_EQ(Steps(), before + 7);

	// A half that was typed is wrong, and stays so that it can be put right.
	Click("arrow Stand > Move");
	Rest();
	DoubleClick("condition");
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Speed >");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(Graph().FindTransition(30)->Condition, "Speed >");
	CHECK(Has("graph problem"));
}

TEST_CASE_FIXTURE(StatesFixture, "An arrow into the open makes the state it leads to")
{
	const size_t before = Steps();
	Drag(PlaceOf("edge of Move"), OnCanvas(0.55f, 0.92f));
	Rest();
	CHECK_EQ(Steps(), before + 1); // Both in one.
	const AnimationGraph graph = Graph();
	REQUIRE_EQ(graph.States.size(), 4);
	CHECK_EQ(graph.Transitions.back().From, 21);
	CHECK_EQ(graph.Transitions.back().To, graph.States.back().Id);
	CHECK(Has("##state name"));
	Press(ImGuiKey_Escape);
	Rest();
	Undo();
	CHECK_EQ(Graph().States.size(), 3);
}

TEST_CASE_FIXTURE(StatesFixture, "Entry says where it begins, and arrows are led elsewhere")
{
	CHECK_EQ(Graph().Find(10)->First, 20);
	Drag(PlaceOf("edge of Entry"), PlaceOf("Move"));
	Rest();
	CHECK_EQ(Graph().Find(10)->First, 21);
	CHECK_EQ(LastStep(), "Begin in Move");

	const size_t before = Steps();
	Drag(PlaceOf("head of Any state > Greet"), PlaceOf("Move"));
	Rest();
	CHECK_EQ(Graph().FindTransition(32)->To, 21);
	CHECK_EQ(Graph().FindTransition(32)->Condition, "Wave");
	CHECK_EQ(Steps(), before + 1);

	Drag(PlaceOf("edge of Move"), PlaceOf("Entry"));
	Rest();
	CHECK_EQ(Said(), "Nothing leads to Entry");
	CHECK_EQ(Steps(), before + 1);
}

TEST_CASE_FIXTURE(StatesFixture, "The menus of states and arrows")
{
	Click("Greet", 1);
	Rest();
	Click("Begin Here");
	Rest();
	CHECK_EQ(Graph().Find(10)->First, 22);

	Click("arrow Stand > Move", 1);
	Rest();
	Click("Turn It Round");
	Rest();
	CHECK_EQ(Graph().FindTransition(30)->From, 21);
	CHECK_EQ(Graph().FindTransition(30)->To, 20);
	Undo();
	Click("arrow Stand > Move");
	Press(ImGuiKey_M);
	Rest();
	CHECK(Graph().FindTransition(30)->IsOff);
	Press(ImGuiKey_M);
	Rest();
	CHECK_FALSE(Graph().FindTransition(30)->IsOff);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_FALSE(Graph().FindTransition(30));

	// A state goes with all that leads to it.
	Click("Greet");
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_FALSE(Graph().FindState(22));
	CHECK_FALSE(Graph().FindTransition(32));
	Undo();
	CHECK(Graph().FindState(22));
	CHECK(Graph().FindTransition(32));
}

TEST_CASE_FIXTURE(StatesFixture, "States are copied, and moved in one step")
{
	Click("Stand");
	Press(ImGuiMod_Shift | ImGuiKey_D);
	MoveTo(OnCanvas(0.5f, 0.85f));
	MoveTo(OnCanvas(0.55f, 0.92f));
	const size_t before = Steps();
	ClickAt(OnCanvas(0.55f, 0.92f));
	Rest();
	CHECK_EQ(Steps(), before + 1);
	CHECK_EQ(LastStep(), "Duplicate state");
	const AnimationGraph graph = Graph();
	REQUIRE_EQ(graph.States.size(), 4);
	const GraphNode* clip = FindKind(graph, GraphNodeKind::Clip, graph.States.back().Id);
	REQUIRE(clip); // With what is in it.
	CHECK_EQ(clip->Clip.ToText(), Hero.Clips["Idle"]);

	const vec2 was = Graph().FindState(22)->Position;
	const ImVec2 at = PlaceOf("Greet");
	Drag(at, {at.x + 60, at.y + 40});
	Rest();
	CHECK_NE(Graph().FindState(22)->Position, was);
	CHECK_EQ(Steps(), before + 2);

	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	CHECK_EQ(Graph().States.size(), 5);
}

TEST_CASE_FIXTURE(StatesFixture, "A parameter may be called like a menu beside it")
{
	DoubleClick("parameter Wave");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Compare");
	Press(ImGuiKey_Enter);
	Rest();
	Click("arrow Stand > Move");
	Rest();
	Click("condition names");
	Rest();
	// The menu stands above the next one. The fixture sees to it that it is not one with the parameter.
	const ImVec2 join = PlaceOf("Join");
	MoveTo({join.x, 2 * join.y - PlaceOf("Work Out").y});
	Rest();
	Click("Compare###use Compare");
	Rest();
	CHECK_EQ(Graph().FindTransition(30)->Condition, "Speed > 0.1 Compare");
}

TEST_CASE_FIXTURE(StatesFixture, "Clips and parameters are dropped where they belong")
{
	// Onto an arrow: into its condition.
	Drag(PlaceOf("parameter Wave"), PlaceOf("arrow Stand > Move"));
	Rest();
	CHECK_EQ(Graph().FindTransition(30)->Condition, "Speed > 0.1 and Wave");
	const size_t before = Steps();
	Drag(PlaceOf("parameter Wave"), PlaceOf("arrow Stand > Move")); // It asks for that already.
	Rest();
	CHECK_EQ(Steps(), before);
	Drag(PlaceOf("parameter Speed"), PlaceOf("condition")); // The same at the side: it was chosen by the drop.
	Rest();
	CHECK_EQ(Graph().FindTransition(30)->Condition, "Speed > 0.1 and Wave and Speed > 0");

	// A clip comes out of the menu, onto a state that has one or into a new one.
	Click("Stand");
	Rest();
	Click("state's clip");
	Rest();
	Click("Run###clip " + Hero.Clips["Run"]);
	Rest();
	{
		const AnimationGraph now = Graph();
		CHECK_EQ(FindKind(now, GraphNodeKind::Clip, 20)->Clip.ToText(), Hero.Clips["Run"]);
	}
	ClickAt(OnCanvas(0.55f, 0.92f), 1);
	Rest();
	Click("New State from a Clip...");
	Rest();
	Click("Walk###clip " + Hero.Clips["Walk"]);
	Rest();
	const AnimationGraph graph = Graph();
	REQUIRE(FindState(graph, "Walk"));
	CHECK_EQ(FindKind(graph, GraphNodeKind::Clip, FindState(graph, "Walk")->Id)->Clip.ToText(), Hero.Clips["Walk"]);
}

TEST_SUITE_END();
