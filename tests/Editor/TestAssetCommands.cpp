#include "Editor/SessionFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Material.h"
#include "Engine/Core/File.h"
#include "Engine/Render/Components.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct AssetFixture : SessionFixture
{
	AssetFixture()
		: Game(std::filesystem::weakly_canonical(Temporary / "Game")),
		  Source(std::filesystem::weakly_canonical(Temporary / "Downloads"))
	{
		std::filesystem::create_directories(Source);
		std::filesystem::copy(PathFromUtf8(TESTS_FOLDER) / "Assets/Showcase", Source / "Showcase",
			std::filesystem::copy_options::recursive);
		REQUIRE(SavePng(Source / "Red.png", Image(2, 1)).IsOk());
		Run("Project.Create", Text({{"Folder", PathToUtf8(Game)}}));
	}
	static std::string Text(std::initializer_list<std::pair<const char*, Json>> members)
	{
		Json out = Json::MakeObject();
		for (const auto& [name, value] : members)
			out.Set(name, value);
		return WriteJson(out);
	}
	using SessionFixture::Text;
	std::string ImportArguments(std::string_view file, std::string_view folder = "", bool overwrite = false) const
	{
		return Text({{"Files", Json::MakeArray({PathToUtf8(Source / PathFromUtf8(file))})}, {"Folder", folder},
			{"Overwrite", overwrite}});
	}
	// The id of the first asset an answer names.
	static std::string First(const Json& answer)
	{
		return answer.Find("Assets")->AsArray().at(0).Find("Asset")->AsString();
	}
	std::string Listed(std::string_view arguments) { return First(Run("Asset.List", arguments)); }
	Json Values(const std::string& id)
	{
		return *Run("Asset.Read", With(R"({"Assets": [$1]})", {id})).Find("Assets")->AsArray()[0].Find("Values");
	}

	Tests::TemporaryFolder Temporary;
	std::filesystem::path Game, Source;
};

} // namespace

TEST_SUITE_BEGIN("AssetCommands");

TEST_CASE_FIXTURE(AssetFixture, "A model is imported with the files it needs, and placed as one step")
{
	const Json imported = Run("Asset.Import", ImportArguments("Showcase/Showcase.gltf", "Models/Showcase"));
	CHECK(imported.Find("Problems")->AsArray().empty());
	const Json& model = imported.Find("Assets")->AsArray()[0];
	CHECK_EQ(model.Find("Path")->AsString(), "Models/Showcase/Showcase.gltf");
	CHECK_GT(model.Find("Parts")->AsArray().size(), 20);
	CHECK(std::filesystem::exists(Game / "Models/Showcase/Showcase.bin"));
	CHECK(std::filesystem::exists(Game / "Models/Showcase/TileColor.png"));
	const std::string id = First(imported);

	const Json read = Run("Asset.Read", With(R"({"Assets": [$1]})", {id}));
	const Json& facts = *read.Find("Assets")->AsArray()[0].Find("Facts");
	const Json placed = Run("Model.Place", With(R"({"Model": $1, "Name": "Hall", "Position": [0, 2, 0]})", {id}));
	const std::string hall = placed.Find("Entity")->AsString();
	CHECK_EQ(facts.Find("Entities")->AsInteger(), Editor->Scene().Count());
	CHECK_LT(
		facts.Find("Box")->Find("Min")->AsArray()[0].AsReal(), facts.Find("Box")->Find("Max")->AsArray()[0].AsReal());
	CHECK_EQ(Get<Transform>(hall).Position, vec3(0, 2, 0));
	CHECK_EQ(Editor->Scene().ChildrenOf(Entity::None).size(), 1);
	CHECK_GT(Run("Entity.Find", R"({"Components": ["SpotLight"]})").Find("Count")->AsInteger(), 0);
	CHECK_GT(Run("Entity.Find", R"({"Components": ["MeshRenderer"]})").Find("Count")->AsInteger(), 10);
	Run("Edit.Undo");
	CHECK_EQ(Editor->Scene().Count(), 0);
	Run("Edit.Redo");

	// The same again changes nothing; another file of the same name needs a yes.
	CHECK_EQ(First(Run("Asset.Import", ImportArguments("Showcase/Showcase.gltf", "Models/Showcase"))), id);
	REQUIRE(WriteTextFile(Source / "Showcase/Showcase.bin", "other").IsOk());
	CHECK_EQ(FailureOf("Asset.Import", ImportArguments("Showcase/Showcase.gltf", "Models/Showcase")),
		"Models/Showcase/Showcase.bin: is there already and is another file. Overwrite: true replaces it");
	CHECK_EQ(std::filesystem::file_size(Game / "Models/Showcase/Showcase.bin") > 100, true);
}

TEST_CASE_FIXTURE(AssetFixture, "What cannot be imported is explained, and nothing is copied")
{
	CHECK_EQ(FailureOf("Asset.Import", R"({"Files": ["C:/no/such.png"]})"), "C:/no/such.png: there is no such file");
	REQUIRE(WriteTextFile(Source / "Notes.txt", "hello").IsOk());
	CHECK(FailureOf("Asset.Import", ImportArguments("Notes.txt")).find("it has to end in .gltf, .glb") !=
		  std::string::npos);
	CHECK(FailureOf("Asset.Import", ImportArguments("Red.png", "../Elsewhere")) != "no error");
	CHECK(
		FailureOf("Asset.Import", ImportArguments("Red.png", ".Hidden")).find("begin with a dot") != std::string::npos);
	CHECK_FALSE(std::filesystem::exists(Game / ".Hidden"));
	Run("Asset.Import", ImportArguments("Red.png"));
	CHECK(FailureOf("Asset.Import", Text({{"Files", Json::MakeArray({PathToUtf8(Game / "Red.png")})}}))
			  .find("is in the project already") != std::string::npos);

	// One that lacks a picture comes nevertheless, and one that is broken as well: both are told.
	std::filesystem::remove(Source / "Showcase/TileColor.png");
	const Json imported = Run("Asset.Import", ImportArguments("Showcase/Showcase.gltf", "A"));
	CHECK(imported.Find("Problems")->AsArray()[0].Find("Message")->AsString().find("needs TileColor.png") !=
		  std::string::npos);
	REQUIRE(WriteTextFile(Source / "Broken.glb", "{").IsOk());
	CHECK(FailureOf("Asset.Import", ImportArguments("Broken.glb", "B")) != "no error");
	CHECK_FALSE(std::filesystem::exists(Game / "B"));
	SessionFixture withoutProject;
	CHECK(withoutProject.FailureOf("Asset.Import", ImportArguments("Red.png")).starts_with("no project is open"));
}

TEST_CASE_FIXTURE(AssetFixture, "A material is made, changed, undone and moved")
{
	const std::string picture = First(Run("Asset.Import", ImportArguments("Red.png", "Pictures")));
	const std::string material = Run("Asset.Create",
		With(R"({"Path": "Materials/Wall.material", "Values": {"ColorTexture": $1, "Roughness": 0.9}})", {picture}))
									 .Find("Asset")
									 ->AsString();
	const std::filesystem::path file = Game / "Materials/Wall.material";
	CHECK_EQ(LoadMaterialFile(file)->Roughness, 0.9f);

	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Color": [1, 0, 0, 1], "Tiling.x": 2}})", {material}));
	CHECK_EQ(LoadMaterialFile(file)->Tiling, vec2(2, 1));
	CHECK_FALSE(Editor->IsModified()); // The scene has nothing to do with it.
	Run("Edit.Undo");
	CHECK_EQ(LoadMaterialFile(file)->Tiling, vec2(1, 1));
	Run("Edit.Redo");
	CHECK_EQ(Values(material).Find("Color")->AsArray()[1].AsReal(), 0);

	// A copy, with something else about it.
	const std::string copy = Run("Asset.Create",
		With(R"({"Path": "Materials/Shiny.material", "From": $1, "Values": {"Roughness": 0}})", {material}))
								 .Find("Asset")
								 ->AsString();
	CHECK_EQ(Values(copy).Find("ColorTexture")->AsString(), picture);

	Run("Entity.Create", With(R"({"Name": "Box", "Components": {"MeshRenderer": {"Mesh": $1, "Materials": [$2]}}})",
							 {BuiltInMesh("Cube").ToText(), material}));
	Run("Asset.Move", With(R"({"Asset": $1, "Path": "Stone/Old wall.material"})", {material}));
	CHECK_FALSE(std::filesystem::exists(file));
	CHECK_EQ(Listed(R"({"Path": "Stone/*"})"), material);
	CHECK(FailureOf("Asset.Move", With(R"({"Asset": $1, "Path": "Materials/Shiny.material"})", {material}))
			  .find("is there already") != std::string::npos);
	CHECK(FailureOf("Asset.Move", With(R"({"Asset": $1, "Path": "Wall.png"})", {material})).find(".material") !=
		  std::string::npos);
	CHECK(FailureOf("Asset.Create", R"({"Path": "Stone/Old wall.material"})").find("is there already") !=
		  std::string::npos);
	CHECK(FailureOf("Asset.Create", R"({"Path": "Wall.png"})").find("has to end in .material") != std::string::npos);
	CHECK(FailureOf("Asset.Create", R"({"Path": "New.material", "Values": {"Ruoghness": 1}})").find("Roughness") !=
		  std::string::npos);
	CHECK_FALSE(std::filesystem::exists(Game / "New.material"));
}

TEST_CASE_FIXTURE(AssetFixture, "How a picture is imported can be set, and what is part of a model cannot")
{
	const std::string picture = First(Run("Asset.Import", ImportArguments("Red.png")));
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Filter": "Pixelated"}})", {picture}));
	CHECK_EQ(Values(picture).Find("Filter")->AsString(), "Pixelated");
	CHECK(FailureOf("Asset.Set", With(R"({"Asset": $1, "Values": {"Filter": "Blurry"}})", {picture})).find("Smooth") !=
		  std::string::npos);
	const std::string model = First(Run("Asset.Import", ImportArguments("Showcase/Showcase.gltf", "Showcase")));
	const std::string part = Listed(R"({"Kind": "Material", "Path": "Showcase/*"})");
	CHECK(Values(part).Find("Roughness"));
	CHECK(FailureOf("Asset.Set", With(R"({"Asset": $1, "Values": {"Roughness": 1}})", {part}))
			  .find("is a part of Showcase/Showcase.gltf") != std::string::npos);
	CHECK(FailureOf("Asset.Set", With(R"({"Asset": $1, "Values": {}})", {model})).find("nothing can be set") !=
		  std::string::npos);
	CHECK(FailureOf("Asset.Move", With(R"({"Asset": $1, "Path": "Other/Showcase.gltf"})", {model}))
			  .find("cannot go to another folder alone") != std::string::npos);
	Run("Asset.Move", With(R"({"Asset": $1, "Path": "Showcase/Hall.gltf"})", {model}));
	CHECK(FailureOf("Asset.List", R"({"Kind": "Smell"})").find("There are") != std::string::npos);
}

TEST_CASE_FIXTURE(AssetFixture, "Components name only assets that are there, unless one went missing")
{
	const std::string picture = First(Run("Asset.Import", ImportArguments("Red.png")));
	const std::string sky =
		Run("Entity.Create", With(R"({"Name": "Sky", "Components": {"Sky": {"Texture": $1}}})", {picture}))
			.Find("Entity")
			->AsString();
	CHECK_EQ(FailureOf("Component.Set",
				 With(R"({"Entities": [$1], "Component": "Sky", "Values": {"Texture": "00000000000000aa"}})", {sky})),
		"Sky.Texture: there is no asset 00000000000000aa (one of the kind Texture is needed here)");
	CHECK(FailureOf("Entity.Create", With(R"({"Components": {"MeshRenderer": {"Mesh": $1}}})", {picture}))
			  .find("is of the kind Texture, but one of the kind Mesh is needed here") != std::string::npos);
	Run("Scene.Save", R"({"Path": "Main.scene"})");

	std::filesystem::remove(Game / "Red.png");
	CHECK_EQ(Run("Asset.Refresh").Find("Problems")->AsArray().size(), 1);
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Sky", "Values": {"Intensity": 2}})", {sky}));
	const Json opened = Run("Scene.Open", R"({"Path": "Main.scene", "DiscardChanges": true})");
	REQUIRE_EQ(opened.Find("Problems")->AsArray().size(), 1);
	CHECK(opened.Find("Problems")->AsArray()[0].Find("Message")->AsString().find("missing: Red.png") !=
		  std::string::npos);
}

TEST_CASE_FIXTURE(AssetFixture, "Undoing leaves alone what another program wrote since")
{
	const std::string material = Run("Asset.Create", R"({"Path": "A.material"})").Find("Asset")->AsString();
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Roughness": 0.25}})", {material}));
	REQUIRE(SaveMaterialFile(Game / "A.material", {.Roughness = 0.75f}).IsOk());
	Run("Asset.Refresh");
	Run("Edit.Undo");
	CHECK_EQ(LoadMaterialFile(Game / "A.material")->Roughness, 0.75f);

	// A group that is cancelled takes its files back as well.
	Run("Edit.BeginGroup", R"({"Label": "Try"})");
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Metalness": 1}})", {material}));
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Metalness": 0.5}})", {material}));
	Run("Edit.CancelGroup");
	CHECK_EQ(LoadMaterialFile(Game / "A.material")->Metalness, 0);
}

TEST_SUITE_END();
