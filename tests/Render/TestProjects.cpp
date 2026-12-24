// What the projects in tests/Projects look like while they are played.
#include "Editor/ProjectFixture.h"
#include "Engine/Core/Base64.h"
#include "Engine/Core/Image.h"
#include "Render/ReferenceImage.h"

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("Projects");

namespace
{

Image PictureOf(ProjectFixture& stage)
{
	const Json answer = stage.Run("Render.Screenshot", R"({"Width": 640, "Height": 360})");
	const Result<Image> image = DecodePng(*DecodeBase64(answer.Find("Picture")->Find("Data")->AsString()));
	REQUIRE(image.IsOk());
	return *image;
}

} // namespace

TEST_CASE("A game of scripts alone")
{
	ProjectFixture stage("Lanterns");
	stage.Start();
	stage.Step(200);
	stage.Hold({"D", "S"});
	stage.Step(30);
	CHECK_EQ(Tests::CheckAgainstReference("ProjectLanterns", PictureOf(stage)), "");
}

TEST_CASE("A room with everything there is")
{
	ProjectFixture stage("Features");
	stage.Start();
	stage.Step(50);
	stage.ExpectNoProblems();
	CHECK_EQ(Tests::CheckAgainstReference("ProjectFeatures", PictureOf(stage)), "");
}

TEST_SUITE_END();
