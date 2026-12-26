// What agents and people ask for: which sounds there are, and what a scene sounds like. All of it without a device.
#include "Editor/CountedAssets.h"
#include "Editor/SessionFixture.h"
#include "Editor/View/HelperLines.h"
#include "Editor/WindowFixture.h"
#include "Engine/Audio/AudioComponents.h"
#include "Engine/Render/Components.h"
#include "Unit/SoundMaker.h"

#include <algorithm>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

// The sounds of the tests below, in the folder of a project.
void WriteSounds(const std::filesystem::path& folder)
{
	const auto write = [&](const char* name, const std::vector<std::byte>& bytes)
	{ REQUIRE(WriteFile(folder / name, bytes).IsOk()); };
	write("Hum.wav", Tests::MakeWav(Tests::Tone(200, 48000)));                             // 1 s, as loud as -9 dB.
	write("Step.wav", Tests::MakeWav(Tests::Tone(400, 4800)));                             // 0.1 s.
	write("Music.wav", Tests::MakeWav(Tests::Tone(100, 2 * 48000 * 20, 0.2f), 2));         // 20 s: streamed.
	write("Broken.wav", {std::byte('R'), std::byte('I'), std::byte('F'), std::byte('F')}); // No sound at all.
}

struct SoundFixture : SessionFixture
{
	SoundFixture()
		: SessionFixture(MakeEngineSystems())
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Temporary / "Game")}})));
		WriteSounds(Temporary / "Game");
		Run("Asset.Refresh");
	}
	std::string IdOf(std::string_view name) const
	{
		for (const AssetEntry* entry : Editor->Assets().All())
			if (entry->Kind == "Sound" && entry->Name == name)
				return entry->Id.ToText();
		FAIL("there is no such sound");
		return {};
	}
	std::string Put(const char* name, const char* components, const std::vector<std::string>& sounds = {})
	{
		std::vector<std::string> ids;
		for (const std::string& sound : sounds)
			ids.push_back(IdOf(sound));
		return Run(
			"Entity.Create", With(std::string(R"({"Name": ")") + name + R"(", "Components": )" + components + "}", ids))
			.Find("Entity")
			->AsString();
	}
	static double Number(const Json& from, std::string_view name)
	{
		const Json* found = from.Find(name);
		REQUIRE(found);
		return found->AsReal();
	}
	static bool Warns(const Json& check, std::string_view words)
	{
		return std::ranges::any_of(check.Find("Warnings")->AsArray(),
			[&](const Json& warning) { return warning.AsString().find(words) != std::string::npos; });
	}

	Tests::TemporaryFolder Temporary;
};

} // namespace

TEST_SUITE_BEGIN("SoundCommands");

TEST_CASE_FIXTURE(SoundFixture, "What a sound file has in it is told without listening")
{
	const Json listed = Run("Asset.List", R"({"Kind": "Sound"})");
	CHECK_EQ(listed.Find("Assets")->AsArray().size(), 4);

	const Json read = Run("Asset.Read", With(R"({"Assets": [$1, $2]})", {IdOf("Hum"), IdOf("Music")}));
	const std::string text = WriteJson(read);
	CHECK(text.find("\"Rate\": 48000") != std::string::npos);
	CHECK(text.find("\"IsStreamed\": true") != std::string::npos);
	CHECK(text.find("\"Peak\": -6") != std::string::npos);
	CHECK(text.find("\"Loudness\": -9") != std::string::npos);

	const std::string id = IdOf("Broken");
	CHECK_NE(FailureOf("Sound.Play", With(R"({"Sound": $1})", {id})), "no error");
}

TEST_CASE_FIXTURE(SoundFixture, "A scene is checked for what it would sound like, and nothing of it changes")
{
	Put("Camera", R"({"Transform": {}, "Camera": {}})");
	Put("Fan", R"({"Transform": {"Position": [5, 0, 0]}, "SoundSource": {"Sound": $1, "Loops": true}})", {"Hum"});
	Put("Radio", R"({"SoundSource": {"Sound": $1, "Loops": true, "IsInSpace": false, "Group": "Music"}})", {"Music"});
	Put("Drop", R"({"Transform": {"Position": [0, 0, -2]}, "SoundSource": {"Sound": $1}})", {"Step"});
	const std::string before = Text();
	const uint64_t state = Editor->GetHistory().State();

	const Json check = Run("Sound.Check", R"({"Seconds": 2, "Window": 0.5})");
	CHECK_EQ(Text(), before);
	CHECK_EQ(Editor->GetHistory().State(), state);
	CHECK_EQ(Run("Play.Read").Find("State")->AsString(), "Stopped");

	CHECK_EQ(Number(check, "Seconds"), 2);
	CHECK_EQ(check.Find("Listener")->Find("Name")->AsString(), "Camera");
	CHECK_FALSE(check.Find("IsFlat")->AsBool());
	CHECK_EQ(check.Find("Count")->AsInteger(), 3);
	CHECK_EQ(check.Find("MostAtOnce")->AsInteger(), 3);
	const Json::Array& sounds = check.Find("Sounds")->AsArray();
	REQUIRE_EQ(sounds.size(), 3);
	const auto sound = [&](std::string_view entity) -> const Json&
	{
		return *std::ranges::find_if(
			sounds, [&](const Json& one) { return one.Find("EntityName")->AsString() == entity; });
	};
	CHECK(sound("Fan").Find("Ends")->IsNull());
	CHECK_EQ(Number(sound("Fan"), "Nearest"), 5);
	CHECK_EQ(sound("Radio").Find("Nearest"), nullptr);
	CHECK_EQ(sound("Radio").Find("Group")->AsString(), "Music");
	CHECK_EQ(Number(sound("Drop"), "Begins"), 0);
	CHECK_GT(Number(sound("Drop"), "Ends"), 0.08);
	CHECK_LT(Number(sound("Drop"), "Ends"), 0.15);

	// The fan is at the right, so that side is louder. The music is as loud on both, and its file says how loud.
	const Json::Array& levels = check.Find("Levels")->AsArray();
	REQUIRE_EQ(levels.size(), 4);
	CHECK_EQ(Number(levels[1], "At"), 0.5);
	CHECK_GT(Number(levels[1], "Right"), Number(levels[1], "Left") + 1);
	CHECK_EQ(Number(*levels[1].Find("Groups"), "Music"), doctest::Approx(-17).epsilon(0.01));
	CHECK_EQ(levels[1].Find("Groups")->Find("Voices"), nullptr);
	CHECK(check.Find("Warnings")->AsArray().empty());

	CHECK_EQ(WriteJson(Run("Sound.Check", R"({"Seconds": 2, "Window": 0.5})")), WriteJson(check)); // Always the same.
}

TEST_CASE_FIXTURE(SoundFixture, "A check can be longer than what a mixer remembers")
{
	Put("Radio", R"({"SoundSource": {"Sound": $1, "Loops": true, "IsInSpace": false}})", {"Hum"});
	for (const bool isPaused : {false, true})
	{
		if (isPaused)
			Put("Pause", R"({"Canvas": {"Purpose": "PauseMenu", "IsShown": true}})");
		const Json check = Run("Sound.Check", R"({"Seconds": 72, "Window": 1})");
		const Json::Array& levels = check.Find("Levels")->AsArray();
		REQUIRE_EQ(levels.size(), 72);
		for (size_t second = 0; second < levels.size(); ++second)
		{
			CHECK_EQ(Number(levels[second], "At"), second);
			CHECK_EQ(Number(levels[second], "Left"), doctest::Approx(-9).epsilon(0.02));
		}
	}
}

TEST_CASE_FIXTURE(
	SoundFixture, "Behind a Pause Menu, where the game stands still, sounds have their times all the same")
{
	Put("Pause", R"({"Canvas": {"Purpose": "PauseMenu", "IsShown": true}})");
	Put("Step", R"({"SoundSource": {"Sound": $1, "IsInSpace": false}})", {"Step"});
	const Json check = Run("Sound.Check", R"({"Seconds": 2, "Window": 0.5})");
	const Json::Array& sounds = check.Find("Sounds")->AsArray();
	REQUIRE_EQ(sounds.size(), 1);
	CHECK_EQ(Number(sounds[0], "Begins"), 0);
	CHECK_GT(Number(sounds[0], "Ends"), 0.08);
	CHECK_LT(Number(sounds[0], "Ends"), 0.15);
}

TEST_CASE_FIXTURE(SoundFixture, "The check says what is probably not as it was meant")
{
	CHECK(Warns(Run("Sound.Check", R"({"Seconds": 0.1})"), "Nothing was played"));

	Put("Far", R"({"Transform": {"Position": [0, 0, -50]}, "SoundSource": {"Sound": $1, "Loops": true}})", {"Hum"});
	Json check = Run("Sound.Check", R"({"Seconds": 0.1})");
	CHECK(Warns(check, "\"Far\" was never nearer than 50.0 m"));
	CHECK(Warns(check, "neither a SoundListener nor a Camera"));
	CHECK(check.Find("Listener")->IsNull());
	CHECK_EQ(Number(check, "Peak"), -100);

	Put("Ears", R"({"Transform": {}, "SoundListener": {}})");
	Put("More ears", R"({"Transform": {}, "SoundListener": {}})");
	Put("Mute", R"({"SoundSource": {}})");
	Put("Damaged", R"({"SoundSource": {"Sound": $1}})", {"Broken"});
	Put("Odd", R"({"SoundSource": {"Sound": $1, "Group": "Birds"}})", {"Step"});
	for (int i = 0; i < 8; i++)
		Put("Loud", R"({"SoundSource": {"Sound": $1, "IsInSpace": false, "Volume": 2}})", {"Hum"});
	Run("Project.Set", R"({"Values": {"Audio.MostSounds": 4}})");
	check = Run("Sound.Check", R"({"Seconds": 0.5})");
	CAPTURE(WriteJson(check));
	CHECK(Warns(check, "several SoundListeners"));
	CHECK(Warns(check, "\"Mute\" has a SoundSource without a Sound"));
	CHECK(Warns(check, "\"Damaged\" cannot be heard"));
	CHECK(Warns(check, "group \"Birds\""));
	CHECK(Warns(check, "too loud"));
	CHECK(Warns(check, "left out at times"));
	CHECK_LE(Number(check, "Peak"), 0);
}

TEST_CASE_FIXTURE(SoundFixture, "What a scene sounds like is saved as a file, if somebody asks for it")
{
	Put("Radio", R"({"SoundSource": {"Sound": $1, "IsInSpace": false}})", {"Music"});
	CHECK(FailureOf("Sound.Check", R"({"Path": "Heard.mp3"})").find(".wav") != std::string::npos);
	const Json check = Run("Sound.Check", R"({"Seconds": 1, "Path": "Heard.wav"})");
	CHECK_EQ(check.Find("Path")->AsString(), "Heard.wav");
	CHECK(FailureOf("Sound.Check", R"({"Path": "Heard.wav"})").find("Overwrite") != std::string::npos);
	Run("Sound.Check", R"({"Seconds": 1, "Path": "Heard.wav", "Overwrite": true})");

	// It begins where the game begins: the first quarter of a wave is there at once.
	Run("Asset.Refresh");
	const auto heard = Editor->Assets().Load<Sound>(*AssetId::Parse(IdOf("Heard")));
	REQUIRE(heard.IsOk());
	CHECK_EQ((*heard)->Frames, 48000);
	CHECK_EQ((*heard)->Channels, 2);
	const std::vector<float> left = Tests::Side((*heard)->Samples, 0);
	CHECK_EQ(left[0], doctest::Approx(0).epsilon(0.01));
	CHECK_EQ(Tests::Peak(left), doctest::Approx(0.2f).epsilon(0.01));
	CHECK_EQ(left[480 + 60], doctest::Approx(0.2f).epsilon(0.01));
}

TEST_CASE_FIXTURE(SoundFixture, "A running game says what is played and how loud, and its groups are changed")
{
	CHECK(FailureOf("Sound.Levels").find("Play.Start") != std::string::npos);
	CHECK(FailureOf("Sound.SetGroup", R"({"Group": "Music", "Volume": 0.5})").find("Play.Start") != std::string::npos);
	CHECK(Run("Sound.Read").Find("Playing")->IsNull());

	Put("Camera", R"({"Transform": {}, "Camera": {}})");
	const std::string fan =
		Put("Fan", R"({"Transform": {"Position": [0, 0, -1]}, "SoundSource": {"Sound": $1, "Loops": true}})", {"Hum"});
	Put("Far", R"({"Transform": {"Position": [0, 0, -99]}, "SoundSource": {"Sound": $1, "Loops": true}})", {"Hum"});
	Put("Radio", R"({"SoundSource": {"Sound": $1, "IsInSpace": false, "Group": "Music"}})", {"Music"});
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 60})");

	Json read = Run("Sound.Read");
	CAPTURE(WriteJson(read));
	const Json::Array& playing = read.Find("Playing")->AsArray();
	REQUIRE_EQ(playing.size(), 3);
	const auto sound = [&](std::string_view entity) -> const Json&
	{
		return *std::ranges::find_if(
			playing, [&](const Json& one) { return one.Find("EntityName")->AsString() == entity; });
	};
	CHECK_EQ(sound("Fan").Find("Entity")->AsString(), fan);
	CHECK_EQ(Number(sound("Fan"), "Volume"), 0);
	CHECK_EQ(Number(sound("Fan"), "Distance"), 1);
	CHECK_EQ(sound("Fan").Find("Unheard"), nullptr);
	CHECK_EQ(sound("Far").Find("Unheard")->AsString(), "TooSoft");
	CHECK_EQ(Number(sound("Radio"), "Seconds"), 1);
	CHECK_EQ(Number(sound("Radio"), "Length"), 20);
	const Json::Array& groups = read.Find("Groups")->AsArray();
	REQUIRE_EQ(groups.size(), 4);
	CHECK_EQ(groups[0].Find("Name")->AsString(), "Master");
	CHECK_EQ(Number(groups[1], "Level"), doctest::Approx(-17).epsilon(0.01));
	CHECK_FALSE(read.Find("Speakers")->Find("MayPlay")->AsBool());

	CHECK(FailureOf("Sound.SetGroup", R"({"Group": "Birds", "Volume": 0.5})").find("Master, Music, Effects, Voices") !=
		  std::string::npos);
	Run("Sound.SetGroup", R"({"Group": "Music", "Volume": 0, "FadeSeconds": 0.5})");
	Run("Play.Step", R"({"Frames": 60})");
	read = Run("Sound.Read");
	CHECK_EQ(Number(read.Find("Groups")->AsArray()[1], "Volume"), 0);
	CHECK_EQ(Number(read.Find("Groups")->AsArray()[1], "Level"), -100);
	const Json levels = Run("Sound.Levels", R"({"Seconds": 2, "Window": 0.25})");
	const Json::Array& lines = levels.Find("Levels")->AsArray();
	REQUIRE_EQ(lines.size(), 8);
	CHECK_EQ(Number(*lines[3].Find("Groups"), "Music"), doctest::Approx(-17).epsilon(0.01));
	CHECK_LT(Number(*lines[5].Find("Groups"), "Music"), -20); // On its way.
	CHECK_EQ(lines[7].Find("Groups")->Find("Music"), nullptr);
	Run("Play.Stop");
}

TEST_CASE_FIXTURE(SoundFixture, "Nothing is played aloud where nobody asked for it")
{
	const std::string arguments = With(R"({"Sound": $1, "How": {"Loops": true}})", {IdOf("Hum")});
	const std::string refused = FailureOf("Sound.Play", arguments);
	CHECK(refused.find("--sound") != std::string::npos);
	CHECK_FALSE(Editor->Sounds().IsAllowed());

	// A device that is only pretended: nothing comes out of it.
	Editor->Sounds().MayBeHeard(AudioDeviceKind::Pretended);
	Run("Sound.Play", arguments);
	Json read = Run("Sound.Read");
	CHECK_EQ(read.Find("Listening")->Find("Name")->AsString(), "Hum");
	CHECK_EQ(Number(*read.Find("Listening"), "Length"), 1);
	CHECK(read.Find("Speakers")->Find("MayPlay")->AsBool());
	Run("Sound.Play", With(R"({"Sound": $1})", {IdOf("Music")})); // In its place.
	CHECK_EQ(Run("Sound.Read").Find("Listening")->Find("Name")->AsString(), "Music");
	Run("Sound.Stop");
	CHECK(Run("Sound.Read").Find("Listening")->IsNull());
	Run("Sound.Stop"); // Also when there is nothing to stop.
}

TEST_CASE_FIXTURE(SoundFixture, "The picture of a source shows its distances")
{
	const auto reachOf = [&](const std::string& id)
	{
		std::vector<RenderLine> lines;
		AppendHelperLines(Editor->Scene(), Find(id), Editor->Animations(), 1, lines);
		float nearest = 1000, farthest = 0;
		for (const RenderLine& line : lines)
		{
			nearest = std::min(nearest, glm::length(line.From - vec3(1, 2, 3)));
			farthest = std::max(farthest, glm::length(line.From - vec3(1, 2, 3)));
		}
		return lines.empty() ? vec2(0) : vec2(nearest, farthest);
	};
	const vec2 reach = reachOf(Put(
		"Fan", R"({"Transform": {"Position": [1, 2, 3], "Scale": [4, 4, 4]}, "SoundSource": {"Near": 2, "Far": 9}})"));
	CHECK_EQ(reach.x, doctest::Approx(2));
	CHECK_EQ(reach.y, doctest::Approx(9));
	CHECK_EQ(reachOf(Put("Radio", R"({"Transform": {}, "SoundSource": {"IsInSpace": false}})")), vec2(0));
}

// --- in the window ---

namespace
{

struct SoundWindow : WindowFixture
{
	SoundWindow()
	{
		MakeProject();
		WriteSounds(Folder / "Courtyard");
		Run("Asset.Refresh");
		Editor->Sounds().MayBeHeard(AudioDeviceKind::Pretended);
		Rest();
	}
	std::string Heard()
	{
		const Json read = Run("Sound.Read");
		const Json& listening = *read.Find("Listening");
		return listening.IsNull() ? "" : listening.Find("Name")->AsString();
	}
};

} // namespace

TEST_CASE_FIXTURE(SoundWindow, "A sound is listened to from the Content Browser and from Details")
{
	Click("Content Browser/Music");
	Rest();
	CHECK_EQ(Heard(), ""); // Only selected.
	Click("Details/Listen");
	CHECK_EQ(Heard(), "Music");
	Rest();
	Click("Details/Stop");
	CHECK_EQ(Heard(), "");
	const ImRect line = Item("Details/line").Place;
	ClickAt({line.Min.x + line.GetWidth() * 0.5f, line.GetCenter().y});
	const std::optional<SoundDesk::Listening> now = Editor->Sounds().NowListening();
	REQUIRE(now);
	CHECK_GE(now->Seconds, 9.8f);
	CHECK_LT(now->Seconds, 15.0f);

	DoubleClick("Content Browser/Hum");
	CHECK_EQ(Heard(), "Hum");
	Rest();
	Click("Content Browser/Hum", 1);
	Rest();
	CHECK(Editor->GetHistory().Steps().empty()); // Listening changes nothing.
}

TEST_CASE_FIXTURE(SoundWindow, "Sounds are put into the scene from the menu and as files")
{
	const auto put = [&](const char* name)
	{
		for (const AssetEntry* entry : Editor->Assets().All())
			if (entry->Kind == "Sound" && entry->Name == name)
				Shared().AssetToPlace = entry->Id;
		Rest();
		const World::OutlineEntry last = Editor->Scene().Outline().back();
		CHECK_EQ(Editor->Scene().NameOf(last.At), name);
		return last.At;
	};
	const Entity hum = put("Hum");
	CHECK(Editor->Scene().Has<Transform>(hum));
	CHECK(Editor->Scene().TryGet<SoundSource>(hum)->IsInSpace);
	const Entity music = put("Music"); // It is long.
	CHECK_FALSE(Editor->Scene().Has<Transform>(music));
	const SoundSource& source = *Editor->Scene().TryGet<SoundSource>(music);
	CHECK_FALSE(source.IsInSpace);
	CHECK(source.Loops);
	CHECK_EQ(source.Group, "Music");
	CHECK(Has("Details/Listen")); // Also with the component.
}

TEST_CASE_FIXTURE(SoundWindow, "A sound that is shown is not read again for every picture")
{
	const auto counted = Tests::CountedAssets::AddTo(Editor->Assets());
	const std::string id = Run("Entity.Create", R"({"Name": "Counted", "Components": {"SoundSource": {"Sound": ")" +
													Tests::CountedAssets::Tone().ToText() + "\"}}}")
							   .Find("Entity")
							   ->AsString();
	Run("Selection.Set", With(R"({"Entities": [$1]})", {id}));
	Rest();
	CHECK(Has("Details/Listen"));
	const int before = counted->Reads;
	CHECK_GT(before, 0);
	Rest();
	CHECK_EQ(counted->Reads, before);
}

TEST_CASE_FIXTURE(SoundWindow, "A game that is played can be silent")
{
	CHECK(Shared().Actions.IsOn(Ui::ActionId::PlaySounds));
	Shared().Actions.Run(Ui::ActionId::PlaySounds);
	CHECK_FALSE(Shared().Actions.IsOn(Ui::ActionId::PlaySounds));
	CHECK(Run("Sound.Read").Find("Speakers")->Find("MutesGames")->AsBool());
	Shared().Actions.Run(Ui::ActionId::PlaySounds);
	CHECK_FALSE(Editor->UserPreferences().MutesGames);
}

TEST_SUITE_END();
