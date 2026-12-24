#include "Editor/Commands/SoundCommands.h"

#include "Editor/Audio/SoundCheck.h"
#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Audio/AudioWorld.h"
#include "Engine/Core/File.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor
{

namespace
{

struct ListenArguments
{
	AssetId Sound;
	SoundDesk::How How;
};
void Describe(StructBuilder<ListenArguments>& type)
{
	type.Name("ListenArguments");
	type.Field("Sound", &ListenArguments::Sound, {.IsRequired = true, .AssetKind = Sound::s_AssetKind});
	type.Field("How", &ListenArguments::How);
}

struct GroupArguments
{
	std::string Group;
	float Volume = 1;
	float FadeSeconds = 0;
};
void Describe(StructBuilder<GroupArguments>& type)
{
	type.Name("GroupArguments");
	type.Field("Group", &GroupArguments::Group,
		{.Note = "One of the project's Audio.Groups, or Master: everything", .IsRequired = true});
	type.Field("Volume", &GroupArguments::Volume, {.Min = 0, .Max = 100, .IsRequired = true});
	type.Field("FadeSeconds", &GroupArguments::FadeSeconds,
		{.Note = "How long it takes, by the game's time", .Unit = "s", .Min = 0});
}

struct LevelArguments
{
	float Seconds = 5;
	float Window = 0.5f;
};
void Describe(StructBuilder<LevelArguments>& type)
{
	type.Name("LevelArguments");
	type.Field("Seconds", &LevelArguments::Seconds,
		{.Note = "The last ones that were mixed", .Unit = "s", .Min = 0.05, .Max = 60});
	type.Field("Window", &LevelArguments::Window,
		{.Note = "Of each line. In a longer one short sounds are lost", .Unit = "s", .Min = 0.05, .Max = 60});
}

struct CheckArguments
{
	float Seconds = 10;
	float Window = 0.5f;
	std::string Path;
	bool Overwrite = false;
};
void Describe(StructBuilder<CheckArguments>& type)
{
	type.Name("CheckArguments");
	type.Field("Seconds", &CheckArguments::Seconds,
		{.Note = "So much of the game is played, as fast as it goes", .Unit = "s", .Min = 0.05, .Max = 300});
	type.Field("Window", &CheckArguments::Window,
		{.Note = "Of each line of the Levels", .Unit = "s", .Min = 0.05, .Max = 300});
	type.Field("Path", &CheckArguments::Path,
		{.Note = "Where to save what is heard, for somebody who can listen to it: a file that ends in .wav, from the "
				 "project's folder. In that folder it becomes an asset. Empty: it is not saved"});
	type.Field("Overwrite", &CheckArguments::Overwrite, {.Note = "True: a file at Path may be replaced"});
}

double Hundredths(float value)
{
	return std::round(static_cast<double>(value) * 100) / 100;
}

Json NameSound(const Session& session, AssetId sound)
{
	const AssetEntry* entry = session.Assets().Find(sound);
	return Json::MakeObject({{"Sound", sound.ToText()}, {"Name", entry ? Json(entry->Name) : Json()}});
}

Json ReadPlaying(const Session& session, const Simulation& game)
{
	Json list = Json::MakeArray();
	for (const PlayingSound& playing : game.Audio().Playing())
	{
		Json sound = NameSound(session, playing.Sound);
		const bool hasOwner = game.Content().IsAlive(playing.Owner);
		sound.Set("Entity", hasOwner ? Json(game.Content().IdOf(playing.Owner).ToText()) : Json());
		if (hasOwner)
			sound.Set("EntityName", game.Content().NameOf(playing.Owner));
		sound.Set("Group", playing.Group);
		sound.Set("Seconds", Hundredths(playing.Seconds));
		sound.Set("Length", Hundredths(playing.Length));
		sound.Set("Loops", playing.Loops);
		sound.Set("Volume", Decibels(playing.Volume));
		if (playing.At)
		{
			sound.Set("Position", ToJson(*playing.At));
			sound.Set("Distance", Hundredths(playing.Distance));
		}
		if (playing.IsEnding)
			sound.Set("IsEnding", true);
		if (!playing.IsHeard)
			sound.Set("Unheard", playing.IsLeftOut ? "TooMany" : "TooSoft");
		list.Append(std::move(sound));
	}
	return list;
}

Json ReadSounds(Session& session)
{
	Json out = Json::MakeObject();
	const Simulation* game = session.Game();
	if (game)
	{
		const AudioWorld& audio = game->Audio();
		out.Set("Playing", ReadPlaying(session, *game));
		Json groups = Json::MakeArray();
		const std::deque<LevelWindow>& levels = audio.Mixer()->Levels();
		const std::vector<SoundGroup> all = audio.Groups();
		for (size_t at = 0; at < all.size(); ++at)
		{
			const SoundLevel level = levels.empty() ? SoundLevel()
									 : at == 0      ? levels.back().All
													: levels.back().Groups[at - 1];
			groups.Append(Json::MakeObject({{"Name", all[at].Name}, {"Volume", Hundredths(all[at].Volume)},
				{"Level", Decibels(std::sqrt((level.Square.x + level.Square.y) / 2))}}));
		}
		out.Set("Groups", std::move(groups));
		const Ears& ears = audio.Listener();
		Json listener = Json::MakeObject({{"Entity", Json()}});
		if (game->Content().IsAlive(ears.At))
			listener = Json::MakeObject(
				{{"Entity", game->Content().IdOf(ears.At).ToText()}, {"Name", game->Content().NameOf(ears.At)}});
		listener.Set("Position", ToJson(ears.Position));
		listener.Set("Right", ToJson(ears.Right));
		listener.Set("IsFlat", ears.IsFlat);
		out.Set("Listener", std::move(listener));
		out.Set("MostSounds", audio.MostSounds());
	}
	else
		out.Set("Playing", Json());

	const std::optional<SoundDesk::Listening> single = session.Sounds().NowListening();
	Json listening;
	if (single)
	{
		listening = NameSound(session, single->Sound);
		listening.Set("Seconds", Hundredths(single->Seconds));
		listening.Set("Length", Hundredths(single->Length));
		listening.Set("Loops", single->Loops);
	}
	out.Set("Listening", std::move(listening));
	const Speakers::State speakers = session.Sounds().GetState();
	out.Set("Speakers", Json::MakeObject({{"MayPlay", session.Sounds().IsAllowed()}, {"IsPlaying", speakers.IsOpen},
							{"Device", TextOrNull(speakers.Device)}, {"Problem", TextOrNull(speakers.Problem)},
							{"MutesGames", session.UserPreferences().MutesGames}}));
	return out;
}

Result<void> CheckIsPlayed(const Session& session)
{
	if (session.Game())
		return {};
	return Error{"no game is played. Play.Start begins one, and Sound.Check needs none"};
}

Result<Json> SetGroup(Session& session, const GroupArguments& arguments)
{
	if (const Result<void> good = CheckIsPlayed(session); !good)
		return good.GetError();
	AudioWorld& audio = session.Game()->Audio();
	std::string names;
	for (const SoundGroup& group : audio.Groups())
	{
		if (group.Name == arguments.Group)
		{
			audio.SetGroupVolume(arguments.Group, arguments.Volume, arguments.FadeSeconds);
			return Json::MakeObject();
		}
		names += (names.empty() ? "" : ", ") + group.Name;
	}
	return Error{std::format("there is no volume group \"{}\". There are {}", arguments.Group, names)};
}

Result<Json> ReadLevels(const Session& session, const LevelArguments& arguments)
{
	if (const Result<void> good = CheckIsPlayed(session); !good)
		return good.GetError();
	const AudioWorld& audio = session.Game()->Audio();
	const std::deque<LevelWindow>& levels = audio.Mixer()->Levels();
	std::vector<std::string> groups;
	for (const SoundGroup& group : audio.Groups())
		if (group.Name != s_MasterGroup)
			groups.push_back(group.Name);
	const uint64_t windows =
		static_cast<uint64_t>(std::lround(arguments.Seconds * AudioMixer::Rate / LevelWindow::Frames));
	const uint64_t end = levels.empty() ? 0 : levels.back().Number + 1;
	const uint64_t from = std::max(end > windows ? end - windows : 0, levels.empty() ? 0 : levels.front().Number);
	return Json::MakeObject({{"Seconds", static_cast<double>(end - from) * LevelWindow::Frames / AudioMixer::Rate},
		{"Levels", DescribeLevels(levels, from, static_cast<double>(arguments.Window), groups)}});
}

Result<Json> Check(Session& session, const CheckArguments& arguments)
{
	SoundCheck how{.Seconds = static_cast<double>(arguments.Seconds), .Window = static_cast<double>(arguments.Window)};
	if (!arguments.Path.empty())
	{
		Result<std::filesystem::path> path = session.FindFile(arguments.Path);
		if (!path)
			return path.GetError();
		if (path->extension() != ".wav")
			return Error{"the name of the sound's file has to end in .wav", arguments.Path};
		std::error_code code;
		if (!arguments.Overwrite && std::filesystem::exists(*path, code))
			return Error{"is there already. Overwrite: true replaces it", session.NameFile(*path)};
		how.File = path.Take();
	}
	return CheckSound(session, how);
}

} // namespace

void Describe(StructBuilder<SoundDesk::How>& type)
{
	type.Name("Listening");
	type.Field("Volume", &SoundDesk::How::Volume, {.Min = 0, .Max = 4});
	type.Field("Pitch", &SoundDesk::How::Pitch, {.Note = "As in a SoundSource", .Min = 0.05, .Max = 16});
	type.Field("Loops", &SoundDesk::How::Loops);
	type.Field("Start", &SoundDesk::How::Start, {.Note = "How far into it", .Unit = "s", .Min = 0});
}

Json DescribeSound(const Sound& sound)
{
	Json out = Json::MakeObject({{"Seconds", std::round(sound.Seconds() * 1000) / 1000}, {"Rate", sound.Rate},
		{"Channels", sound.Channels}, {"IsStreamed", sound.IsStreamed()}});
	if (sound.IsStreamed())
		return out;
	float peak = 0;
	double square = 0;
	for (const float sample : sound.Samples)
	{
		peak = std::max(peak, std::abs(sample));
		square += static_cast<double>(sample) * static_cast<double>(sample);
	}
	out.Set("Peak", Decibels(peak));
	out.Set("Loudness", Decibels(static_cast<float>(std::sqrt(square / static_cast<double>(sound.Samples.size())))));
	return out;
}

void AddSoundCommands(CommandRegistry& commands, Session& session)
{
	commands.AddAction<ListenArguments>({"Sound.Play", "Listen",
											"Plays one sound aloud as its file is, for whoever sits at the computer, "
											"in place of the one that was played like this before. An editor without a "
											"window that is seen refuses that unless it was started with --sound."},
		[&](const ListenArguments& arguments)
		{ return EmptyOr(session.Sounds().Listen(arguments.Sound, arguments.How)); });
	commands.AddAction<NoArguments>({"Sound.Stop", "Stop listening", "Ends what Sound.Play has begun."},
		[&](const NoArguments&)
		{
			session.Sounds().StopListening();
			return Json::MakeObject();
		});
	commands.AddQuery<NoArguments>(
		{"Sound.Read", "What is played",
			"All sounds of the game that is played, also those that are not heard at the moment (Unheard says why: "
			"TooSoft, which is mostly too far away, or TooMany), how loud each volume group is, where the game is "
			"heard from, and what Sound.Play plays. Volume is what is left of a sound's own loudness after its fade, "
			"its group and its distance; Level is what comes out. Both are in decibels: 0 is all, -6 half, -100 "
			"nothing."},
		[&](const NoArguments&) { return Result<Json>(ReadSounds(session)); });
	commands.AddAction<GroupArguments>(
		{"Sound.SetGroup", "Set a volume group",
			"Changes how loud a volume group of the running game is, as its own code can. The next game begins with "
			"what the project's Audio says again, which Project.Set changes."},
		[&](const GroupArguments& arguments) { return SetGroup(session, arguments); });
	commands.AddQuery<LevelArguments>(
		{"Sound.Levels", "Levels",
			"How loud the running game was in its last seconds, line by line, the last one last. In decibels: 0 is as "
			"loud as can be, -100 silence. Left, Right and Groups are the root of the mean square, which is close to "
			"how loud it seems. TurnedDown is there when it was too loud and by how much it had to be turned down."},
		[&](const LevelArguments& arguments) { return ReadLevels(session, arguments); });
	commands.AddAction<CheckArguments>(
		{"Sound.Check", "Check the sound",
			"Says what the open scene sounds like when it is played, without playing anything aloud: it runs a copy of "
			"it from the beginning and measures what comes out. Nobody presses any keys in it. Levels is as in "
			"Sound.Levels, by the game's seconds. Sounds has everything that was played: when it Begins and Ends "
			"(null: not in this time), its highest Volume in decibels (-100: never heard) and how near it came. "
			"Warnings says what is probably not as it was meant. Music should stay well below 0 at its Peak, so that "
			"there is room for the rest."},
		[&](const CheckArguments& arguments) { return Check(session, arguments); });
}

} // namespace Engine::Editor
