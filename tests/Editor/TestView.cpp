#include "Editor/SessionFixture.h"
#include "Editor/View/HelperLines.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("View");

namespace
{

void CheckNear(vec3 found, vec3 wanted, float most = 1e-4f)
{
	INFO(found.x, " ", found.y, " ", found.z, " instead of ", wanted.x, " ", wanted.y, " ", wanted.z);
	CHECK_LT(glm::distance(found, wanted), most);
}

// Where the renderer draws a point: from (0, 0) in the upper left corner to (1, 1).
vec2 PlaceInPicture(const RenderCamera& eye, float aspect, vec3 point)
{
	const vec4 clip = ProjectionMatrix(eye.Lens, aspect, 100) * ViewMatrix(eye) * vec4(point, 1);
	return {(clip.x / clip.w + 1) / 2, (1 - clip.y / clip.w) / 2};
}

struct ViewFixture : SessionFixture
{
	std::string Place(const char* mesh, const std::string& transform, const std::string& parent = "null")
	{
		return Run("Entity.Create",
			With(R"({"Name": ")" + std::string(mesh) + R"(", "Parent": )" + parent +
					 R"(, "Components": {"MeshRenderer": {"Mesh": $1}, "Transform": )" + transform + "}}",
				{BuiltInMesh(mesh).ToText()}))
			.Find("Entity")
			->AsString();
	}
	std::string Selection()
	{
		std::string names;
		const Json read = Run("Selection.Read");
		for (const Json& entity : read.Find("Entities")->AsArray())
			names += (names.empty() ? "" : " ") + entity.Find("Name")->AsString();
		return names;
	}
	vec3 InWorld(const std::string& id, const char* what = "Position")
	{
		const Json read = Run("Entity.Read", With(R"({"Entities": [$1]})", {id}));
		return *FromJson<vec3>(*read.Find("Entities")->AsArray().at(0).Find("InWorld")->Find(what), what);
	}
};

} // namespace

TEST_CASE("The view turns, slides, comes closer and flies")
{
	ViewCamera view;
	view.LookAt({0, 0, 10}, {0, 0, 0});
	CheckNear(view.Center(), {0, 0, 0});
	view.Orbit({90, 0}); // To the left: from its right side one sees what was on the right.
	CheckNear(view.Position, {10, 0, 0});
	CheckNear(view.Center(), {0, 0, 0});
	view.Orbit({0, -200});
	CheckNear(view.Position, {0, 10, 0}); // Straight above and not beyond.
	view.TurnTo(0, 0);
	view.Look({0, 90});
	CheckNear(view.Position, {0, 0, 10});
	CheckNear(view.Ahead(), {0, 1, 0});

	view.LookAt({0, 0, 10}, {0, 0, 0});
	view.Approach(3);
	CHECK_LT(view.Position.z, 7);
	CheckNear(view.Center(), {0, 0, 0});
	view.Approach(-3);
	CheckNear(view.Position, {0, 0, 10});
	for (int i = 0; i < 100; i++)
		view.Approach(1); // Beyond what was in the middle.
	CHECK_LT(view.Position.z, 0);
	CHECK_GT(view.Distance, 0);

	view.LookAt({0, 0, 10}, {0, 0, 0});
	view.Fly({1, 2, 3});
	CheckNear(view.Position, {1, 2, 7});
}

TEST_CASE("Coming closer to a place keeps it where it is in the picture")
{
	for (const bool isOrthographic : {false, true})
	{
		ViewCamera view;
		view.LookAt({3, 4, 5}, {-1, 0, 1});
		view.IsOrthographic = isOrthographic;
		const vec3 place = view.Center() + view.Rotation() * vec3(1.5f, 0.8f, 0);
		const vec2 before = PlaceInPicture(view.Eye({}), 1.5f, place);
		const float distance = view.Distance;
		view.ApproachTo(place, 2);
		CHECK_LT(view.Distance, distance);
		CHECK_LT(glm::distance(PlaceInPicture(view.Eye({}), 1.5f, place), before), 1e-4f);
		view.ApproachTo(place, -2);
		CHECK_LT(glm::distance(PlaceInPicture(view.Eye({}), 1.5f, place), before), 1e-4f);
		CHECK_LT(std::abs(view.Distance - distance), 1e-3f);
	}
}

TEST_CASE("What is under the pointer stays there while the view slides")
{
	for (const bool isOrthographic : {false, true})
	{
		ViewCamera view;
		view.LookAt({3, 4, 5}, {-1, 0, 1});
		view.IsOrthographic = isOrthographic;
		const float aspect = 1.5f, height = 400;
		const vec2 before = PlaceInPicture(view.Eye({}), aspect, view.Center());
		CHECK_LT(glm::distance(before, vec2(0.5f)), 1e-5f);
		const vec3 middle = view.Center();
		view.Slide({60, -40}, height);
		const vec2 after = PlaceInPicture(view.Eye({}), aspect, middle);
		CHECK_LT(glm::distance(after, vec2(0.5f + 60 / (height * aspect), 0.5f - 40 / height)), 1e-5f);
	}
}

TEST_CASE("A ray through a place of the picture meets what is drawn there")
{
	for (const bool isOrthographic : {false, true})
	{
		ViewCamera view;
		view.LookAt({3, 4, 5}, {-1, 0, 1});
		view.IsOrthographic = isOrthographic;
		const RenderCamera eye = view.Eye(Bounds{vec3(-20), vec3(20)});
		for (const vec2 place : {vec2(0.5f), vec2(0.1f, 0.2f), vec2(0.9f, 0.95f)})
		{
			const Ray ray = RayThrough(eye, 1.7f, place);
			CHECK_EQ(glm::length(ray.Direction), doctest::Approx(1));
			CHECK_LT(glm::distance(PlaceInPicture(eye, 1.7f, ray.From + ray.Direction * 8.0f), place), 1e-4f);
		}
	}
}

TEST_CASE("Without a perspective the view stands before everything")
{
	ViewCamera view;
	view.LookAt({0, 0, 10}, {0, 0, 0});
	view.IsOrthographic = true;
	const RenderCamera eye = view.Eye(Bounds{{-1, -1, -1}, {1, 1, 50}}); // Reaches behind it.
	CHECK_GT(eye.Position.z, 50);
	CHECK_EQ(view.Eye(Bounds{vec3(-1), vec3(1)}).Position.z, 10);
	CHECK_EQ(eye.Lens.Height, doctest::Approx(2 * 10 * std::tan(glm::radians(30.0f))));
}

TEST_CASE("All of a box is in the picture, whatever the form of that")
{
	const Bounds box{{4, 0, 0}, {6, 5, 1}};
	for (const bool isOrthographic : {false, true})
		for (const float aspect : {0.4f, 1.0f, 3.0f})
		{
			ViewCamera view;
			view.IsOrthographic = isOrthographic;
			const float yaw = view.Yaw;
			view.Frame(box, aspect);
			CHECK_EQ(view.Yaw, yaw);
			float farthest = 0;
			for (int i = 0; i < 8; i++)
			{
				const vec3 corner(i & 1 ? 4 : 6, i & 2 ? 0 : 5, i & 4 ? 0 : 1);
				const vec2 place = glm::abs(PlaceInPicture(view.Eye(box), aspect, corner) - 0.5f);
				farthest = std::max({farthest, place.x, place.y});
			}
			CHECK_LT(farthest, 0.5f);
			CHECK_GT(farthest, 0.15f); // And not tiny.
		}
}

TEST_CASE_FIXTURE(ViewFixture, "What is selected comes back with the steps of the history")
{
	const std::string a = Create("a"), b = Create("b");
	CHECK_EQ(Selection(), "");
	Run("Selection.Set", With(R"({"Entities": [$1, $2, $1]})", {a, b}));
	CHECK_EQ(Selection(), "b a"); // The last one is the main one.
	Run("Selection.Set", With(R"({"Entities": [$1], "Change": "Toggle"})", {a}));
	CHECK_EQ(Selection(), "b");
	Run("Selection.Set", With(R"({"Entities": [$1], "Change": "Add"})", {a}));
	Run("Selection.Set", With(R"({"Entities": [$1], "Change": "Remove"})", {b}));
	CHECK_EQ(Selection(), "a");
	CHECK_EQ(FailureOf("Selection.Set", R"({"Entities": ["0123456789abcdef"]})"),
		"there is no entity with the id 0123456789abcdef");
	CHECK_EQ(Selection(), "a");
	CHECK_FALSE(Editor->GetHistory().CanRedo());
	CHECK_EQ(Editor->GetHistory().Steps().size(), 2); // Selecting is no step.

	Run("Entity.Delete", With(R"({"Entities": [$1]})", {a}));
	CHECK_EQ(Selection(), "");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {b}));
	Run("Edit.Undo");
	CHECK_EQ(Selection(), "a");
	Run("Edit.Redo");
	CHECK_EQ(Selection(), "b");

	Run("Edit.BeginGroup", R"({"Label": "Several"})");
	const std::string c = Create("c");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {c}));
	Run("Entity.Rename", With(R"({"Entity": $1, "Name": "d"})", {c}));
	Run("Edit.EndGroup");
	Run("Edit.Undo");
	CHECK_EQ(Selection(), "b");
	Run("Edit.Redo");
	CHECK_EQ(Selection(), "d");
	Run("Edit.BeginGroup", R"({"Label": "Several"})");
	Run("Selection.Set", R"({"Entities": []})");
	Run("Edit.CancelGroup");
	CHECK_EQ(Selection(), "d");
	Run("Scene.New", R"({"DiscardChanges": true})");
	CHECK_EQ(Selection(), "");
}

TEST_CASE_FIXTURE(ViewFixture, "What is hidden is not seen and not hit, and the scene knows nothing of it")
{
	const std::string group = Create("group");
	const std::string cube = Place("Cube", R"({"Position": [0, 0, 0]})", '"' + group + '"');
	Run("View.Set", R"({"From": [0, 0, 10], "At": [0, 0, 0]})");
	const std::string before = Text();
	const size_t steps = Editor->GetHistory().Steps().size();
	const auto count = [&]
	{
		RenderScene scene;
		Editor->GatherShown(scene);
		return scene.Things.size();
	};
	REQUIRE_EQ(count(), 1);
	const Json read = Run("View.Hide", With(R"({"Entities": [$1]})", {group}));
	CHECK_EQ(WriteJson(*read.Find("Hidden"), JsonStyle::Compact), "[\"" + group + "\"]");
	CHECK_EQ(count(), 0); // With what is below it.
	CHECK_EQ(Text(), before);
	CHECK_EQ(Editor->GetHistory().Steps().size(), steps);
	Run("View.Hide", With(R"({"Entities": [$1], "IsHidden": false})", {group}));
	CHECK_EQ(count(), 1);
}

TEST_CASE_FIXTURE(ViewFixture, "Lines show how much a camera sees and how far a lamp shines")
{
	AnimationPlayer animations(Editor->Assets());
	const auto linesOf = [&](const char* components)
	{
		const std::string id = Run("Entity.Create", std::format(R"({{"Name": "thing", "Components": {}}})", components))
								   .Find("Entity")
								   ->AsString();
		std::vector<RenderLine> lines;
		AppendHelperLines(Editor->Scene(), Editor->Scene().Find(*EntityId::Parse(id)), animations, 1.5f, lines);
		return lines;
	};
	CHECK(linesOf(R"({"Transform": {}})").empty());
	CHECK_FALSE(linesOf(R"({"Transform": {}, "Camera": {}})").empty());
	const std::vector<RenderLine> lamp =
		linesOf(R"({"Transform": {"Position": [5, 0, 0]}, "PointLight": {"Range": 3}})");
	REQUIRE_FALSE(lamp.empty());
	for (const RenderLine& line : lamp)
		CheckNear({glm::distance(line.From, vec3(5, 0, 0)), 0, 0}, {3, 0, 0}, 1e-3f);
	for (const RenderLine& line : linesOf(R"({"Transform": {"Rotation": [-90, 0, 0]}, "SpotLight": {"Range": 4}})"))
		CHECK_LT(line.To.y, 1e-3f); // Downwards.
}

TEST_CASE_FIXTURE(ViewFixture, "The view is set, read and brought before entities")
{
	const Json set = Run("View.Set", R"({"From": [0, 0, 10], "At": [0, 0, 0], "FieldOfView": 40})");
	CHECK_EQ(Run("View.Read"), set);
	CheckNear(*FromJson<vec3>(*set.Find("At"), "At"), {0, 0, 0});
	CHECK_EQ(set.Find("FieldOfView")->AsReal(), 40);
	CHECK_EQ(FailureOf("View.Set", R"({"From": [1, 1, 1], "At": [1, 1, 1]})"),
		"From and At are the same place, so there is no direction to look along");

	const std::string group = Create("group");
	const std::string cube = Place("Cube", R"({"Position": [20, 0, 0]})", '"' + group + '"');
	Place("Sphere", R"({"Position": [-20, 0, 0]})");
	const auto center = [&](const std::string& arguments)
	{ return *FromJson<vec3>(*Run("View.Frame", arguments).Find("At"), "At"); };
	CheckNear(center(With(R"({"Entities": [$1]})", {group})), {20, 0, 0});
	CheckNear(center("{}"), {0, 0, 0}, 0.6f);
	const std::string lamp = Create("lamp");
	Run("Entity.Place", With(R"({"Entities": [{"Entity": $1, "Position": [1, 2, 3]}]})", {lamp}));
	CheckNear(center(With(R"({"Entities": [$1]})", {lamp})), {1, 2, 3});
	CHECK_GT(Editor->View().Distance, 1);
}

TEST_CASE_FIXTURE(ViewFixture, "The nearest surface at a place of the picture is found")
{
	Run("View.Set", R"({"From": [0, 0, 10], "At": [0, 0, 0]})");
	const auto pick = [&](const char* at)
	{ return Run("View.Pick", R"({"Width": 1000, "Height": 1000, "At": )" + std::string(at) + "}"); };
	CHECK(pick("[500, 500]").Find("Entity")->IsNull());
	const std::string cube = Place("Cube", R"({"Position": [0, 0, 0], "Scale": [2, 2, 2]})");
	const Json hit = pick("[500, 500]");
	CHECK_EQ(hit.Find("Entity")->AsString(), cube);
	CheckNear(*FromJson<vec3>(*hit.Find("Position"), "Position"), {0, 0, 1}, 1e-3f);
	CheckNear(*FromJson<vec3>(*hit.Find("Normal"), "Normal"), {0, 0, 1});
	CHECK_EQ(hit.Find("Distance")->AsReal(), doctest::Approx(9));
	CHECK(pick("[20, 20]").Find("Entity")->IsNull());

	// A mirrored thing is seen from outside as well, one that is scaled to nothing not at all.
	const std::string sphere = Place("Sphere", R"({"Position": [0, 0, 3], "Scale": [-1, 1, 1]})");
	CHECK_EQ(pick("[500, 500]").Find("Entity")->AsString(), sphere);
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Scale": [0, 0, 0]}})", {sphere}));
	CHECK_EQ(pick("[500, 500]").Find("Entity")->AsString(), cube);

	// From inside its surface is not drawn, unless its material shows both sides.
	Run("View.Set", R"({"From": [0, 0, 0], "At": [0, 0, -1]})");
	CHECK(pick("[500, 500]").Find("Entity")->IsNull());
}

TEST_CASE_FIXTURE(ViewFixture, "What is made in the editor is hit, framed and measured as it is at the moment")
{
	Run("View.Set", R"({"From": [0, 0, 10], "At": [0, 0, 0]})");
	const std::string box =
		Run("Mesh.MakeForm", R"({"Form": "Box", "Pivot": "Middle", "Position": [0, 0, 1]})").Find("Entity")->AsString();
	const auto hit = [&]() -> std::optional<vec3>
	{
		const Json found = Run("View.Pick", R"({"At": [640, 360]})");
		if (found.Find("Entity")->IsNull())
			return {};
		CHECK_EQ(found.Find("Entity")->AsString(), box);
		return *FromJson<vec3>(*found.Find("Position"), "Position");
	};
	REQUIRE(hit());
	CheckNear(*hit(), {0, 0, 1.5f});
	Run("Mesh.PutCubes",
		With(R"({"Entity": $1, "CellSize": 0.5, "Blocks": [{"From": [-1, -1, 1], "To": [1, 1, 3]}]})", {box}));
	CheckNear(*hit(), {0, 0, 2.5f});
	CHECK_EQ(Run("Collider.Fit", With(R"({"Entities": [$1]})", {box}))
				 .Find("Entities")
				 ->AsArray()[0]
				 .Find("Collider")
				 ->Find("Size")
				 ->AsArray()[2]
				 .AsReal(),
		2);
	CheckNear(*FromJson<vec3>(*Run("View.Frame", With(R"({"Entities": [$1]})", {box})).Find("At"), "At"), {0, 0, 1.5f});
	Run("View.Set", R"({"From": [0, 0, 10], "At": [0, 0, 0]})");
	Run("Mesh.Write", With(R"({"Entity": $1, "Mesh": {}})", {box}));
	CHECK_FALSE(hit());
}

TEST_CASE_FIXTURE(ViewFixture, "Both sides of a surface are hit if its material shows both")
{
	const Tests::TemporaryFolder folder;
	Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder / "Game")}})));
	const auto make = [&](const char* path, const char* values)
	{
		const Json arguments = Json::MakeObject({{"Path", path}, {"Values", *ReadJson(values)}});
		return Run("Asset.Create", WriteJson(arguments)).Find("Asset")->AsString();
	};
	const std::string material = make("Both.material", R"({"IsTwoSided": true})");
	const std::string cube = Place("Cube", R"({"Scale": [4, 4, 4]})");
	Run("View.Set", R"({"From": [0, 0, 0], "At": [0, 0, -1]})");
	CHECK(Run("View.Pick", R"({"At": [640, 360]})").Find("Entity")->IsNull());
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "MeshRenderer", "Values": {"Materials": [$2]}})", {cube, material}));
	const Json hit = Run("View.Pick", R"({"At": [640, 360]})");
	CHECK_EQ(hit.Find("Entity")->AsString(), cube);
	CheckNear(*FromJson<vec3>(*hit.Find("Normal"), "Normal"), {0, 0, 1}); // Towards the eye.
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"IsTwoSided": false}})", {material}));
	CHECK(Run("View.Pick", R"({"At": [640, 360]})").Find("Entity")->IsNull());
}

TEST_CASE_FIXTURE(ViewFixture, "A character is hit where it stands at the moment")
{
	const Tests::TemporaryFolder folder;
	Editor = std::make_unique<Session>(Components, MakeEngineSystems());
	Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder / "Game")}})));
	const std::string source = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin/Mannequin.glb");
	const Json imported = Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})));
	const std::string model = imported.Find("Assets")->AsArray().at(0).Find("Asset")->AsString();
	const std::string figure =
		Run("Model.Place", With(R"({"Model": $1, "Position": [5, 0, 0]})", {model})).Find("Entity")->AsString();
	const auto handOf = [&](const char* motion)
	{
		Run("Component.Set", With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Playing": ")" +
									  std::string(motion) + R"(", "Start": 0.4}})",
								 {figure}));
		const Json read = Run("Animator.Read", With(R"({"Entity": $1, "Joints": "RightHand"})", {figure}));
		return *FromJson<vec3>(*read.Find("Joints")->AsArray().at(0).Find("Position"), "Position");
	};
	const auto isHit = [&](vec3 place) // From the front, right at it.
	{
		const RenderScene scene = GatherScene(Editor->Scene(), Editor->Animations());
		const std::optional<SurfaceHit> hit = Editor->Shapes().Hit(scene, {place + vec3(0, 0, 5), {0, 0, -1}});
		return hit && glm::distance(hit->Position, place) < 0.12f;
	};
	const vec3 idle = handOf("Idle");
	CHECK(isHit(idle));
	const vec3 waving = handOf("Wave");
	REQUIRE_GT(glm::distance(idle, waving), 0.4f);
	CHECK(isHit(waving));
	CHECK_FALSE(isHit(idle));

	// What hangs on a joint is where that is, whatever its Transform says; what is below it goes along.
	const std::string sword = Run("Entity.Create", With(R"({"Name": "Sword", "Parent": $1, "Components":
			{"Transform": {"Position": [7, 7, 7]}, "JointAttachment": {"Joint": "RightHand"}}})",
													   {figure}))
								  .Find("Entity")
								  ->AsString();
	const std::string gem = Create("Gem");
	Run("Entity.Place", With(R"({"Entities": [{"Entity": $1, "Position": [1, 2, 3]}]})", {gem}));
	Run("Entity.Reparent", With(R"({"Entities": [$1], "Parent": $2})", {gem, sword}));
	CheckNear(InWorld(gem), {1, 2, 3});
	Run("Entity.Place", With(R"({"Entities": [{"Entity": $1, "Position": [3, 2, 1]}]})", {gem}));
	CheckNear(InWorld(gem), {3, 2, 1});
	CHECK_EQ(FailureOf("Entity.Place", With(R"({"Entities": [{"Entity": $1}]})", {sword})),
		"\"Sword\" hangs on a joint and is where that is, whatever its Transform says. What is below it can be placed");

	// With SkipRotation it can be turned, and nothing moves it away.
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "JointAttachment", "Values": {"SkipRotation": true}})", {sword}));
	const vec3 held = InWorld(sword);
	Run("Entity.Place", With(R"({"Entities": [{"Entity": $1, "Rotation": [0, 90, 0], "Scale": [2, 2, 2]}]})", {sword}));
	CheckNear(InWorld(sword), held);
	CHECK_GT(glm::abs(glm::dot(Get<Transform>(sword).Rotation, FromEulerDegrees({0, 90, 0}))), 0.9999f);
	CHECK_EQ(FailureOf("Entity.Place", With(R"({"Entities": [{"Entity": $1, "Position": [0, 0, 0]}]})", {sword})),
		"\"Sword\" hangs on a joint and is where that is, whatever its Transform says. With SkipRotation its Rotation "
		"and "
		"Scale can be set, but no Position");

	const RenderScene scene = GatherScene(Editor->Scene(), Editor->Animations());
	const Bounds box = Editor->Shapes().BoundsOf(scene);
	CHECK_GT(box.Max.y, waving.y);
	CHECK_LT(glm::abs(box.Center().x - 5), 0.6f);
}

TEST_CASE_FIXTURE(ViewFixture, "Entities are placed in the world, each in its own way")
{
	const std::string parent = Create("parent"), child = Create("child", parent), other = Create("other");
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Transform", "Values":
			{"Position": [1, 2, 3], "Rotation": [0, 90, 0], "Scale": [2, 2, 2]}})",
							 {parent}));
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Transform", "Values":
			{"Position": [0.1, 0.2, 0.3], "Rotation": [10, 20, 30], "Scale": [1, 3, 1]}})",
							 {child}));
	const Transform before = Get<Transform>(child);
	const std::string text = Text();
	Run("Entity.Place",
		With(R"({"Entities": [{"Entity": $1, "Position": [5, 6, 7]}, {"Entity": $2, "Scale": [1, 2, 3]}]})",
			{child, other}));
	CheckNear(InWorld(child), {5, 6, 7});
	CHECK_EQ(Get<Transform>(child).Rotation, before.Rotation); // Exactly, not nearly.
	CHECK_EQ(Get<Transform>(child).Scale, before.Scale);
	CHECK_EQ(Get<Transform>(other).Scale, vec3(1, 2, 3));
	Run("Edit.Undo"); // One step.
	CHECK_EQ(Text(), text);

	// Whichever is named first: where the child goes is decided after its parent has gone.
	Run("Entity.Place",
		With(R"({"Entities": [{"Entity": $1, "Position": [5, 6, 7], "Rotation": [0, 30, 0], "Scale": [1, 1, 1]},
			{"Entity": $2, "Position": [-4, 0, 0], "Rotation": [0, 45, 0]}]})",
			{child, parent}));
	CheckNear(InWorld(parent), {-4, 0, 0});
	CheckNear(InWorld(child), {5, 6, 7});
	CheckNear(InWorld(child, "Degrees"), {0, 30, 0}, 1e-3f);
	CheckNear(InWorld(child, "Scale"), {1, 1, 1});
	Run("Entity.Place", With(R"({"Entities": [{"Entity": $1, "Position": [1, 0, 0]}], "InWorld": false})", {child}));
	CHECK_EQ(Get<Transform>(child).Position, vec3(1, 0, 0));

	CHECK_EQ(FailureOf("Entity.Place", With(R"({"Entities": [{"Entity": $1, "Position": [1, 0]}]})", {child})),
		"Entity.Place.Entities.Position has to be a list of 3 numbers, not a list of 2");
	CHECK_EQ(FailureOf("Entity.Place", With(R"({"Entities": [{"Entity": $1}, {"Entity": $1}]})", {child})),
		"\"child\" is named twice");
	Run("Entity.Place", With(R"({"Entities": [{"Entity": $1, "Scale": [0, 1, 1]}]})", {parent}));
	CHECK_EQ(FailureOf("Entity.Place", With(R"({"Entities": [{"Entity": $1, "Position": [1, 0, 0]}]})", {child})),
		"\"child\" cannot be placed in the world, because \"parent\" is scaled to nothing");
	Run("Component.Remove", With(R"({"Entities": [$1], "Component": "Transform"})", {other}));
	CHECK_EQ(FailureOf("Entity.Place", With(R"({"Entities": [{"Entity": $1}]})", {other})),
		"\"other\" has no Transform. Component.Add gives it one");
}

TEST_CASE_FIXTURE(ViewFixture, "What is put where it is already stays exactly there, also in a stretched parent")
{
	const std::string parent = Create("parent"), child = Create("child", parent);
	const auto set = [&](const std::string& id, const char* values)
	{
		Run("Component.Set",
			With(R"({"Entities": [$1], "Component": "Transform", "Values": )" + std::string(values) + "}", {id}));
	};
	for (const char* stretched : {R"({"Rotation": [0, 30, 0], "Scale": [1, 4, 2]})", R"({"Scale": [-1, 1, 1]})"})
	{
		set(parent, stretched);
		set(child, R"({"Position": [1, 2, 3], "Rotation": [10, 50, 30], "Scale": [1, 2, 0.5]})");
		const Transform before = Get<Transform>(child);
		const vec3 position = InWorld(child), scale = InWorld(child, "Scale"), degrees = InWorld(child, "Degrees");
		const Json arguments = Json::MakeObject(
			{{"Entities", Json::MakeArray({Json::MakeObject({{"Entity", child}, {"Position", ToJson(position)},
							  {"Rotation", ToJson(degrees)}, {"Scale", ToJson(scale)}})})}});
		Run("Entity.Place", WriteJson(arguments));
		CheckNear(Get<Transform>(child).Position, before.Position);
		CheckNear(Get<Transform>(child).Scale, before.Scale);
		CHECK_GT(std::abs(glm::dot(Get<Transform>(child).Rotation, before.Rotation)), 0.99999f);
	}
	// In a mirrored one it is turned as asked for.
	Run("Entity.Place", With(R"({"Entities": [{"Entity": $1, "Rotation": [0, 70, 0]}]})", {child}));
	CheckNear(InWorld(child, "Degrees"), {0, 70, 0}, 1e-2f);
}

TEST_SUITE_END();
