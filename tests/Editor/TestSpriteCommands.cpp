#include "Editor/SessionFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Image.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/SpriteComponents.h"
#include "TemporaryFolder.h"

using namespace Engine;
using namespace Engine::Editor;

namespace
{

// A project with one picture in it.
struct SpriteFixture : SessionFixture
{
	SpriteFixture()
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
		// Two figures and, below them, a flat one. In the first is a hole.
		AddPicture("Sheet.png", {
									"####  ##        ",
									"#  #  ##        ",
									"#  #  ##        ",
									"####  ##        ",
									"                ",
									"                ",
									"  ##########    ",
									"  ##########    ",
								});
	}
	// Returns its id.
	std::string AddPicture(const char* name, const std::vector<std::string>& rows)
	{
		Image image(static_cast<uint32_t>(rows[0].size()), static_cast<uint32_t>(rows.size()));
		for (uint32_t y = 0; y < image.Height; y++)
			for (uint32_t x = 0; x < image.Width; x++)
				if (rows[y][x] == '#')
					std::fill_n(image.At(x, y), 4, uint8_t(255));
		REQUIRE(SavePng(Folder / "Game" / name, image).IsOk());
		Run("Asset.Refresh");
		return Editor->Assets().FindFile(name)->Id.ToText();
	}
	std::string Sheet() const { return Editor->Assets().FindFile("Sheet.png")->Id.ToText(); }
	std::string Place(const char* component, const std::string& fields, const std::string& position = "[0, 0, 0]")
	{
		return Run("Entity.Create", R"({"Name": "Flat", "Components": {"Transform": {"Position": )" + position +
										R"(}, ")" + component + "\": " + With(fields, {Sheet()}) + "}}")
			.Find("Entity")
			->AsString();
	}
	std::string Rows(const std::string& map, std::string_view more = "")
	{
		std::string out;
		const Json read = Run("TileMap.Read", With("{\"Entity\": $1" + std::string(more) + "}", {map}));
		for (const Json& row : read.Find("Rows")->AsArray())
			out += (out.empty() ? "" : "/") + row.AsString();
		return out;
	}
	int64_t Changed(const char* command, const std::string& map, const char* arguments)
	{
		return Run(command, With("{\"Entity\": $1, " + std::string(arguments) + "}", {map}))
			.Find("Changed")
			->AsInteger();
	}
	std::string Pick(const char* at) // "Flat" or "nothing", in a picture with 100 pixels to the metre.
	{
		const Json hit = Run("View.Pick", R"({"Width": 400, "Height": 400, "At": )" + std::string(at) + "}");
		return hit.Find("Entity")->IsNull() ? "nothing" : hit.Find("Name")->AsString();
	}

	Tests::TemporaryFolder Folder;
};

} // namespace

TEST_SUITE_BEGIN("SpriteCommands");

TEST_CASE_FIXTURE(SpriteFixture, "A level is written as a text, read again and taken back")
{
	Run("Asset.Set",
		With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [4, 4], "Sheet.PixelsPerMetre": 8}})", {Sheet()}));
	const std::string map = Place("TileMap", R"({"Texture": $1})");
	const std::string before = Text();
	CHECK_EQ(Rows(map), "");
	const auto write = [&](const char* arguments) { return Changed("TileMap.Write", map, arguments); };
	CHECK_EQ(write(R"("At": [-2, 5], "Rows": ["..##", "é/ #"], "Legend": {"#": 3, "é": 0,
		"/": {"Frame": 7, "IsFlippedX": true, "IsTurned": true}})"),
		5);
	const TileMap& tiles = Get<TileMap>(map);
	CHECK_EQ(tiles.At({0, 5}), 3);
	CHECK_EQ(tiles.At({-2, 5}), Tile::Nothing);
	CHECK_EQ(tiles.At({-2, 4}), 0);
	CHECK_EQ(tiles.At({-1, 4}), Tile{7, true, false, true}.Pack());
	CHECK_EQ(tiles.At({1, 4}), 3);

	const Json read = Run("TileMap.Read", With(R"({"Entity": $1})", {map}));
	CHECK_EQ(WriteJson(read, JsonStyle::Compact),
		R"({"CellSize":[0.5,0.5],"At":[-2,5],"Rows":["..##","AB.#"],"Legend":{"#":3,"A":0,"B":{"Frame":7,"IsFlippedX":true,)"
		R"("IsFlippedY":false,"IsTurned":true}}})");
	CHECK_EQ(Rows(map, R"(, "At": [-3, 4], "Width": 3, "Height": 2)"), ".#A/...");

	// What was read can be written as it is.
	const std::string written = Text();
	const std::string copy = Place("TileMap", R"({"Texture": $1})");
	Json arguments = Json::MakeObject({{"Entity", copy}});
	for (const char* field : {"At", "Rows", "Legend"})
		arguments.Set(field, *read.Find(field));
	Run("TileMap.Write", WriteJson(arguments));
	CHECK_EQ(Rows(copy), Rows(map));
	Run("Edit.Undo");
	Run("Edit.Undo");

	// A space leaves what is there and a point takes it away.
	CHECK_EQ(write(R"("At": [-2, 5], "Rows": ["1 . "], "Legend": {"1": 1})"), 2);
	CHECK_EQ(Rows(map), "#..A/BC.A");
	Run("Edit.Undo");
	CHECK_EQ(Text(), written);
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);
	Run("Edit.Redo");
	CHECK_EQ(Text(), written);

	const auto failure = [&](const char* wrong)
	{ return FailureOf("TileMap.Write", With("{\"Entity\": $1, " + std::string(wrong) + "}", {map})); };
	CHECK_EQ(failure(R"("Rows": ["#", "#x"], "Legend": {"#": 1})"), "Legend does not say what \"x\" in row 1 is");
	CHECK_EQ(failure(R"("Rows": ["#"], "Legend": {"#": 8})"),
		"Legend.#: the texture 'Sheet' has no frame 8. By its Sheet it has 8, counted from 0");
	CHECK_EQ(failure(R"("Rows": ["#"], "Legend": {"##": 1})"),
		"Legend names \"##\", but each of its names is one letter and no space");
	CHECK_EQ(failure(R"("Rows": ["#"], "Legend": {"#": "one"})"),
		"Legend.#.Frame has to be a whole number from -1 to 16777215, not the text \"one\"");
	CHECK_EQ(FailureOf("TileMap.Read", With(R"({"Entity": $1, "Width": 3})", {map})),
		"Width and Height are needed both, or none of them for all of the map");
	CHECK_EQ(FailureOf("TileMap.Read", With(R"({"Entity": $1})", {Create("Tree")})),
		"\"Tree\" has no TileMap. Component.Add gives it one");
}

TEST_CASE_FIXTURE(SpriteFixture, "A map in which every tile is another one can be read and written")
{
	const std::string map =
		Run("Entity.Create", R"({"Name": "Map", "Components": {"TileMap": {}}})").Find("Entity")->AsString();
	TileMap& tiles = *const_cast<World&>(Editor->Shown()).TryGet<TileMap>(Editor->Shown().Find(*EntityId::Parse(map)));
	for (int i = 0; i < 256 * 256; i++)
		tiles.Put({i % 256, i / 256}, i);
	const Json read = Run("TileMap.Read", With(R"({"Entity": $1})", {map}));
	CHECK_EQ(read.Find("Legend")->AsObject().size(), 256 * 256);

	// As it goes over the wire.
	const std::string copy =
		Run("Entity.Create", R"({"Name": "Copy", "Components": {"TileMap": {}}})").Find("Entity")->AsString();
	Json arguments = Json::MakeObject({{"Entity", copy}});
	for (const char* field : {"At", "Rows", "Legend"})
		arguments.Set(field, *read.Find(field));
	const Result<Json> sent = ReadJson(WriteJson(arguments));
	REQUIRE_MESSAGE(sent.IsOk(), sent.GetError().Describe());
	CHECK_EQ(Run("TileMap.Write", WriteJson(*sent)).Find("Changed")->AsInteger(), 256 * 256);
	CHECK_EQ(Get<TileMap>(copy).At({255, 255}), 256 * 256 - 1);
	CHECK_EQ(Get<TileMap>(copy).At({0, 200}), 200 * 256);
}

TEST_CASE_FIXTURE(SpriteFixture, "Tiles are painted, filled in and flooded")
{
	const std::string map = Place("TileMap", "{}"); // Without a texture any number is good.
	CHECK_EQ(Changed("TileMap.Fill", map, R"("From": [4, 3], "To": [0, 0], "Frame": 1)"), 20);
	CHECK_EQ(Changed("TileMap.Fill", map, R"("From": [1, 1], "To": [3, 2], "Frame": -1)"), 6);
	CHECK_EQ(Rows(map), "#####/#...#/#...#/#####");
	CHECK_EQ(Changed("TileMap.Flood", map, R"("At": [2, 2], "Frame": 5)"), 6);
	CHECK_EQ(Rows(map), "#####/#AAA#/#AAA#/#####");
	CHECK_EQ(Changed("TileMap.Paint", map, R"("Cells": [[2, 0], [1, 1], [2, 0], [0, 0]], "Frame": 1)"), 1);
	CHECK_EQ(Rows(map), "#####/#AAA#/##AA#/#####");
	// Only what touches by a side is connected.
	CHECK_EQ(Changed("TileMap.Flood", map, R"("At": [0, 3], "Frame": 2)"), 15);
	CHECK_EQ(Rows(map), "#####/#AAA#/##AA#/#####");
	CHECK_EQ(Changed("TileMap.Flood", map, R"("At": [0, 3], "Frame": 2)"), 0);
	CHECK_EQ(Editor->GetHistory().Steps().size(), 6); // The last one changed nothing.

	Run("TileMap.Paint", With(R"({"Entity": $1, "Cells": [[2, 0]], "Frame": -1})", {map}));
	Run("TileMap.Fill", With(R"({"Entity": $1, "From": [1, 1], "To": [3, 2], "Frame": -1})", {map}));
	CHECK_EQ(FailureOf("TileMap.Flood", With(R"({"Entity": $1, "At": [2, 1], "Frame": 1})", {map})),
		"the empty cells around 2, 1 are not enclosed by tiles: they go on past the map's edge. TileMap.Fill fills a "
		"rectangle");
	CHECK_EQ(FailureOf("TileMap.Flood", With(R"({"Entity": $1, "At": [99, 1], "Frame": 1})", {map})),
		"the empty cells around 99, 1 are not enclosed by tiles: they go on past the map's edge. TileMap.Fill fills a "
		"rectangle");
	CHECK_EQ(FailureOf("TileMap.Fill", With(R"({"Entity": $1, "From": [0, 0], "To": [9999, 99], "Frame": 1})", {map})),
		"10000 x 100 cells are more than the 262144 that can be filled at once");
	// Taking the last one away leaves nothing behind.
	Run("TileMap.Fill", With(R"({"Entity": $1, "From": [0, 0], "To": [4, 3], "Frame": -1})", {map}));
	CHECK(Get<TileMap>(map).Chunks.empty());
}

TEST_CASE_FIXTURE(SpriteFixture, "A stroke of the brush is one step, whatever else changes the map in between")
{
	const std::string map = Place("TileMap", "{}");
	const auto paint = [&](int x, int frame, const RunOptions& options = {})
	{
		Run("TileMap.Paint",
			With("{\"Entity\": $1, \"Cells\": [[" + std::to_string(x) +
					 ", 0], [-20, 9]], \"Frame\": " + std::to_string(frame) + "}",
				{map}),
			options);
	};
	const auto steps = [&] { return Editor->GetHistory().Steps().size(); };
	const std::string empty = Text();
	const size_t before = steps();
	for (const int x : {30, 5, 31, 5, 4})
		paint(x, x, {.MergeKey = "stroke"});
	const std::string painted = Text();
	CHECK_EQ(steps(), before + 1);
	Run("Edit.Undo");
	CHECK_EQ(Text(), empty);
	Run("Edit.Redo");
	CHECK_EQ(Text(), painted);

	// The whole component is changed before, between and after: each has to be taken back in its turn.
	const auto set = [&](const std::string& values)
	{ Run("Component.Set", With(R"({"Entities": [$1], "Component": "TileMap", "Values": )" + values + "}", {map})); };
	Run("Edit.BeginGroup", R"({"Label": "Several"})");
	set(R"({"Layer": 3})");
	paint(1, 1);
	set(R"({"Chunks": []})");
	paint(2, 2);
	paint(3, 3);
	set(R"({"Layer": 4})");
	Run("Component.Remove", With(R"({"Entities": [$1], "Component": "TileMap"})", {map}));
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "TileMap"})", {map}));
	paint(4, 4);
	Run("Edit.EndGroup");
	const std::string after = Text();
	Run("Edit.Undo");
	CHECK_EQ(Text(), painted);
	Run("Edit.Redo");
	CHECK_EQ(Text(), after);
	Run("Edit.BeginGroup", R"({"Label": "Nothing"})");
	paint(4, 9);
	paint(4, 4);
	Run("Edit.EndGroup");
	CHECK_EQ(Text(), after);
	CHECK_EQ(steps(), before + 2);
}

TEST_CASE_FIXTURE(SpriteFixture, "A picture is cut by what is empty between its figures")
{
	const auto sheet = [&](std::string_view more = "")
	{ return Run("Sheet.Read", With("{\"Texture\": $1" + std::string(more) + "}", {Sheet()})); };
	CHECK_EQ(WriteJson(sheet(), JsonStyle::Compact),
		R"({"Picture":[16,8],"PixelsPerMetre":100,"Count":1,"Columns":1,"Rows":1,)"
		R"("Frames":[{"Frame":0,"At":[0,0],"Size":[16,8],"SizeInMetres":[0.16,0.08]}],"Clips":[]})");
	CHECK_EQ(Run("Sheet.Cut", With(R"({"Texture": $1, "Pivot": [0.5, 0]})", {Sheet()})).Find("Count")->AsInteger(), 3);
	Json cut = sheet(R"(, "First": 1, "Most": 1)");
	CHECK_EQ(cut.Find("Count")->AsInteger(), 3);
	CHECK_EQ(cut.Find("Columns"), nullptr);
	CHECK_EQ(WriteJson(*cut.Find("Frames"), JsonStyle::Compact),
		R"([{"Frame":1,"At":[6,0],"Size":[2,4],"SizeInMetres":[0.02,0.04]}])");
	Run("Edit.Undo"); // In the file as well.
	CHECK_EQ(sheet().Find("Count")->AsInteger(), 1);
	Run("Edit.Redo");
	CHECK_EQ(sheet().Find("Count")->AsInteger(), 3);
	CHECK_EQ(Run("Sheet.Cut", With(R"({"Texture": $1, "Distance": 2})", {Sheet()})).Find("Count")->AsInteger(), 1);

	const std::string full = AddPicture("Full.png", {"###", "###"});
	CHECK_EQ(FailureOf("Sheet.Cut", With(R"({"Texture": $1})", {full})),
		"the texture 'Full' has no transparent pixels, so nothing in it tells where a frame ends. Sheet.CellSize cuts "
		"it "
		"into cells of one size");
	CHECK(FailureOf("Sheet.Read", With(R"({"Texture": $1})", {BuiltInMesh("Cube").ToText()})).find("Texture") !=
		  std::string::npos);
}

TEST_CASE_FIXTURE(SpriteFixture, "A click finds what is drawn on top, and nothing where a picture is empty")
{
	// The first figure, two metres large: its hole is a metre wide, in the middle of the picture.
	Run("Asset.Set",
		With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [4, 4], "Sheet.PixelsPerMetre": 2}})", {Sheet()}));
	Run("View.Set", R"({"From": [0, 0, 10], "At": [0, 0, 0], "FieldOfView": 22.6198649, "IsOrthographic": true})");
	const auto name = [&](const std::string& entity, const char* to)
	{ Run("Entity.Rename", With("{\"Entity\": $1, \"Name\": \"" + std::string(to) + "\"}", {entity})); };
	const auto set = [&](const std::string& entity, const char* component, const std::string& values)
	{
		Run("Component.Set",
			With("{\"Entities\": [$1], \"Component\": \"" + std::string(component) + "\", \"Values\": " + values + "}",
				{entity}));
	};
	const std::string ring = Place("SpriteRenderer", R"({"Texture": $1})");
	name(ring, "Ring");
	CHECK_EQ(Pick("[110, 200]"), "Ring");
	CHECK_EQ(Pick("[200, 200]"), "nothing");
	CHECK_EQ(Pick("[90, 200]"), "nothing");

	// Of the same distance, the later one in the outliner; else the nearer one; but the layer first of all.
	const std::string plain = Place("SpriteRenderer", R"({"Size": [4, 4]})");
	name(plain, "Plain");
	CHECK_EQ(Pick("[110, 200]"), "Plain");
	set(plain, "Transform", R"({"Position.z": -1})");
	CHECK_EQ(Pick("[110, 200]"), "Ring");
	CHECK_EQ(Pick("[200, 200]"), "Plain");
	set(plain, "SpriteRenderer", R"({"Layer": 1})");
	CHECK_EQ(Pick("[110, 200]"), "Plain");
	set(plain, "SpriteRenderer", R"({"Color": [1, 1, 1, 0]})"); // Nobody sees it.
	CHECK_EQ(Pick("[110, 200]"), "Ring");

	// Something solid in front of it hides it, whatever its layer.
	Run("Entity.Create", With(R"({"Name": "Cube", "Components": {"Transform": {"Position": [-0.75, 0, 3]},
		"MeshRenderer": {"Mesh": $1}}})",
							 {BuiltInMesh("Cube").ToText()}));
	CHECK_EQ(Pick("[110, 200]"), "Cube");
	CHECK_EQ(Pick("[290, 200]"), "Ring");

	// Of the frame 6 only the lower half is there.
	const std::string map = Place("TileMap", R"({"Texture": $1, "CellSize": [1, 1], "Layer": 2})", "[-2, 1, 0]");
	name(map, "Map");
	Run("TileMap.Write", With(R"({"Entity": $1, "Rows": ["#."], "Legend": {"#": 6}})", {map}));
	CHECK_EQ(Pick("[25, 20]"), "nothing"); // The upper half of the frame is empty.
	CHECK_EQ(Pick("[25, 80]"), "Map");
	CHECK_EQ(Pick("[150, 80]"), "nothing");
	const Json hit = Run("View.Pick", R"({"Width": 400, "Height": 400, "At": [25, 80]})");
	CHECK_EQ(WriteJson(*hit.Find("Normal"), JsonStyle::Compact), "[0,0,1]");
	CHECK_EQ(hit.Find("Position")->AsArray()[1].AsReal(), doctest::Approx(1.2));

	// And both are what the view is brought before.
	const auto frame = [&](const std::string& entity)
	{ return *FromJson<vec3>(*Run("View.Frame", With(R"({"Entities": [$1]})", {entity})).Find("At"), "At"); };
	CHECK_LT(glm::distance(frame(map), vec3(-1.5f, 1.5f, 0)), 1e-4f);
	CHECK_EQ(Editor->View().Eye({}).Lens.Height, doctest::Approx(1.1));
	CHECK_LT(glm::distance(frame(ring), vec3(0)), 1e-4f);
}

TEST_CASE_FIXTURE(SpriteFixture, "A project can begin flat")
{
	const auto check = [&]
	{
		CHECK_EQ(Tree(), "Camera Background Physics");
		CHECK(FindRules(Editor->Scene()).Rules.IsFlat);
		const Entity camera = FindCamera(Editor->Scene());
		REQUIRE_NE(camera, Entity::None);
		CHECK_EQ(Editor->Scene().TryGet<Camera>(camera)->Kind, Projection::Orthographic);
		// The view shows the same as the camera does.
		CHECK(Editor->View().IsOrthographic);
		CHECK_EQ(Editor->View().Eye({}).Lens.Height, doctest::Approx(10));
		CHECK_LT(glm::distance(Editor->View().Center(), vec3(0)), 1e-4f);
		CHECK_LT(glm::distance(Editor->View().Ahead(), vec3(0, 0, -1)), 1e-4f);
	};
	Run("Scene.New", R"({"Start": "Flat"})");
	check();
	CHECK_FALSE(Editor->IsModified());
	Run("Scene.New");
	CHECK_EQ(Tree(), "");
	CHECK_FALSE(Editor->View().IsOrthographic);

	const auto create = [&](const char* folder)
	{ return WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / folder)}, {"Scene", "Flat"}})); };
	Run("Project.Create", create("Flat"));
	check();
	CHECK_EQ(Editor->Project()->StartScene, "Scenes/Main.scene");
	CHECK_EQ(Editor->ScenePath().filename(), "Main.scene");
	CHECK_FALSE(Editor->IsProjectModified());
	std::filesystem::remove(Folder / "Flat" / s_ProjectFileName);
	CHECK(FailureOf("Project.Create", create("Flat")).find("is there already") != std::string::npos);
	CHECK_FALSE(std::filesystem::exists(Folder / "Flat" / s_ProjectFileName));
}

TEST_SUITE_END();
