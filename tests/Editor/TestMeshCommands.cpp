#include "Editor/Modelling/MeshTools.h"
#include "Editor/SessionFixture.h"
#include "Engine/Core/File.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Render/Components.h"
#include "TemporaryFolder.h"

#include <cmath>
#include <numbers>

using namespace Engine;
using namespace Engine::Editor;
using namespace Engine::Editor::Modelling;

TEST_SUITE_BEGIN("MeshCommands");

namespace
{

struct MeshFixture : SessionFixture
{
	std::string Make(std::string_view command, const std::string& arguments)
	{
		return Run(command, arguments).Find("Entity")->AsString();
	}
	std::string MakeBox(const std::string& more = "")
	{
		return Make("Mesh.MakeForm", R"({"Form": "Box")" + more + "}");
	}
	const EditMesh& MeshOf(const std::string& id) { return *Get<EditableMesh>(id).Content; }
	// Checks that it is sound and closed.
	double VolumeOf(const std::string& id)
	{
		const EditMesh& mesh = MeshOf(id);
		CHECK_EQ(WhatIsWrong(mesh), "");
		CHECK(IsClosed(mesh));
		return Modelling::VolumeOf(mesh);
	}
	std::string AddMaterial(const char* name)
	{
		return Run("Asset.Create", std::string(R"({"Path": ")") + name + ".material\"}").Find("Asset")->AsString();
	}
	void OpenProject()
	{
		Run("Project.Create", WriteJson(Json::MakeObject(
								  {{"Folder", PathToUtf8(std::filesystem::weakly_canonical(Temporary / "Game"))}})));
	}

	Tests::TemporaryFolder Temporary;
};

bool IsNear(double found, double wanted)
{
	return std::abs(found - wanted) < 1e-6 * std::max(1.0, std::abs(wanted));
}

} // namespace

TEST_CASE_FIXTURE(MeshFixture, "Every form is made by its measures, as one step")
{
	for (const char* form :
		{"Box", "Sphere", "Cylinder", "Capsule", "Cone", "Torus", "Arrow", "Rectangle", "Disc", "Stairs"})
	{
		CAPTURE(std::string(form));
		Run("Scene.New", R"({"DiscardChanges": true})"); // What is compared stays short that way.
		const std::string before = Text();
		const std::string id = Make("Mesh.MakeForm", std::string(R"({"Form": ")") + form + "\"}");
		CHECK_EQ(Editor->Scene().NameOf(Find(id)), form);
		CHECK_FALSE(MeshOf(id).IsEmpty());
		CHECK_EQ(IsClosed(MeshOf(id)), form != std::string("Rectangle") && form != std::string("Disc"));
		CHECK_FALSE(bool(Get<MeshRenderer>(id).Mesh));
		const std::string after = Text();
		Run("Edit.Undo");
		CHECK_EQ(Text(), before);
		Run("Edit.Redo");
		CHECK_EQ(Text(), after);
	}

	const std::string box = MakeBox(R"(, "Measures": {"Width": 2, "Height": 3, "WidthParts": 4}, "Pivot": "Middle",
		"Position": [1, 2, 3], "Name": "Crate", "Faces": "Quads")");
	CHECK(IsNear(VolumeOf(box), 6));
	CHECK_EQ(BoxOf(MeshOf(box)).Min.y, -1.5);
	CHECK_EQ(Get<Transform>(box).Position, vec3(1, 2, 3));
	CHECK_EQ(Editor->Scene().NameOf(Find(box)), "Crate");
	const std::string stairs =
		Make("Mesh.MakeForm", R"({"Form": "Stairs", "Measures": {"Type": "Spiral", "Steps": 20, "SpiralAngle": 720}})");
	CHECK_GT(BoxOf(MeshOf(stairs)).Max.y, 3.9);

	const auto failure = [&](const char* arguments) { return FailureOf("Mesh.MakeForm", arguments); };
	CHECK_EQ(failure(R"({"Form": "Disc", "Measures": {"Width": 2}})"),
		"a Disc has no measure 'Width'. It has Radius, Slices, Rings, HoleRadius");
	CHECK_EQ(failure(R"({"Form": "Cone", "Measures": {"Slices": 2}})"),
		"Slices has to be a whole number from 3 to 256, not the number 2");
	CHECK_EQ(failure(R"({"Form": "Box", "Measures": {"Width": "2"}})"),
		"Width has to be a number from 0.01 to 1000, not the text \"2\"");
	CHECK_EQ(failure(R"({"Form": "Stairs", "Measures": {"Type": "Round"}})"),
		"Type has to be \"Linear\" or \"Floating\" or \"Curved\" or \"Spiral\", not the text \"Round\"");
	CHECK_NE(failure(R"({"Form": "Box", "Parent": "00000000000000ff"})").find("00000000000000ff"), std::string::npos);
}

TEST_CASE_FIXTURE(MeshFixture, "Outlines and paths on the ground become bodies")
{
	const std::string plate = Make("Mesh.Extrude", R"({"Points": [[0, 0], [4, 0], [4, 3], [0, 3]],
		"Holes": [[[1, 1], [2, 1], [2, 2], [1, 2]]], "Height": 0.5})");
	CHECK(IsNear(VolumeOf(plate), 5.5));
	CHECK_EQ(BoxOf(MeshOf(plate)).Min.z, -3); // Ahead is -Z.
	CHECK_NE(FailureOf("Mesh.Extrude", R"({"Points": [[0, 0], [1, 1], [1, 0], [0, 1]]})"), "no error");

	const std::string wall = Make("Mesh.ExtrudePath",
		R"({"Points": [[0, 0], [4, 0], [4, 4], [0, 4]], "Look": {"Width": 0.5, "Height": 3, "IsClosed": true}})");
	CHECK(IsNear(VolumeOf(wall), (4.5 * 4.5 - 3.5 * 3.5) * 3));
	const std::string ramp =
		Make("Mesh.ExtrudePath", R"({"Points": [[0, 0], [0, 4]], "Look": {"Width": 2, "Height": 0.2, "Rise": 1}})");
	CHECK(IsNear(BoxOf(MeshOf(ramp)).Max.y, 1.2));
}

TEST_CASE_FIXTURE(MeshFixture, "Outlines are turned, and lines filled, where they stand")
{
	const std::string ring = Make(
		"Mesh.Revolve", R"({"Points": [[1, 0], [2, 0], [2, 1], [1, 1]], "IsClosed": true, "Turning": {"Steps": 64}})");
	const double sector =
		64.0 / 2 * std::sin(2 * std::numbers::pi / 64); // Of a circle in 64 pieces, for a radius of 1.
	CHECK(IsNear(VolumeOf(ring), sector * (4 - 1)));

	// The same outline, drawn standing two metres to the right and turned round there.
	const std::string outline =
		Make("Spline.Draw", R"({"Points": [[-1, 0, 0], [0, 0, 0], [0, 1, 0], [-1, 1, 0]], "IsClosed": true,
		"IsRound": false, "Position": [4, 0, 0]})");
	const std::string other =
		Make("Mesh.Revolve", With(R"({"Spline": $1, "Position": [2, 0, 0], "Turning": {"Steps": 64}})", {outline}));
	CHECK(IsNear(VolumeOf(other), sector * (4 - 1)));
	CHECK_NE(FailureOf("Mesh.Revolve", With(R"({"Spline": $1, "Points": [[1, 0], [2, 0]]})", {outline}))
				 .find("cannot both be given"),
		std::string::npos);

	const std::string plate =
		Make("Mesh.FromSplines", With(R"({"Splines": [$1], "Look": {"Thickness": 0.5}})", {outline}));
	CHECK(IsNear(VolumeOf(plate), 0.5));
	CHECK(IsNear(BoxOf(MeshOf(plate)).Min.x, 3));
	const std::string line = Make("Spline.Draw", R"({"Points": [[0, 0, 0], [0, 0, -2]], "IsRound": false})");
	const std::string tube = Make(
		"Mesh.FromSplines", With(R"({"Splines": [$1], "Look": {"Kind": "Tube", "Radius": 0.5, "Sides": 4}})", {line}));
	CHECK(IsNear(VolumeOf(tube), 1)); // A square with half a metre from the middle to each corner.
	CHECK_NE(FailureOf("Mesh.FromSplines", With(R"({"Splines": [$1]})", {tube})).find("has no line in Splines"),
		std::string::npos);
	CHECK_EQ(FailureOf("Spline.Draw", R"({"Points": [[0, 0, 0]]})"), "a line needs two points at least, not 1");
}

TEST_CASE_FIXTURE(MeshFixture, "Whole lines with their handles are put down at once, turned as one likes")
{
	OpenProject();
	const std::string lines = Make("Spline.Draw", R"({"Name": "Two", "Position": [1, 0, 0],
		"Rotation": [0, 0.70710678, 0, 0.70710678], "Lines": [
			{"Knots": [{"At": [0, 0, 0], "Out": [0, 0, -1]}, {"At": [2, 0, 0], "In": [0, 0, -1], "Corner": true}]},
			{"IsClosed": true, "Knots": [{"At": [0, 1, 0]}, {"At": [1, 1, 0]}, {"At": [0, 1, 1]}]}]})");
	const Splines& made = Get<Splines>(lines);
	REQUIRE_EQ(made.Lines.size(), 2);
	CHECK_EQ(made.Lines[0].Knots[0].Out, dvec3(0, 0, -1));
	CHECK(made.Lines[0].Knots[1].Corner);
	CHECK(made.Lines[1].IsClosed);
	const quat turned = Get<Transform>(lines).Rotation;
	CHECK(IsNear((turned * vec3(1, 0, 0)).z, -1));

	CHECK_EQ(FailureOf("Spline.Draw", R"({"Points": [[0, 0, 0], [1, 0, 0]],
		"Lines": [{"Knots": [{"At": [0, 0, 0]}, {"At": [1, 0, 0]}]}]})"),
		"a line is either drawn through Points or given in Lines, not both at once");
	CHECK_EQ(FailureOf("Spline.Draw", R"({"Lines": [{"Knots": [{"At": [0, 0, 0]}]}]})"),
		"a line needs two points at least, not 1");
	CHECK_EQ(FailureOf("Spline.Draw", "{}"), "a line needs two points at least, not 0");
}

TEST_CASE_FIXTURE(MeshFixture, "Rooms with doors and ramps are built of cubes")
{
	OpenProject();
	// Four metres by three and three high, with walls of half a metre and no ceiling, and a door.
	const std::string room = Make("Mesh.PutCubes", R"({"CellSize": 0.5, "Position": [10, 0, 0], "Blocks": [
		{"From": [0, 0, 0], "To": [8, 6, 6]},
		{"From": [1, 1, 1], "To": [7, 6, 5], "IsTaken": true},
		{"From": [3, 1, 5], "To": [5, 5, 6], "IsTaken": true}]})");
	const double walls = 4 * 3 * 3 - 3 * 2.5 * 2 - 1 * 2 * 0.5;
	CHECK(IsNear(VolumeOf(room), walls));
	CHECK_EQ(BoxOf(MeshOf(room)).Max.x, 4);

	const std::string before = Text(), brick = AddMaterial("Brick");
	Run("Mesh.PutCubes", With(R"({"Entity": $1, "CellSize": 1, "Material": $2, "Blocks": [
		{"From": [4, 0, 0], "To": [6, 1, 1], "Corners": [2, 2, 0, 0]}]})",
							 {room, brick}));
	CHECK(IsNear(VolumeOf(room), walls + 2)); // High at the wall and nothing two metres from it.
	CHECK_EQ(BoxOf(MeshOf(room)).Max.y, 3);
	REQUIRE_EQ(Get<MeshRenderer>(room).Materials.size(), 2);
	CHECK_FALSE(bool(Get<MeshRenderer>(room).Materials[0]));
	CHECK_EQ(Get<MeshRenderer>(room).Materials[1].ToText(), brick);
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);

	// A roof cut to a slope, from any side.
	for (const auto& [side, size] :
		std::initializer_list<std::pair<const char*, vec3>>{{"PlusX", {2, 1, 1}}, {"MinusX", {2, 1, 1}},
			{"PlusY", {1, 2, 1}}, {"MinusY", {1, 2, 1}}, {"PlusZ", {1, 1, 2}}, {"MinusZ", {1, 1, 2}}})
		for (const bool isTaken : {false, true})
		{
			CAPTURE(std::string(side));
			CAPTURE(isTaken);
			const std::string box = std::format("[{}, {}, {}]", size.x, size.y, size.z);
			std::string blocks =
				std::format(R"({{"From": [0, 0, 0], "To": {}, "Side": "{}", "Corners": [1, 2, 2, 1], "IsTaken": {}}})",
					box, side, isTaken);
			if (isTaken)
				blocks = std::format(R"({{"From": [0, 0, 0], "To": {}}}, )", box) + blocks;
			CHECK(IsNear(VolumeOf(Make("Mesh.PutCubes", R"({"Blocks": [)" + blocks + "]}")), isTaken ? 0.5 : 1.5));
		}

	const auto failure = [&](const char* blocks)
	{ return FailureOf("Mesh.PutCubes", std::string(R"({"Blocks": [)") + blocks + "]}"); };
	CHECK_EQ(failure(R"({"From": [0, 0, 0], "To": [1, 0, 1]})"),
		"Blocks[0].To has to be above From on each axis, and is not on Y");
	CHECK_EQ(failure(R"({"From": [0, 0, 0], "To": [1, 1, 1], "Corners": [1, 2]})"),
		"Blocks[0].Corners needs four numbers, one for each corner, not 2");
	CHECK_EQ(failure(R"({"From": [0, 0, 0], "To": [1, 1, 1], "Corners": [0, 0, 0, 0]})"),
		"Blocks[0].Corners are all 0, so there is nothing between them and the other side");
	CHECK_EQ(failure(R"({"From": [0, 0, 0], "To": [1, 1, 1], "IsTaken": true})"),
		"nothing is left of it. Blocks that are not IsTaken add something");
}

TEST_CASE_FIXTURE(MeshFixture, "Bodies are combined where they stand in the world")
{
	OpenProject();
	const std::string red = AddMaterial("Red"), holder = Create("Holder");
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Transform",
		"Values": {"Position": [100, 0, 0], "Rotation": [0, 90, 0], "Scale": [2, 2, 2]}})",
							 {holder}));
	const std::string block =
		MakeBox(R"(, "Measures": {"Width": 4, "Depth": 4, "Height": 2}, "Position": [100, 0, 0])");
	const std::string cutter =
		MakeBox(With(R"(, "Parent": $1, "Position": [0, 0.5, 0], "Material": $2)", {holder, red}));
	const std::string before = Text();
	Run("Mesh.Combine", With(R"({"Entity": $1, "Others": [$2], "How": "Subtract"})", {block, cutter}));
	CHECK(IsNear(VolumeOf(block), 32 - 4)); // Two metres wide, and half of its two metres of height are above.
	CHECK_EQ(Find(cutter), Entity::None);
	REQUIRE_EQ(Get<MeshRenderer>(block).Materials.size(), 2);
	CHECK_EQ(Get<MeshRenderer>(block).Materials[1].ToText(), red); // The hole looks as what cut it.
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);

	Run("Mesh.Combine", With(R"({"Entity": $1, "Others": [$2], "KeepOthers": true})", {block, cutter}));
	CHECK(IsNear(VolumeOf(block), 32 + 4));
	CHECK_NE(Find(cutter), Entity::None);
	Run("Edit.Undo");
	Run("Mesh.Combine", With(R"({"Entity": $1, "Others": [$2], "How": "Intersect"})", {block, cutter}));
	CHECK(IsNear(VolumeOf(block), 4));

	const std::string flat = Make("Mesh.MakeForm", R"({"Form": "Disc"})"), empty = Create("Empty");
	CHECK_NE(FailureOf("Mesh.Combine", With(R"({"Entity": $1, "Others": [$2]})", {block, flat})).find("\"Disc\""),
		std::string::npos);
	CHECK_EQ(FailureOf("Mesh.Combine", With(R"({"Entity": $1, "Others": [$1]})", {block})), "\"Box\" is named twice");
	CHECK_NE(FailureOf("Mesh.Combine", With(R"({"Entity": $1, "Others": [$2]})", {empty, block}))
				 .find("\"Empty\" has no EditableMesh"),
		std::string::npos);
	const std::string child = MakeBox(With(R"(, "Parent": $1)", {block}));
	CHECK_NE(FailureOf("Mesh.Combine", With(R"({"Entity": $1, "Others": [$2]})", {child, block})).find("KeepOthers"),
		std::string::npos);
}

TEST_CASE_FIXTURE(MeshFixture, "Faces are told, painted and get their texture anew")
{
	OpenProject();
	const std::string box = MakeBox(R"(, "Measures": {"Width": 2})"), red = AddMaterial("Red");
	const Json read = Run("Mesh.Read", With(R"({"Entity": $1})", {box}));
	CHECK_EQ(read.Find("Points")->AsInteger(), 8);
	CHECK(read.Find("IsClosed")->AsBool());
	CHECK(IsNear(read.Find("Volume")->AsReal(), 2));
	CHECK_EQ(WriteJson(*read.Find("Max"), JsonStyle::Compact), "[1,1,0.5]");
	CHECK(read.Find("Problem")->IsNull());
	const Json::Array& faces = read.Find("Faces")->AsArray();
	REQUIRE_EQ(faces.size(), 6);
	const auto top =
		std::ranges::find_if(faces, [](const Json& face) { return face.Find("Normal")->AsArray()[1].AsReal() > 0.9; });
	REQUIRE(top != faces.end());
	CHECK(IsNear(top->Find("Area")->AsReal(), 2));
	CHECK(IsNear(top->Find("Center")->AsArray()[1].AsReal(), 1));

	const std::string group = std::to_string(top->Find("Group")->AsInteger());
	const auto withMaterial = [&](uint16_t number)
	{ return std::ranges::count(MeshOf(box).Triangles, number, &EditTriangle::Material); };
	Run("Mesh.Paint", With(R"({"Entity": $1, "Material": $2, "Faces": [)" + group + "]}", {box, red}));
	CHECK_EQ(withMaterial(1), 2);
	CHECK_EQ(withMaterial(0), 10);
	Run("Mesh.Paint", With(R"({"Entity": $1, "Material": $2})", {box, red}));
	CHECK_EQ(withMaterial(1), 12);
	CHECK_EQ(Get<MeshRenderer>(box).Materials.size(), 2); // One that is there already is not added again.
	Run("Mesh.MapUv", With(R"({"Entity": $1, "UvMetres": 4})", {box}));
	float least = 1e9f, most = -1e9f;
	for (const EditTriangle& triangle : MeshOf(box).Triangles)
		for (const vec2& uv : triangle.Uv)
		{
			least = std::min(least, uv.x);
			most = std::max(most, uv.x);
		}
	CHECK(IsNear(most - least, 0.5));
	CHECK_NE(FailureOf("Mesh.Paint", With(R"({"Entity": $1, "Faces": [77]})", {box})).find("has no face 77"),
		std::string::npos);
	CHECK_NE(FailureOf("Mesh.Paint", With(R"({"Entity": $1, "Material": $1})", {box})), "no error");
}

TEST_CASE_FIXTURE(MeshFixture, "A mesh is written whole, saved with the scene and read again")
{
	const std::string wedge = Make("Mesh.Write", R"({"Name": "Wedge", "Position": [0, 1, 0], "Mesh": {
		"Points": [[0, 0, 0], [1, 0, 0], [0, 1.1, 0], [0, 0, -1]],
		"Triangles": [[0, 1, 2], [0, 2, 3, [0, 0], [0, 1], [1, 0], 1], [0, 3, 1, [0, 0], [0, 0], [0, 0], 2],
			[1, 3, 2, [0, 0], [0, 0], [0, 0], 3, 5]]}})");
	CHECK(IsNear(VolumeOf(wedge), 1.1 / 6));
	CHECK_EQ(MeshOf(wedge).Points[2].y, 1.1); // To the last digit.
	CHECK_EQ(MeshOf(wedge).Triangles[3].Smooth, 5);

	const std::string text = Text();
	CHECK_NE(text.find("[0, 2, 3, [0, 0], [0, 1], [1, 0], 1]"), std::string::npos);
	const Result<LoadedScene> loaded = LoadScene(Components, *ReadJson(text));
	REQUIRE(loaded.IsOk());
	CHECK(loaded->Problems.empty());
	CHECK_EQ(WriteJson(SaveScene(*loaded->Content)), text);

	Run("Mesh.Write", With(R"({"Entity": $1, "Mesh": {}})", {wedge}));
	CHECK(MeshOf(wedge).IsEmpty());
	Run("Edit.Undo");
	CHECK_EQ(Text(), text);
	CHECK_NE(FailureOf("Mesh.Write", R"({"Mesh": {"Points": [[0, 0, 0]], "Triangles": [[0, 1, 2]]}})")
				 .find("Triangles[0] has a corner at the point 1, but there are 1"),
		std::string::npos);
	CHECK_NE(
		FailureOf("Mesh.Write", R"({"Mesh": {"Points": [[0, 0, 0], [1, 0, 0], [2, 0, 0]], "Triangles": [[0, 1, 2]]}})")
			.find("the mesh cannot be used"),
		std::string::npos);
}

TEST_CASE_FIXTURE(MeshFixture, "The borders of faces become lines")
{
	const std::string box = MakeBox(R"(, "Position": [3, 0, 0])");
	const auto lines = [&](const std::string& arguments)
	{
		const std::string id = Make("Spline.FromMesh", With(R"({"Entity": $1)" + arguments + "}", {box}));
		CHECK_EQ(Get<Transform>(id).Position, vec3(3, 0, 0));
		return Get<Splines>(id).Lines;
	};
	CHECK_EQ(lines("").size(), 12);
	const std::vector<Spline> one = lines(R"(, "Faces": [0])");
	REQUIRE_EQ(one.size(), 1);
	CHECK(one[0].IsClosed);
	CHECK_EQ(one[0].Knots.size(), 4);
	CHECK_NE(FailureOf("Spline.FromMesh", With(R"({"Entity": $1, "Look": {"Between": false}})", {box}))
				 .find("has no such lines"),
		std::string::npos);
	const std::string round = Make("Spline.Draw", R"({"Points": [[0, 0, 0], [1, 0, 1], [2, 0, 0]]})");
	CHECK_NE(Get<Splines>(round).Lines[0].Knots[1].Out, dvec3(0.0));
}

TEST_CASE_FIXTURE(MeshFixture, "Changes of a mesh and of its component are undone in their order")
{
	const std::string box = MakeBox();
	const std::string whole = Text();
	Run("Edit.BeginGroup", R"({"Label": "Several"})");
	Run("Mesh.MapUv", With(R"({"Entity": $1, "UvMetres": 2})", {box}));
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "EditableMesh", "Values": {"Content": {}}})", {box}));
	Run("Mesh.Write", With(R"({"Entity": $1, "Mesh": {"Points": [[0, 0, 0], [1, 0, 0], [0, 1, 0]],
		"Triangles": [[0, 1, 2]]}})",
						  {box}));
	Run("Component.Remove", With(R"({"Entities": [$1], "Component": "EditableMesh"})", {box}));
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "EditableMesh"})", {box}));
	Run("Mesh.Write", With(R"({"Entity": $1, "Mesh": {"Points": [[0, 0, 0], [2, 0, 0], [0, 1, 0]],
		"Triangles": [[0, 1, 2]]}})",
						  {box}));
	Run("Edit.EndGroup");
	const std::string after = Text();
	Run("Edit.Undo");
	CHECK_EQ(Text(), whole);
	Run("Edit.Redo");
	CHECK_EQ(Text(), after);
	Run("Edit.Undo");
	CHECK_EQ(Text(), whole);

	// What ends as it began is no step at all.
	Run("Mesh.MapUv", With(R"({"Entity": $1, "UvMetres": 1})", {box}));
	const size_t steps = Run("Edit.History").Find("Done")->AsArray().size();
	Run("Mesh.MapUv", With(R"({"Entity": $1, "UvMetres": 1})", {box}));
	CHECK_EQ(Run("Edit.History").Find("Done")->AsArray().size(), steps);
}

TEST_SUITE_END();
