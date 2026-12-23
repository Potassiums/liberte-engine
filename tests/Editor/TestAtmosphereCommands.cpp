#include "Editor/SessionFixture.h"
#include "Engine/Core/File.h"
#include "Engine/Sky/Atmosphere.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct SkyFixture : SessionFixture
{
	SkyFixture()
	{
		Editor = std::make_unique<Session>(Components, MakeEngineSystems());
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
		Sky = Create("Sky");
		Run("Component.Add", With(R"({"Entities": [$1], "Component": "Atmosphere"})", {Sky}));
	}
	Json Read() { return Run("Atmosphere.Read", With(R"({"Entity": $1})", {Sky})); }
	Json SetSun(const std::string& more) { return Run("Atmosphere.SetSun", Sun(more)); }
	std::string Sun(const std::string& more) const { return With("{\"Entity\": $1, " + more + "}", {Sky}); }
	void Set(const std::string& values)
	{
		Run("Component.Set", With(R"({"Entities": [$1], "Component": "Atmosphere", "Values": )" + values + "}", {Sky}));
	}

	Tests::TemporaryFolder Folder;
	std::string Sky;
};

float HeightOf(const Json& read, const char* what)
{
	return static_cast<float>(read.Find(what)->Find("Height")->AsReal());
}

} // namespace

TEST_SUITE_BEGIN("AtmosphereCommands");

TEST_CASE_FIXTURE(SkyFixture, "The sun is placed by its height, and where one wants to see it")
{
	const std::string before = Text();
	const double evening = SetSun("\"Height\": 4").Find("Time")->AsReal();
	CHECK_GT(evening, 19);
	Json read = Read();
	CHECK_EQ(HeightOf(read, "Sun"), doctest::Approx(4).epsilon(0.01));
	CHECK_EQ(read.Find("Light")->Find("From")->AsString(), "Sun");
	CHECK_GT(read.Find("Sunset")->AsReal(), evening);
	CHECK_LT(read.Find("Sunrise")->AsReal(), 5);
	CHECK_EQ(read.Find("Noon")->AsReal(), doctest::Approx(12.03).epsilon(0.001)); // A sundial is late in June.
	CHECK_LT(SetSun(R"("Height": 4, "IsAfternoon": false)").Find("Time")->AsReal(), 6);
	Run("Edit.Undo");
	CHECK_EQ(Get<Atmosphere>(Sky).Time, doctest::Approx(evening));

	// Ahead, to the left, and behind.
	const auto toward = [&](const std::string& turn)
	{
		SetSun(R"("Height": 4, "TurnsNorth": true, "Turn": )" + turn);
		return *FromJson<vec3>(*Read().Find("Sun")->Find("Direction"), "Direction");
	};
	CHECK_LT(glm::distance(toward("0"), vec3(0, 0.0698f, -0.9976f)), 0.001f);
	CHECK_LT(glm::distance(toward("90"), vec3(-0.9976f, 0.0698f, 0)), 0.001f);
	CHECK_LT(glm::distance(toward("-180"), vec3(0, 0.0698f, 0.9976f)), 0.001f);
	CHECK_LE(std::abs(Get<Atmosphere>(Sky).North), 180);
	for (int i = 0; i < 4; i++)
		Run("Edit.Undo");
	CHECK_EQ(Text(), before);
}

TEST_CASE_FIXTURE(SkyFixture, "Where the sun never stands is explained, and so are days without a sunset")
{
	CHECK_NE(
		FailureOf("Atmosphere.SetSun", Sun("\"Height\": 80"))
			.find("the sun does not stand 80 degrees high at a latitude of 45 on 2026-06-21: it goes from -21.6 to "
				  "68.4 degrees there"),
		std::string::npos);
	Set(R"({"Latitude": 75, "Time": 0})");
	const Json read = Read();
	CHECK(read.Find("Sunrise")->IsNull());
	CHECK(read.Find("Sunset")->IsNull());
	CHECK_GT(HeightOf(read, "Sun"), 5); // At midnight.
	Set(R"({"Month": 12, "Time": 12})");
	CHECK(Read().Find("Sunset")->IsNull());
	CHECK_LT(HeightOf(Read(), "Sun"), -5); // At noon.

	const std::string other = Create("Other");
	CHECK_NE(FailureOf("Atmosphere.Read", With(R"({"Entity": $1})", {other})).find("\"Other\" has no Atmosphere"),
		std::string::npos);
	CHECK_NE(FailureOf("Atmosphere.SetSun", With(R"({"Entity": $1, "Height": 1})", {other}))
				 .find("\"Other\" has no Atmosphere"),
		std::string::npos);
	CHECK_NE(FailureOf("Component.Set",
				 With(R"({"Entities": [$1], "Component": "Atmosphere", "Values": {"Month": 2, "Day": 30}})", {Sky}))
				 .find("Day must be from 1 to 28 in month 2 of 2026"),
		std::string::npos);
}

TEST_CASE_FIXTURE(SkyFixture, "An atmosphere is saved with its scene, and its clock runs only in the game")
{
	Set(R"({"Time": 23.5, "Speed": 60, "Haze": 3, "Month": 12, "Day": 31})");
	const std::string saved = Text();
	Run("Scene.Save", R"({"Path": "Scenes/Night.scene"})");
	Run("Scene.New");
	Run("Scene.Open", R"({"Path": "Scenes/Night.scene"})");
	CHECK_EQ(Text(), saved);

	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 60})"); // A second: an hour of the day.
	const Json played = Read();
	CHECK_EQ(played.Find("Time")->AsReal(), doctest::Approx(0.5).epsilon(0.001));
	const Json entity = Run("Entity.Read", With(R"({"Entities": [$1]})", {Sky}));
	CHECK_NE(WriteJson(entity, JsonStyle::Compact).find("\"Year\":2027"), std::string::npos);
	Run("Play.Stop");
	CHECK_EQ(Text(), saved);
}

TEST_SUITE_END();
