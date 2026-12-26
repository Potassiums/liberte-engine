// Every page of the window is ready to be worked on when nothing is open in it: no button has to be pressed first. The
// first thing that is done makes the file, in the same step of the history. Decision 207; a page that is added later
// gets its test here.
#include "Editor/WalkingGraph.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Assets/Material.h"
#include "Engine/Core/File.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/ShaderGraph/ShaderGraph.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct BlankFixture : WindowFixture
{
	WalkingGraph Hero; // Has a character, but no graph.

	explicit BlankFixture(bool hasCharacter = true)
		: WindowFixture(false, {1600, 1300}, 1, MakeEngineSystems())
	{
		MakeProject();
		HalveBelowViewport();
		if (hasCharacter)
			PlaceMannequin(*this, Hero);
		Click("Animation");
		Rest();
	}
	void Turn(const char* panel)
	{
		ClickTab(panel);
		Rest();
	}
	// Of the files of the project itself.
	std::vector<std::string> Files(std::string_view kind)
	{
		std::vector<std::string> paths;
		for (const AssetEntry* entry : Editor->Assets().All())
			if (entry->Kind == kind && !entry->Whole && Editor->Assets().EditableTypeOf(entry->Id))
				paths.push_back(entry->Path);
		return paths;
	}
	std::vector<std::string> Graphs() { return Files(AnimationGraph::s_AssetKind); }
	AssetId GraphFile()
	{
		REQUIRE_EQ(Graphs().size(), 1);
		return Editor->Assets().FindFile(Graphs()[0])->Id;
	}
	AnimationGraph Graph() { return **Editor->Assets().Load<AnimationGraph>(GraphFile()); }
	const GraphNode* FindKind(const AnimationGraph& graph, GraphNodeKind kind) const
	{
		const auto found = std::ranges::find_if(
			graph.Nodes, [&](const GraphNode& node) { return node.Kind == kind && node.State == 0; });
		return found == graph.Nodes.end() ? nullptr : &*found;
	}
	AssetId Played() const { return Get<Animator>(Hero.Figure).Graph; }
	size_t Steps() const { return Editor->GetHistory().Position(); }
	std::string LastStep() const { return Editor->GetHistory().Steps()[Steps() - 1].Label; }
	void Do(const char* command)
	{
		Run(command);
		Rest();
	}
	ImVec2 OnCanvas(float x, float y) const
	{
		const ImRect place = Item("canvas").Place;
		return {place.Min.x + place.GetWidth() * x, place.Min.y + place.GetHeight() * y};
	}
	// With the right mouse button, and then one entry of the menu.
	void Add(ImVec2 at, const char* entry)
	{
		ClickAt(at, 1);
		Rest();
		Click(entry);
		Rest();
	}
	void AddState(ImVec2 at)
	{
		ClickAt(at);
		ClickAt(at);
		Rest();
		Press(ImGuiKey_Escape); // Its name may stay as it is.
		Rest();
	}
	void TakeAway(const std::string& path)
	{
		std::filesystem::remove(Editor->ProjectFolder() / PathFromUtf8(path));
		Do("Asset.Refresh");
	}
	// With what says who it is: another file in its place is another asset.
	void Delete(const std::string& path)
	{
		std::filesystem::remove(Editor->ProjectFolder() / PathFromUtf8(path + ".asset"));
		TakeAway(path);
	}
	std::string Said() { return Shared().LastRemark.Text; }
};

struct EmptyFixture : BlankFixture // Nothing in the scene, nothing in the project.
{
	EmptyFixture()
		: BlankFixture(false)
	{
	}
};

// Two characters whose joints have other names, and neither has a clip.
struct StillFixture : EmptyFixture
{
	std::string Figure, Arm;

	StillFixture()
	{
		Figure = PlaceStill(*this, "Assets/Mannequin/Mannequin.glb", "Figure");
		Arm = PlaceStill(*this, "Projects/Features/Models/Arm.glb", "Arm");
		Take(Figure);
	}
	void Take(const std::string& character)
	{
		Run("Selection.Set", With(R"({"Entities": [$1]})", {character}));
		Rest();
	}
	// One of its joints is turned, and gets a key.
	void Key(const std::string& joint, const char* degrees)
	{
		Click("joint " + joint);
		Rest();
		Click("value Rotation Y");
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(degrees);
		Press(ImGuiKey_Enter);
		Rest();
		Click("##set key");
		Rest();
	}
	// What it does when the game begins. Null: nothing.
	AssetId PlayedBy(const std::string& character)
	{
		const Animator animator = Get<Animator>(character);
		const Motion* motion = animator.Graph ? nullptr : animator.Find(animator.Playing);
		return motion && !motion->Clips.empty() ? motion->Clips[0].Clip : AssetId();
	}
	AssetId IdOf(const std::string& path)
	{
		const AssetEntry* entry = Editor->Assets().FindFile(path);
		REQUIRE(entry);
		return entry->Id;
	}
	std::vector<std::string> Clips() { return Files(Animation::s_AssetKind); }
	size_t CountJoints(const std::string& path)
	{
		return Run("Animation.Read", With(R"({"Animation": $1})", {IdOf(path).ToText()}))
			.Find("Joints")
			->AsArray()
			.size();
	}
};

// As a plugin brings them: a clip that lies in no file of the project.
struct ClipProvider : AssetProvider
{
	Animation Given;

	std::string Name() const override { return "Library"; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		return std::vector<ProvidedAsset>{{"Nod", Animation::s_AssetKind, "Given/Nod"}};
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override
	{
		return std::shared_ptr<const void>(std::make_shared<const Animation>(Given));
	}
};

struct MovingFixture : StillFixture // And one with clips in its model, whose joints have the names of Figure's.
{
	MovingFixture() { PlaceMannequin(*this, Hero); }
};

} // namespace

TEST_SUITE_BEGIN("BlankPages");

// --- the Animation Graph ---

TEST_CASE_FIXTURE(BlankFixture, "The Animation Graph is an empty page, and the first node makes its file")
{
	Turn("Animation Graph");
	REQUIRE(Has("node Output Pose"));
	CHECK_FALSE(Has("New Graph"));
	CHECK(Has("character picture"));
	CHECK(Item("Add").IsEnabled);
	CHECK_FALSE(Has("graph problem")); // Nobody has done anything wrong yet.
	CHECK(Graphs().empty());           // Looking at it makes nothing.

	const size_t before = Steps();
	const ImVec2 output = PlaceOf("node Output Pose");
	Add(OnCanvas(0.6f, 0.85f), "Switch");
	CHECK_EQ(Steps(), before + 1);
	CHECK_EQ(LastStep(), "Add Switch");
	REQUIRE_EQ(Graphs(), std::vector<std::string>{"Animations/Mannequin Graph.animationgraph"});
	CHECK_EQ(Graph().Nodes.size(), 2);
	CHECK_EQ(Played(), GraphFile());
	CHECK(Has("graph problem")); // Now it matters that nothing goes into the Output.
	// Nothing jumps because of it.
	CHECK(Has("node Switch"));
	CHECK_EQ(PlaceOf("node Output Pose").x, output.x);
	CHECK_EQ(PlaceOf("node Output Pose").y, output.y);
	CHECK(Has("Mannequin Graph###graph"));

	Do("Edit.Undo");
	CHECK_EQ(Steps(), before);
	CHECK_FALSE(Played());
	CHECK_EQ(Graph().Nodes.size(), 1);
	CHECK(Has("node Output Pose"));
	Do("Edit.Redo");
	CHECK_EQ(Played(), GraphFile());
	CHECK(Has("node Switch"));

	// The next one goes into the same file.
	Add(OnCanvas(0.3f, 0.85f), "Expression");
	CHECK_EQ(Graph().Nodes.size(), 3);
	CHECK_EQ(Steps(), before + 2);
}

TEST_CASE_FIXTURE(BlankFixture, "What is only moved on an empty page makes no file, and stays where it was put")
{
	Turn("Animation Graph");
	REQUIRE(Has("node Output Pose"));
	const size_t before = Steps();
	const ImVec2 at = PlaceOf("node Output Pose");
	Drag(at, {at.x + 60, at.y + 40});
	Rest();
	const ImVec2 now = PlaceOf("node Output Pose");
	CHECK_GT(now.x, at.x + 30);
	CHECK(Graphs().empty());
	CHECK_EQ(Steps(), before);

	Add(OnCanvas(0.6f, 0.85f), "Switch");
	CHECK_EQ(Steps(), before + 1);
	CHECK_NE(FindKind(Graph(), GraphNodeKind::Output)->Position, AnimationGraph().OutputOf(0)->Position);
	CHECK_EQ(PlaceOf("node Output Pose").x, now.x);
}

TEST_CASE_FIXTURE(BlankFixture, "A clip that is chosen on an empty page becomes a node of a new graph")
{
	Turn("Animation Graph");
	const size_t before = Steps();
	Add(OnCanvas(0.4f, 0.85f), "Clip...");
	Click("Walk###clip " + Hero.Clips["Walk"]);
	Rest();
	const AnimationGraph graph = Graph();
	const GraphNode* clip = FindKind(graph, GraphNodeKind::Clip);
	REQUIRE(clip);
	CHECK_EQ(clip->Clip.ToText(), Hero.Clips["Walk"]);
	CHECK(Has("node Walk"));
	CHECK_EQ(Steps(), before + 1);
	CHECK_EQ(Played(), GraphFile());
}

TEST_CASE_FIXTURE(BlankFixture, "The first parameter makes the file of a graph too, and is named at once")
{
	Turn("Animation Graph");
	REQUIRE(Has("##new parameter"));
	const size_t before = Steps();
	Click("##new parameter");
	Rest();
	Click("Number");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Speed");
	Press(ImGuiKey_Enter);
	Rest();
	REQUIRE_EQ(Graph().Parameters.size(), 1);
	CHECK_EQ(Graph().Parameters[0].Name, "Speed");
	CHECK_EQ(Steps(), before + 2); // That it is there, and what it is called.
	CHECK_EQ(Played(), GraphFile());
	CHECK(Has("parameter Speed"));
}

TEST_CASE_FIXTURE(BlankFixture, "A graph that does what the character did before is made from the menu of graphs")
{
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Motions": [
		{"Name": "Idle", "Clips": [{"Clip": $2}]}, {"Name": "Walk", "Clips": [{"Clip": $3}]}]}})",
							 {Hero.Figure, Hero.Clips["Idle"], Hero.Clips["Walk"]}));
	Turn("Animation Graph");
	const size_t before = Steps();
	Click("Graph###graph");
	Rest();
	Click("New from What It Does");
	Rest();
	CHECK_EQ(Graph().States.size(), 2);
	CHECK_EQ(Played(), GraphFile());
	CHECK(Has("out Motions"));
	CHECK_EQ(Steps(), before + 1);

	// Another one is chosen by its name, and given to the character.
	const AssetId first = Played();
	Click("Mannequin Graph###graph");
	Rest();
	Click("New Graph");
	Rest();
	CHECK(Has("Mannequin Graph 2###graph"));
	CHECK(Played());
	CHECK_NE(Played(), first);
}

TEST_CASE_FIXTURE(BlankFixture, "While a game is played nothing is added to an empty page")
{
	Run("Play.Start", R"({"Paused": true})");
	Turn("Animation Graph");
	ClickAt(OnCanvas(0.6f, 0.85f), 1);
	Rest();
	CHECK_FALSE(Has("Switch"));
	Press(ImGuiMod_Shift | ImGuiKey_A);
	Rest();
	CHECK_FALSE(Has("Switch"));
	Drag(PlaceOf("in Output Pose.Pose"), OnCanvas(0.6f, 0.85f)); // Else it asks which node goes there.
	Rest();
	CHECK_FALSE(Has("Switch"));
	Turn("State Machine");
	const ImVec2 at = OnCanvas(0.7f, 0.8f);
	ClickAt(at);
	ClickAt(at);
	Rest();
	CHECK_FALSE(Has("##state name"));
	ClickAt(at, 1);
	Rest();
	CHECK_FALSE(Item("New State").IsEnabled);
	Press(ImGuiKey_Escape);
	Rest();
	Drag(PlaceOf("edge of Any state"), OnCanvas(0.75f, 0.85f));
	Rest();
	CHECK_NE(Said().find("game is being played"), std::string::npos);
	CHECK_FALSE(Has("##state name"));
	Do("Play.Stop");
	CHECK(Graphs().empty());
	CHECK(Has("Entry"));
	CHECK_FALSE(Has("State"));
}

TEST_CASE_FIXTURE(BlankFixture, "What cannot go onto an empty page leaves no file behind")
{
	// Nodes and states whose clip is gone since they were copied.
	const std::string own = Run("Asset.Create", R"({"Path": "Own.animation"})").Find("Asset")->AsString();
	Rest();
	const char* panel = "";
	SUBCASE("nodes")
	{
		Turn(panel = "Animation Graph");
		Add(OnCanvas(0.4f, 0.85f), "Clip...");
	}
	SUBCASE("states")
	{
		Turn(panel = "State Machine");
		Add(OnCanvas(0.7f, 0.8f), "New State from a Clip...");
	}
	Click("Own###clip " + own);
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	Do("Edit.Undo");
	TakeAway("Own.animation");
	TakeAway(Graphs().at(0));
	REQUIRE(Graphs().empty());
	const size_t before = Steps();
	for (int i = 0; i < 2; i++)
	{
		MoveTo(OnCanvas(0.6f, 0.8f));
		Press(ImGuiMod_Ctrl | ImGuiKey_V);
		Rest();
		CHECK_NE(Said().find("Own.animation"), std::string::npos); // It says what is missing.
		CHECK(Graphs().empty());
		CHECK_FALSE(Played());
	}
	CHECK_EQ(Steps(), before);
	CHECK(Has("canvas"));
}

TEST_CASE_FIXTURE(BlankFixture, "Undone and begun once more, the graph goes to the character again")
{
	const size_t before = Steps();
	SUBCASE("with a node")
	{
		Turn("Animation Graph");
		Add(OnCanvas(0.6f, 0.85f), "Switch");
		Do("Edit.Undo");
		REQUIRE_FALSE(Played());
		// What is only moved is no beginning.
		const ImVec2 at = PlaceOf("node Output Pose");
		Drag(at, {at.x + 60, at.y + 40});
		Rest();
		CHECK_FALSE(Played());
		Do("Edit.Undo");
		Add(OnCanvas(0.6f, 0.85f), "Expression");
	}
	SUBCASE("with a state")
	{
		Turn("State Machine");
		AddState(OnCanvas(0.7f, 0.8f));
		Do("Edit.Undo");
		REQUIRE_FALSE(Played());
		AddState(OnCanvas(0.6f, 0.7f));
	}
	SUBCASE("with a parameter")
	{
		Turn("Animation Graph");
		for (int i = 0; i < 2; i++)
		{
			if (i > 0)
				Do("Edit.Undo");
			REQUIRE_FALSE(Played());
			Click("##new parameter");
			Rest();
			Click("Number");
			Rest();
			Press(ImGuiKey_Escape);
			Rest();
		}
	}
	CHECK_EQ(Steps(), before + 1);
	CHECK_EQ(Played(), GraphFile());
}

TEST_CASE_FIXTURE(BlankFixture, "A character whose graph is gone is given the one that is begun, also after an undo")
{
	const std::string gone =
		Run("AnimationGraph.Create", R"({"Path": "Gone.animationgraph"})").Find("Asset")->AsString();
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Graph": $2}})", {Hero.Figure, gone}));
	Delete("Gone.animationgraph");
	Turn("Animation Graph");
	Add(OnCanvas(0.6f, 0.85f), "Switch");
	CHECK_EQ(Played(), GraphFile());
	Do("Edit.Undo");
	REQUIRE_NE(Played(), GraphFile());
	Add(OnCanvas(0.6f, 0.85f), "Expression");
	CHECK_EQ(Graph().Nodes.size(), 2);
	CHECK_EQ(Played(), GraphFile());
}

TEST_CASE_FIXTURE(BlankFixture, "When another graph that was open is gone, the character's own is shown and kept")
{
	Turn("Animation Graph");
	Add(OnCanvas(0.6f, 0.85f), "Switch");
	const AssetId own = Played();
	const std::string other =
		Run("AnimationGraph.Create", R"({"Path": "Other.animationgraph"})").Find("Asset")->AsString();
	Rest();
	Click("Mannequin Graph###graph");
	Rest();
	Click("Other###graph " + other);
	Rest();
	REQUIRE_FALSE(Has("node Switch"));
	TakeAway("Other.animationgraph");
	CHECK(Has("Mannequin Graph###graph"));
	CHECK(Has("node Switch"));
	Add(OnCanvas(0.3f, 0.85f), "Expression");
	CHECK_EQ(Played(), own);
	CHECK_EQ(Graph().Nodes.size(), 3);
}

TEST_CASE_FIXTURE(BlankFixture, "A page is empty again when the file is gone, and one that cannot be read says so")
{
	Turn("Animation Graph");
	Add(OnCanvas(0.6f, 0.85f), "Switch");
	const std::filesystem::path file = Editor->ProjectFolder() / PathFromUtf8(Graphs().at(0));
	std::filesystem::remove(file);
	Do("Asset.Refresh");
	CHECK(Graphs().empty());
	CHECK(Has("node Output Pose"));
	CHECK_FALSE(Has("node Switch"));
	Add(OnCanvas(0.6f, 0.85f), "Expression");
	CHECK_EQ(Graph().Nodes.size(), 2);
	CHECK_EQ(Played(), GraphFile());

	REQUIRE(WriteTextFile(Editor->ProjectFolder() / PathFromUtf8(Graphs().at(0)), "{ this is no graph"));
	Do("Asset.Refresh");
	CHECK_FALSE(Has("node Output Pose"));
	CHECK_FALSE(Has("canvas"));
	Turn("State Machine");
	CHECK_FALSE(Has("canvas"));
}

TEST_CASE_FIXTURE(EmptyFixture, "Without any character the empty pages work as well")
{
	Turn("State Machine");
	REQUIRE(Has("Entry"));
	Turn("Animation Graph");
	REQUIRE(Has("node Output Pose"));
	Add(OnCanvas(0.6f, 0.85f), "Switch");
	CHECK_EQ(Graphs(), std::vector<std::string>{"Animations/Animation Graph.animationgraph"});
	CHECK_EQ(Graph().Nodes.size(), 2);
	Turn("State Machine");
	Add(OnCanvas(0.7f, 0.8f), "New State");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(Graph().States.size(), 1);
}

// --- the State Machine ---

TEST_CASE_FIXTURE(BlankFixture, "The State Machine is an empty page, and the first state makes everything it needs")
{
	Turn("State Machine");
	REQUIRE(Has("Entry"));
	REQUIRE(Has("Any state"));
	CHECK_FALSE(Has("New State Machine"));
	const size_t before = Steps();
	const ImVec2 entry = PlaceOf("Entry");
	Add(OnCanvas(0.7f, 0.8f), "New State");
	REQUIRE(Has("##state name"));
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("Stand");
	Press(ImGuiKey_Enter);
	Rest();
	const AnimationGraph graph = Graph();
	REQUIRE_EQ(graph.States.size(), 1);
	CHECK_EQ(graph.States[0].Name, "Stand");
	const GraphNode* machine = FindKind(graph, GraphNodeKind::StateMachine);
	REQUIRE(machine);
	CHECK_EQ(graph.States[0].Machine, machine->Id);
	CHECK_EQ(machine->First, graph.States[0].Id);
	const GraphWire* wire = graph.WireInto(graph.OutputOf(0)->Id, "Pose");
	REQUIRE(wire);
	CHECK_EQ(wire->From, machine->Id);
	CHECK_EQ(Steps(), before + 2); // The state, and its name.
	CHECK_EQ(Played(), GraphFile());
	CHECK_EQ(PlaceOf("Entry").x, entry.x);
	CHECK_EQ(PlaceOf("Entry").y, entry.y);

	Do("Edit.Undo");
	Do("Edit.Undo");
	CHECK_EQ(Steps(), before);
	CHECK(Graph().Nodes.size() == 1);
	CHECK_FALSE(Played());
	CHECK(Has("Entry")); // It is ready again.
	CHECK_FALSE(Has("Stand"));
	Do("Edit.Redo");
	Do("Edit.Redo");
	CHECK(Has("Stand"));

	// What it lies in is one step up.
	MoveTo(OnCanvas(0.6f, 0.9f));
	Press(ImGuiKey_Backspace);
	Rest();
	CHECK(Has("node State Machine"));
}

TEST_CASE_FIXTURE(BlankFixture, "An empty State Machine takes clips, and arrows into the open")
{
	Turn("State Machine");
	const size_t before = Steps();
	SUBCASE("out of the menu")
	{
		Add(OnCanvas(0.7f, 0.8f), "New State from a Clip...");
		Click("Walk###clip " + Hero.Clips["Walk"]);
		Rest();
		const AnimationGraph graph = Graph();
		REQUIRE_EQ(graph.States.size(), 1);
		CHECK_EQ(graph.States[0].Name, "Walk");
		const GraphWire* wire = graph.WireInto(graph.OutputOf(graph.States[0].Id)->Id, "Pose");
		REQUIRE(wire);
		CHECK_EQ(graph.Find(wire->From)->Clip.ToText(), Hero.Clips["Walk"]);
	}
	SUBCASE("from Any state")
	{
		Drag(PlaceOf("edge of Any state"), OnCanvas(0.75f, 0.85f));
		Rest();
		Press(ImGuiKey_Escape);
		Rest();
		const AnimationGraph graph = Graph();
		REQUIRE_EQ(graph.States.size(), 1);
		REQUIRE_EQ(graph.Transitions.size(), 1);
		CHECK_EQ(graph.Transitions[0].From, 0);
		CHECK_EQ(graph.Transitions[0].To, graph.States[0].Id);
		CHECK_EQ(graph.Transitions[0].Machine, FindKind(graph, GraphNodeKind::StateMachine)->Id);
	}
	CHECK_EQ(Steps(), before + 1);
	CHECK_EQ(Played(), GraphFile());
}

TEST_CASE_FIXTURE(BlankFixture, "Moving Entry, or pasting what is no state, makes no machine")
{
	Turn("Animation Graph");
	Add(OnCanvas(0.6f, 0.85f), "Switch");
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	const size_t before = Steps();
	Turn("State Machine");
	REQUIRE(Has("Entry"));
	const ImVec2 entry = PlaceOf("Entry");
	Drag(entry, {entry.x - 80, entry.y - 40});
	Rest();
	const ImVec2 now = PlaceOf("Entry");
	CHECK_LT(now.x, entry.x - 40);
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	CHECK_EQ(Steps(), before);
	CHECK_FALSE(FindKind(Graph(), GraphNodeKind::StateMachine));

	// It lies there when there is one, which goes to the Output as nothing does yet.
	const ImVec2 at = OnCanvas(0.7f, 0.8f);
	ClickAt(at);
	ClickAt(at);
	Rest();
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_EQ(Steps(), before + 1);
	const AnimationGraph graph = Graph();
	const GraphNode* machine = FindKind(graph, GraphNodeKind::StateMachine);
	REQUIRE(machine);
	CHECK_NE(machine->EntryPosition, MakeGraphNode(GraphNodeKind::StateMachine).EntryPosition);
	CHECK_EQ(PlaceOf("Entry").x, now.x);
	CHECK(graph.WireInto(graph.OutputOf(0)->Id, "Pose"));

	// Undone, the page is empty, and a copied state goes into a machine of its own.
	Click("State");
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	Do("Edit.Undo");
	CHECK_FALSE(FindKind(Graph(), GraphNodeKind::StateMachine));
	MoveTo(OnCanvas(0.7f, 0.8f));
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	CHECK_EQ(Graph().States.size(), 1);
	CHECK(FindKind(Graph(), GraphNodeKind::StateMachine));
	CHECK_EQ(Steps(), before + 1);
}

TEST_CASE_FIXTURE(BlankFixture, "Empty pages work at every size")
{
	for (const char* panel : {"Animation Graph", "State Machine"})
	{
		Turn(panel);
		for (const ImVec2 size : {ImVec2(900, 600), ImVec2(640, 420), ImVec2(2560, 1440), ImVec2(400, 300)})
		{
			Size = size;
			Rest();
		}
		Size = {1600, 1300};
		Rest();
		CHECK(Has("canvas"));
	}
	CHECK(Graphs().empty());
}

// --- the Timeline ---

TEST_CASE_FIXTURE(StillFixture, "The Timeline of a character without a clip is ready for keys, and the first makes it")
{
	SUBCASE("at once") {}
	SUBCASE("when the one that was open is gone")
	{
		Run("Asset.Create", R"({"Path": "Own.animation", "Values": {"Seconds": 3}})");
		Rest();
		Click("clip Own");
		Rest();
		TakeAway("Own.animation");
	}
	CHECK(Clips().empty());
	REQUIRE(Item("##set key").IsEnabled);
	CHECK_FALSE(Has("New Clip"));

	const size_t before = Steps();
	Click("##set key");
	Rest();
	CHECK_EQ(Steps(), before + 1);
	REQUIRE_EQ(Clips(), std::vector<std::string>{"Animations/New Clip.animation"});
	CHECK_EQ(CountJoints("Animations/New Clip.animation"), 1);
	CHECK(Has("clip name"));

	// Undone, it is still open, and the next key goes into it.
	Do("Edit.Undo");
	CHECK(Item("##set key").IsEnabled);
	Click("##set key");
	Rest();
	CHECK_EQ(Clips().size(), 1);
	CHECK_EQ(Steps(), before + 1);
}

TEST_CASE_FIXTURE(StillFixture, "The first key gives a character that does nothing its clip, and undoing takes it")
{
	Run("Asset.Create", R"({"Path": "Animations/New Clip.animation"})"); // Of nobody, and in the way of the name.
	Rest();
	REQUIRE(Item("##set key").IsEnabled);
	const size_t before = Steps();
	Click("##set key");
	Rest();
	CHECK_EQ(Steps(), before + 1);
	REQUIRE_EQ(Clips().size(), 2);
	const AssetId made = Editor->Assets().FindFile("Animations/New Clip 2.animation")->Id;
	CHECK_NE(LastStep().find("(New Clip 2)"), std::string::npos);
	const Animator given = Get<Animator>(Figure);
	REQUIRE_EQ(given.Motions.size(), 1);
	REQUIRE_EQ(given.Motions[0].Clips.size(), 1);
	CHECK_EQ(given.Motions[0].Clips[0].Clip, made);
	CHECK_EQ(given.Playing, given.Motions[0].Name);
	CHECK_NE(Said().find("Figure plays it"), std::string::npos);

	Do("Edit.Undo");
	CHECK(Get<Animator>(Figure).Motions.empty());
	Click("##set key"); // Begun once more.
	Rest();
	CHECK_EQ(Steps(), before + 1);
	CHECK_EQ(Clips().size(), 2);
	REQUIRE_EQ(Get<Animator>(Figure).Motions.size(), 1);
	CHECK_EQ(Get<Animator>(Figure).Motions[0].Clips[0].Clip, made);
	Press(ImGuiKey_RightArrow);
	Click("##set key"); // The next one is only a key.
	Rest();
	CHECK_EQ(Get<Animator>(Figure).Motions.size(), 1);
	CHECK_EQ(Steps(), before + 2);
}

TEST_CASE_FIXTURE(StillFixture, "Each character without a clip has an empty page of its own")
{
	REQUIRE(Has("joint Head"));
	Click("joint Head");
	Rest();
	Click("value Rotation Y");
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("20");
	Press(ImGuiKey_Enter); // No key holds it.
	Rest();
	Take(Arm);
	CHECK(Has("joint Upper"));
	CHECK_FALSE(Has("joint Head"));
	Click("##set key"); // One of its joints is chosen.
	Rest();
	REQUIRE_EQ(Clips(), std::vector<std::string>{"Animations/New Clip.animation"});
	const Json read = Run("Animation.Read",
		With(R"({"Animation": $1})", {Editor->Assets().FindFile("Animations/New Clip.animation")->Id.ToText()}));
	CHECK_EQ(WriteJson(*read.Find("Joints")).find("20"), std::string::npos); // What was turned is the other's.

	// The clip of the one is not opened for the other, and each gets its own.
	Take(Figure);
	CHECK(Has("joint Head"));
	CHECK_FALSE(Has("joint Upper"));
	Click("##set key");
	Rest();
	CHECK_EQ(Clips().size(), 2);
	CHECK_EQ(CountJoints("Animations/New Clip.animation"), 1);
	CHECK_EQ(CountJoints("Animations/New Clip 2.animation"), 1);
	Take(Arm); // The one that it plays.
	CHECK(Has("joint Upper"));
	CHECK_EQ(Clips().size(), 2);
}

TEST_CASE_FIXTURE(
	StillFixture, "What one character is given is not another's, although their joints have the same names")
{
	std::string other, file;
	SUBCASE("of another model")
	{
		other = PlaceStill(*this, "Assets/Mannequin/Mannequin.glb", "Double");
		Take(Figure);
		Key("Head", "20");
	}
	SUBCASE("of the same model, on an empty page")
	{
		other =
			Run("Entity.Duplicate", With(R"({"Entities": [$1]})", {Figure})).Find("Entities")->AsArray()[0].AsString();
		Take(Figure);
		Click("joint Head");
		Rest();
		Click("value Rotation Y");
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type("20");
		Press(ImGuiKey_Enter); // No key holds it.
		Rest();
	}
	const size_t before = Clips().size();
	Take(other);
	Click("##set key");
	Rest();
	REQUIRE_EQ(Clips().size(), before + 1);
	const AssetId made = PlayedBy(other);
	REQUIRE(made);
	CHECK_NE(PlayedBy(Figure), made);
	const Json read = Run("Animation.Read", With(R"({"Animation": $1})", {made.ToText()}));
	CHECK_EQ(WriteJson(*read.Find("Joints")).find("20"), std::string::npos);
}

TEST_CASE_FIXTURE(StillFixture, "Whose first key was undone is given its clip again, whoever else began one since then")
{
	Key("Head", "20");
	Do("Edit.Undo");
	REQUIRE_FALSE(PlayedBy(Figure));
	Take(Arm);
	Click("##set key");
	Rest();
	CHECK_EQ(PlayedBy(Arm), IdOf("Animations/New Clip 2.animation"));
	Take(Figure);
	Key("Head", "30");
	CHECK_EQ(Clips().size(), 2);
	CHECK_EQ(PlayedBy(Figure), IdOf("Animations/New Clip.animation"));
}

TEST_CASE_FIXTURE(StillFixture, "A character that only names what is gone is given what is begun")
{
	size_t motions = 1;
	SUBCASE("its clip")
	{
		Key("Head", "20");
		Delete("Animations/New Clip.animation");
	}
	SUBCASE("one of several clips")
	{
		// The others may only be missing for now.
		const std::string own = Run("Asset.Create", R"({"Path": "Own.animation"})").Find("Asset")->AsString();
		Run("Component.Set", With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Motions": [
			{"Name": "Stand", "Clips": [{"Clip": $2}]}, {"Name": "Walk", "Clips": [{"Clip": $2}]}],
			"Playing": "Walk"}})",
								 {Figure, own}));
		Delete("Own.animation");
		motions = 2;
	}
	SUBCASE("its graph")
	{
		const std::string graph =
			Run("AnimationGraph.Create", R"({"Path": "Gone.animationgraph"})").Find("Asset")->AsString();
		Run("Component.Set",
			With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Graph": $2}})", {Figure, graph}));
		Delete("Gone.animationgraph");
	}
	REQUIRE(Clips().empty());
	Key("Head", "30");
	CHECK_EQ(PlayedBy(Figure), IdOf("Animations/New Clip.animation"));
	CHECK_EQ(Get<Animator>(Figure).Motions.size(), motions);
	CHECK_NE(Said().find("Figure plays it"), std::string::npos);
}

TEST_CASE_FIXTURE(MovingFixture, "A character that has a clip is shown with it, never with an empty page")
{
	// A key that is set makes a file of what is open, which has the name of that.
	std::string shown = "Animations/Idle.animation", who = Hero.Figure;
	const auto play = [&](const std::string& motions, const std::string& playing)
	{
		Run("Component.Set", With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Motions": [)" + motions +
									  R"(], "Playing": $2}})",
								 {who, playing}));
	};
	const auto clip = [&](const char* name, const std::string& asset)
	{ return With(R"({"Name": $1, "Clips": [{"Clip": $2}]})", {name, asset}); };
	const std::string own = Run("Asset.Create", R"({"Path": "Own.animation"})").Find("Asset")->AsString();
	Rest();
	SUBCASE("in a graph, out of another file")
	{
		who = Figure;
		shown = "Animations/Walk.animation";
		const std::string graph =
			Run("AnimationGraph.Create", R"({"Path": "Hero.animationgraph"})").Find("Asset")->AsString();
		Run("AnimationGraph.Add", With(R"({"Graph": $1, "Nodes": [{"Id": 5, "Kind": "Switch"},
			{"Id": 6, "Kind": "Clip", "Clip": $2}, {"Id": 7, "Kind": "Clip", "Clip": $3}]})",
									  {graph, own, Hero.Clips["Walk"]}));
		TakeAway("Own.animation");
		Run("Component.Set",
			With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Graph": $2}})", {Figure, graph}));
		Take(Arm);
		Take(Figure);
	}
	SUBCASE("beside the one that it plays, which is gone")
	{
		play(clip("Nod", own) + ", " + clip("Stand", Hero.Clips["Idle"]), "Nod");
		TakeAway("Own.animation");
		Take(Arm);
		Take(Hero.Figure);
	}
	SUBCASE("while another one was open that is gone")
	{
		play(clip("Stand", Hero.Clips["Idle"]), "Stand");
		Click("clip Own");
		Rest();
		TakeAway("Own.animation");
	}
	SUBCASE("which it was given while its page was empty")
	{
		who = Figure;
		Take(Arm);
		Take(Figure);
		REQUIRE_FALSE(Has("##lock clip"));
		play(clip("Stand", Hero.Clips["Idle"]), "Stand");
		TakeAway("Own.animation");
	}
	SUBCASE("which could not be read for a moment")
	{
		play(clip("Stand", Hero.Clips["Idle"]), "Stand");
		TakeAway("Own.animation");
		const std::filesystem::path model = Editor->ProjectFolder() / "Mannequin.glb";
		const std::string good = ReadTextFile(model).Take();
		REQUIRE(WriteTextFile(model, "rubbish"));
		Do("Asset.Refresh");
		CHECK_FALSE(Has("joint Head"));
		REQUIRE(WriteTextFile(model, good));
		Do("Asset.Refresh");
	}
	REQUIRE(Clips().empty());
	REQUIRE(Has("##lock clip"));
	Key("Head", "33");
	CHECK_EQ(Clips(), std::vector<std::string>{shown});
}

TEST_CASE_FIXTURE(
	StillFixture, "What cannot be read is not called one that is not selected, and is there again once it can")
{
	SUBCASE("a character of the scene")
	{
		Take(Arm);
	}
	SUBCASE("a model")
	{
		Run("Selection.Set", R"({"Entities": []})");
		Shared().SelectedAssets = {IdOf("Arm.glb")};
		Shared().IsAssetInDetails = true;
		Rest();
	}
	REQUIRE(Has("joint Upper"));
	CHECK_FALSE(Has("No character is selected"));
	const std::filesystem::path model = Editor->ProjectFolder() / "Arm.glb";
	const std::string good = ReadTextFile(model).Take();
	REQUIRE(WriteTextFile(model, "rubbish"));
	Do("Asset.Refresh");
	CHECK_FALSE(Has("joint Upper"));
	CHECK_FALSE(Has("No character is selected"));
	CHECK(Has("Arm cannot be shown"));
	REQUIRE(WriteTextFile(model, good));
	Do("Asset.Refresh");
	CHECK(Has("joint Upper"));
	CHECK_FALSE(Has("Arm cannot be shown"));
}

TEST_CASE_FIXTURE(MovingFixture, "A character without a clip has an empty page, whatever the one before it does")
{
	Take(Hero.Figure);
	REQUIRE(Has("##lock clip")); // That of its model.
	Take(Figure);                // Has joints of the same names.
	CHECK_FALSE(Has("##lock clip"));
	CHECK(Item("##set key").IsEnabled);

	// But one that is chosen for it stays, also when it is clicked again.
	Click("clip Walk");
	Rest();
	CHECK(Has("##lock clip"));
	Run("Selection.Set", R"({"Entities": []})");
	Rest();
	Take(Figure);
	CHECK(Has("##lock clip"));
}

TEST_CASE_FIXTURE(StillFixture, "What a plugin brings is shown for a character that it was made for")
{
	const auto provider = std::make_shared<ClipProvider>();
	provider->Given.Seconds = 1;
	bool isFor = false;
	SUBCASE("for another one")
	{
		provider->Given.Skeleton = Get<Animator>(Arm).Skeleton;
	}
	SUBCASE("for this one")
	{
		provider->Given.Skeleton = Get<Animator>(Figure).Skeleton;
		isFor = true;
	}
	Editor->Assets().AddProvider(provider, "Tests");
	REQUIRE(Editor->Assets().RenewProviders("Tests"));
	Rest();
	CHECK(Has("clip Nod"));
	CHECK_EQ(Has("##lock clip"), isFor);
	CHECK(Item("##set key").IsEnabled);
}

TEST_CASE_FIXTURE(MovingFixture, "The clip that is open stays for another character that plays it as well")
{
	const std::string other =
		Run("Entity.Duplicate", With(R"({"Entities": [$1]})", {Figure})).Find("Entities")->AsArray()[0].AsString();
	// Out of another model's file, which has another skeleton.
	Run("Component.Set", With(R"({"Entities": [$1, $2], "Component": "Animator", "Values": {"Motions": [
		{"Name": "Idle", "Clips": [{"Clip": $3}]}, {"Name": "Walk", "Clips": [{"Clip": $4}]}], "Playing": "Idle"}})",
							 {Figure, other, Hero.Clips["Idle"], Hero.Clips["Walk"]}));
	Take(Figure);
	Click("clip Walk");
	Rest();
	Take(other);
	Key("Head", "33");
	CHECK_EQ(Clips(), std::vector<std::string>{"Animations/Walk.animation"});
}

TEST_CASE_FIXTURE(MovingFixture, "A step that is done again for a file that was deleted leaves the page as it is")
{
	Run("Selection.Set", R"({"Entities": []})");
	Shared().SelectedAssets = {IdOf("Mannequin.glb")};
	Shared().IsAssetInDetails = true;
	Rest();
	Key("Head", "20");
	REQUIRE_EQ(Clips(), std::vector<std::string>{"Animations/Idle.animation"});
	Delete("Animations/Idle.animation");
	REQUIRE(Has("##lock clip")); // The model's again.
	Do("Edit.Undo");
	Do("Edit.Redo");
	CHECK(Has("##lock clip"));
	Key("Head", "30");
	CHECK_EQ(Clips(), std::vector<std::string>{"Animations/Idle.animation"});
}

// --- VFX ---

TEST_CASE_FIXTURE(EmptyFixture, "The page VFX is empty, and the first emitter makes the effect")
{
	Shared().Show(Ui::PanelId::Effects);
	Rest();
	const ImRect page = ImGui::FindWindowByName(Ui::PanelName("VFX").c_str())->InnerRect;
	const size_t before = Steps();
	CHECK(Item("VFX/Add Emitter").IsEnabled);
	ClickAt(page.GetCenter(), 1);
	Rest();
	Click("Add Emitter");
	Rest();
	Click("Smoke");
	Rest();
	REQUIRE_EQ(Files(ParticleEffect::s_AssetKind), std::vector<std::string>{"Effects/Smoke.particles"});
	const AssetId made = Editor->Assets().FindFile("Effects/Smoke.particles")->Id;
	const auto emitters = [&] { return (**Editor->Assets().Load<ParticleEffect>(made)).Emitters.size(); };
	CHECK_EQ(emitters(), 1);
	CHECK(Has("VFX/emitter 0"));
	CHECK_EQ(Steps(), before + 1);
	Do("Edit.Undo");
	CHECK_EQ(emitters(), 0);
	CHECK(Item("VFX/Add Emitter").IsEnabled);
	Do("Edit.Redo");
	CHECK_EQ(emitters(), 1);
}

TEST_CASE_FIXTURE(EmptyFixture, "On an empty page VFX the keys work, and what is made goes to the source without one")
{
	const std::string source =
		Run("Entity.Create", R"({"Name": "Torch", "Components": {"Transform": {}, "ParticleSource": {}}})")
			.Find("Entity")
			->AsString();
	Run("Selection.Set", With(R"({"Entities": [$1]})", {source}));
	Shared().Show(Ui::PanelId::Effects);
	Rest();
	const ImRect page = ImGui::FindWindowByName(Ui::PanelName("VFX").c_str())->InnerRect;
	const size_t before = Steps();
	ClickAt(page.GetCenter());
	Press(ImGuiMod_Shift | ImGuiKey_A);
	Rest();
	Click("Fire");
	Rest();
	REQUIRE_EQ(Files(ParticleEffect::s_AssetKind).size(), 1);
	CHECK(Get<ParticleSource>(source).Effect);
	CHECK_EQ(Steps(), before + 1);
	Do("Edit.Undo");
	CHECK_FALSE(Get<ParticleSource>(source).Effect);
	Press(ImGuiMod_Shift | ImGuiKey_A); // Begun once more, in the same file.
	Rest();
	Click("Smoke");
	Rest();
	CHECK_EQ(Files(ParticleEffect::s_AssetKind).size(), 1);
	CHECK(Get<ParticleSource>(source).Effect);
	CHECK_EQ(Steps(), before + 1);

	// An emitter that was copied begins an effect as well.
	Click("VFX/emitter 0");
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	Do("Edit.Undo");
	ClickAt(page.GetCenter());
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	CHECK(Get<ParticleSource>(source).Effect);
	CHECK_EQ(Steps(), before + 1);
	Click("VFX/emitter 0");
	Press(ImGuiMod_Ctrl | ImGuiKey_C);
	std::filesystem::remove(Editor->ProjectFolder() / PathFromUtf8(Files(ParticleEffect::s_AssetKind)[0]));
	Do("Asset.Refresh");
	REQUIRE(Files(ParticleEffect::s_AssetKind).empty());
	ClickAt(page.GetCenter());
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	CHECK_EQ(Files(ParticleEffect::s_AssetKind).size(), 1);
	CHECK(Has("VFX/emitter 0"));
}

TEST_CASE_FIXTURE(EmptyFixture, "A source whose effect is gone is given the one that is begun")
{
	const std::string gone = Run("Asset.Create", R"({"Path": "Gone.particles"})").Find("Asset")->AsString();
	const std::string source = Run("Entity.Create",
		With(R"({"Name": "Torch", "Components": {"Transform": {}, "ParticleSource": {"Effect": $1}}})", {gone}))
								   .Find("Entity")
								   ->AsString();
	Delete("Gone.particles");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {source}));
	Shared().Show(Ui::PanelId::Effects);
	Rest();
	const auto begin = [&](const char* with)
	{
		ClickAt(ImGui::FindWindowByName(Ui::PanelName("VFX").c_str())->InnerRect.GetCenter());
		Press(ImGuiMod_Shift | ImGuiKey_A);
		Rest();
		Click(with);
		Rest();
	};
	begin("Fire");
	REQUIRE_EQ(Files(ParticleEffect::s_AssetKind).size(), 1);
	const AssetId made = Editor->Assets().FindFile(Files(ParticleEffect::s_AssetKind)[0])->Id;
	CHECK(Get<ParticleSource>(source).Effect == made);
	Do("Edit.Undo");
	REQUIRE_FALSE(Get<ParticleSource>(source).Effect == made);
	begin("Smoke");
	CHECK_EQ(Files(ParticleEffect::s_AssetKind).size(), 1);
	CHECK(Get<ParticleSource>(source).Effect == made);
}

TEST_CASE_FIXTURE(EmptyFixture, "What plays an effect is shown with it, never with an empty page")
{
	const auto make = [&](const char* path)
	{
		return Run("Asset.Create", With(R"({"Path": $1, "Values": {"Emitters": [{"Name": "One"}]}})", {path}))
			.Find("Asset")
			->AsString();
	};
	const std::string smoke = make("Smoke.particles"), other = make("Other.particles");
	const auto choose = [&](const std::string& effect)
	{
		Shared().SelectedAssets = {*AssetId::Parse(effect)};
		Shared().IsAssetInDetails = true;
		Rest();
	};
	const auto open = [&](const char* effect)
	{
		Click(std::format("VFX/{}###asset", effect));
		Rest();
	};
	Shared().Show(Ui::PanelId::Effects);
	Rest();
	const std::string torch = Run("Entity.Create",
		With(R"({"Name": "Torch", "Components": {"Transform": {}, "ParticleSource": {"Effect": $1}}})", {smoke}))
								  .Find("Entity")
								  ->AsString();
	SUBCASE("when the one that was kept there is gone")
	{
		choose(other);
		REQUIRE(Has("VFX/Other###asset"));
		Click("##pin effect");
		Shared().IsAssetInDetails = false;
		Run("Selection.Set", With(R"({"Entities": [$1]})", {torch}));
		Rest();
		REQUIRE(Has("VFX/Other###asset"));
		TakeAway("Other.particles");
		CHECK(Has("VFX/Smoke###asset"));
		CHECK(Has("VFX/emitter 0"));
	}
	SUBCASE("there is no choosing none for it")
	{
		Shared().IsAssetInDetails = false;
		Run("Selection.Set", With(R"({"Entities": [$1]})", {torch}));
		Rest();
		open("Smoke");
		CHECK(Has("Other")); // The list is open.
		CHECK_FALSE(Has("No Effect"));
	}
	SUBCASE("when another one is let go")
	{
		Run("Selection.Set", With(R"({"Entities": [$1]})", {torch}));
		Rest();
		choose(other);
		open("Other");
		Click("No Effect");
		Rest();
		CHECK(Has("VFX/Smoke###asset"));
		CHECK(Has("VFX/emitter 0"));
	}
	SUBCASE("and what is begun after that goes to the source without one")
	{
		const std::string lamp =
			Run("Entity.Create", R"({"Name": "Lamp", "Components": {"Transform": {}, "ParticleSource": {}}})")
				.Find("Entity")
				->AsString();
		Run("Selection.Set", With(R"({"Entities": [$1]})", {lamp}));
		Rest();
		choose(other);
		open("Other");
		Click("No Effect");
		Rest();
		ClickAt(ImGui::FindWindowByName(Ui::PanelName("VFX").c_str())->InnerRect.GetCenter());
		Press(ImGuiMod_Shift | ImGuiKey_A);
		Rest();
		Click("Fire");
		Rest();
		CHECK(Get<ParticleSource>(lamp).Effect);
	}
	SUBCASE("letting it go leaves another asset in Details")
	{
		const std::string wall = Run("Asset.Create", R"({"Path": "Wall.material"})").Find("Asset")->AsString();
		choose(other);
		choose(wall);
		open("Other");
		Click("No Effect");
		Rest();
		CHECK_FALSE(Has("VFX/emitter 0"));
		CHECK(Shared().IsAssetInDetails);
		CHECK(Shared().SelectedAssets == std::vector<AssetId>{*AssetId::Parse(wall)});
	}
	SUBCASE("one from the Content Browser can be let go, and chosen again")
	{
		choose(other);
		open("Other");
		Click("No Effect");
		Rest();
		CHECK_FALSE(Has("VFX/emitter 0"));
		CHECK(Item("VFX/Add Emitter").IsEnabled);
		choose(other);
		CHECK(Has("VFX/emitter 0"));
	}
}

TEST_CASE_FIXTURE(EmptyFixture, "An emitter that cannot stand alone begins no effect")
{
	Shared().Show(Ui::PanelId::Effects);
	Rest();
	ParticleEmitter emitter;
	emitter.Name = "Heater";
	std::string missing;
	SUBCASE("a parameter")
	{
		emitter.Rate.Kind = ParticleValueKind::Parameter;
		emitter.Rate.Parameter = missing = "Heat";
	}
	SUBCASE("a picture")
	{
		emitter.Look.Texture = *AssetId::Parse("0123456789abcdef");
		missing = "0123456789abcdef";
	}
	Clipboard = WriteJson(Json::MakeObject({{"ParticleEmitter", ToJson(emitter)}}));
	const size_t before = Steps();
	const ImRect page = ImGui::FindWindowByName(Ui::PanelName("VFX").c_str())->InnerRect;
	ClickAt(page.GetCenter());
	Press(ImGuiMod_Ctrl | ImGuiKey_V);
	Rest();
	CHECK_NE(Said().find(missing), std::string::npos);
	CHECK(Files(ParticleEffect::s_AssetKind).empty());
	CHECK_EQ(Steps(), before);
	CHECK(Item("VFX/Add Emitter").IsEnabled);
}

// --- the Shader Editor ---

TEST_CASE_FIXTURE(EmptyFixture, "What cannot go onto an empty page of the Shader Editor leaves no file behind")
{
	Click("Shader Editor");
	Rest();
	REQUIRE(Has("node Material Output"));
	const ImVec2 at = OnCanvas(0.1f, 0.15f); // Off the node.
	SUBCASE("while a game is played")
	{
		Run("Play.Start", R"({"Paused": true})");
		Shared().Show(Ui::PanelId::ShaderEditor);
		Rest();
		Drag(PlaceOf("in Material Output.BaseColor"), at);
		Rest();
		CHECK_FALSE(Has("##find node"));
		Press(ImGuiMod_Ctrl | ImGuiKey_V);
		Rest();
		Do("Play.Stop");
	}
	SUBCASE("a picture that is not there")
	{
		ShaderGraph parts;
		ShaderNode node = MakeShaderNode(ShaderNodeKind::ImageTexture, vec2(0));
		node.Id = 5;
		node.Image = *AssetId::Parse("0123456789abcdef");
		parts.Nodes.push_back(node);
		Clipboard = WriteJson(ToJson(parts));
		MoveTo(at);
		Press(ImGuiMod_Ctrl | ImGuiKey_V);
		Rest();
		CHECK_NE(Said().find("0123456789abcdef"), std::string::npos);
	}
	CHECK(Files(Material::s_AssetKind).empty());
	CHECK(Files(ShaderGraph::s_AssetKind).empty());
	CHECK(Has("node Material Output"));
}

TEST_CASE_FIXTURE(EmptyFixture, "A material whose picture is gone can still be given nodes")
{
	const std::string source = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Projects/Features/Pictures/Tiles.png");
	const std::string picture = Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})))
									.Find("Assets")
									->AsArray()[0]
									.Find("Asset")
									->AsString();
	const std::string wall =
		Run("Asset.Create", With(R"({"Path": "Wall.material", "Values": {"ColorTexture": $1}})", {picture}))
			.Find("Asset")
			->AsString();
	TakeAway("Tiles.png");
	Shared().SelectedAssets = {*AssetId::Parse(wall)};
	Shared().IsAssetInDetails = true;
	Click("Shader Editor");
	Rest();
	REQUIRE(Has("node Material Output"));
	const size_t before = Steps();
	MoveTo(OnCanvas(0.1f, 0.15f));
	Press(ImGuiMod_Shift | ImGuiKey_A);
	Rest();
	Type("Checker");
	Press(ImGuiKey_Enter);
	Rest();
	REQUIRE_EQ(Files(ShaderGraph::s_AssetKind).size(), 1);
	CHECK_EQ(Steps(), before + 1);
	const AssetId made = Editor->Assets().FindFile(Files(ShaderGraph::s_AssetKind)[0])->Id;
	CHECK_EQ((**Editor->Assets().Load<Material>(*AssetId::Parse(wall))).Shader, made);
	const std::vector<ShaderNode> nodes = (**Editor->Assets().Load<ShaderGraph>(made)).Nodes;
	CHECK(std::ranges::find(nodes, ShaderNodeKind::CheckerTexture, &ShaderNode::Kind) != nodes.end());
	CHECK(std::ranges::find(nodes, *AssetId::Parse(picture), &ShaderNode::Image) != nodes.end());
}

TEST_SUITE_END();
