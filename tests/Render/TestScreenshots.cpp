#include "Editor/Automation/McpServer.h"
#include "Editor/SessionFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Base64.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Image.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <format>

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("Screenshots");

TEST_CASE_FIXTURE(SessionFixture, "An agent sees the scene, from a camera, from any place and while it plays")
{
	McpServer mcp([&](std::string_view command, const Json& arguments) { return Editor->Run(command, arguments); });
	const auto take = [&](const std::string& arguments)
	{
		const Json answer = *ReadJson(
			mcp.Answer(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"Render_Screenshot",)"
					   R"("arguments":)" +
					   arguments + "}}"));
		const Json& content = *answer.Find("result")->Find("content");
		REQUIRE_EQ(content.AsArray().size(), 2);
		CHECK_EQ(content.AsArray()[0].Find("type")->AsString(), "image");
		CHECK_EQ(content.AsArray()[0].Find("mimeType")->AsString(), "image/png");
		CHECK(content.AsArray()[1].Find("text")->AsString().find("\"MeshParts\"") != std::string::npos);
		const Result<Image> image = DecodePng(*DecodeBase64(content.AsArray()[0].Find("data")->AsString()));
		REQUIRE(image.IsOk());
		return *image;
	};
	const auto redAt = [](const Image& image, uint32_t x)
	{
		const uint8_t* pixel = image.At(x, image.Height / 2);
		return pixel[0] > 100 && pixel[1] < 80;
	};
	Tests::TemporaryFolder folder;
	Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder / "Game")}})));
	const std::string red =
		Run("Asset.Create", R"({"Path": "Red.material", "Values": {"Color": [1, 0, 0, 1], "IsUnlit": true}})")
			.Find("Asset")
			->AsString();
	const std::string cube = Run("Entity.Create",
		With(R"({"Name": "Cube", "Components": {"Transform": {}, "MeshRenderer": {"Mesh": $1, "Materials": [$2]}}})",
			{BuiltInMesh("Cube").ToText(), red}))
								 .Find("Entity")
								 ->AsString();

	const Image whole = take(R"({"Width": 64, "Height": 48})"); // There is no camera, so all of it.
	CHECK_EQ(whole.Width, 64);
	CHECK(redAt(whole, 32));
	CHECK_FALSE(redAt(whole, 1));
	CHECK(redAt(take(R"({"From": [0, 5, 0], "At": [0, 0, 0], "Width": 64, "Height": 64})"), 32));
	// As the user sees it in the editor, and what is at a pixel of that.
	Run("View.Set", R"({"From": [4, 3, 5], "At": [1, 0, 0]})");
	const Image ofView = take(R"({"OfView": true, "Width": 64, "Height": 64})");
	// The view keeps its direction as two angles, which rounds a few pixels to the next shade.
	const Image same = take(R"({"From": [4, 3, 5], "At": [1, 0, 0], "Width": 64, "Height": 64})");
	CHECK_LE(Compare(ofView, same, 0).Greatest, 1);
	int onCube = 0, onEdge = 0;
	for (uint32_t x = 0; x < 64; x++)
	{
		INFO(x);
		const std::string at = R"({"Width": 64, "Height": 64, "At": [)" + std::to_string(x) + ".5, 32.5]}";
		const bool isPicked = !Run("View.Pick", at).Find("Entity")->IsNull();
		const uint8_t* pixel = ofView.At(x, 32);
		if (pixel[0] > 230 && pixel[1] < 60)
		{
			CHECK(isPicked);
			onCube++;
		}
		else if (pixel[1] > 150)
			CHECK_FALSE(isPicked);
		else // Smoothed: a mixture of the cube and what is behind it.
			onEdge++;
	}
	CHECK_GE(onCube, 8);
	CHECK_LE(onEdge, 2);
	CHECK_EQ(FailureOf("Render.Screenshot", With(R"({"OfView": true, "Camera": $1})", {cube})),
		"only one of these can be given: a Camera, OfView, or From and At");
	const std::string camera =
		Run("Entity.Create", R"({"Name": "Eye", "Components": {"Transform": {"Position": [0, 0, 5]}, "Camera": {}}})")
			.Find("Entity")
			->AsString();
	CHECK(redAt(take(R"({"Width": 64, "Height": 64})"), 32));
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Position.x": 9}})", {camera}));
	CHECK_FALSE(redAt(take(With(R"({"Camera": $1, "Width": 64, "Height": 64})", {camera})), 32));

	// Of the game, not of the scene that waits.
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Position.x": 0}})", {camera}));
	Run("Project.Set",
		R"({"Values": {"Input.Actions": [{"Name": "Move", "Kind": "Vector", "Bindings": [{"Control": "D"}]}]}})");
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Press", R"({"Controls": [{"Control": "D"}]})");
	Run("Play.Step", R"({"Frames": 60})");
	CHECK(redAt(take(R"({"From": [3, 0, 5], "At": [3, 0, 0], "Width": 64, "Height": 64})"), 32));
	Run("Play.Stop");
	CHECK_FALSE(redAt(take(R"({"From": [3, 0, 5], "At": [3, 0, 0], "Width": 64, "Height": 64})"), 32));

	// To a file.
	CHECK_EQ(Run("Render.Screenshot", R"({"Path": ".Pictures/Red.png", "Width": 32, "Height": 16})")
				 .Find("Path")
				 ->AsString(),
		".Pictures/Red.png");
	CHECK_EQ(LoadPng(folder / "Game/.Pictures/Red.png")->Width, 32);
	CHECK(FailureOf("Render.Screenshot", R"({"Path": ".Pictures/Red.png"})").find("is there already") !=
		  std::string::npos);
	CHECK(FailureOf("Render.Screenshot", R"({"Path": "Red.jpg"})").find("has to end in .png") != std::string::npos);
	CHECK_EQ(FailureOf("Render.Screenshot", With(R"({"Camera": $1})", {cube})), "\"Cube\" has no Camera");
	CHECK(FailureOf("Render.Screenshot", R"({"Width": -1})").starts_with("Render.Screenshot.Width has to be"));
}

TEST_CASE_FIXTURE(SessionFixture, "A flat scene without a camera is seen from straight before it")
{
	Tests::TemporaryFolder folder;
	Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder / "Game")}})));
	const std::string wide = Run("Entity.Create",
		R"({"Name": "Wide", "Components": {"Transform": {"Position": [30, 7, 0]}, "SpriteRenderer": {"Size": [8, 4], "Color": [1, 0, 0, 1]}}})")
								 .Find("Entity")
								 ->AsString();
	const auto take = [&](const char* name)
	{
		Run("Render.Screenshot",
			WriteJson(Json::MakeObject({{"Path", std::string(name)}, {"Width", 210}, {"Height", 105}})));
		const Result<Image> picture = LoadPng(folder / "Game" / name);
		REQUIRE(picture.IsOk());
		return *picture;
	};
	const auto countRed = [](const Image& picture)
	{
		int count = 0;
		for (uint32_t y = 0; y < picture.Height; y++)
			for (uint32_t x = 0; x < picture.Width; x++)
				count += picture.At(x, y)[0] > 128 && picture.At(x, y)[1] < 80;
		return count;
	};
	// With a border of a twentieth: 200 x 100 of 210 x 105 pixels.
	CHECK_EQ(countRed(take("Before.png")), doctest::Approx(200 * 100).epsilon(0.02));

	// One that lies on the ground could not be seen from there.
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Rotation": [-90, 0, 0]}})", {wide}));
	CHECK_GT(countRed(take("Lying.png")), 1000);
}

TEST_CASE_FIXTURE(SessionFixture, "A screenshot shows characters as they will stand in a while, and changes nothing")
{
	Tests::TemporaryFolder folder;
	Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder / "Game")}})));
	const std::string source = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin/Mannequin.glb");
	const std::string model = Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})))
								  .Find("Assets")
								  ->AsArray()[0]
								  .Find("Asset")
								  ->AsString();
	const std::string figure = Run("Model.Place", With(R"({"Model": $1})", {model})).Find("Entity")->AsString();
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Playing": "Walk"}})", {figure}));
	const std::string before = Text();
	const auto take = [&](const char* seconds)
	{
		const Json answer = Run("Render.Screenshot",
			std::format(
				R"({{"From": [2, 1, 2], "At": [0, 1, 0], "Width": 200, "Height": 200, "Seconds": {}}})", seconds));
		return answer.Find("Picture")->Find("Data")->AsString();
	};
	const std::string now = take("0");
	CHECK_NE(take("0.25"), now);
	CHECK_EQ(take("0"), now);
	CHECK_EQ(Text(), before);
}

TEST_SUITE_END();
