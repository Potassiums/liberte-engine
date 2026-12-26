#include "Editor/Audio/SoundCheck.h"

#include "Editor/Session.h"
#include "Engine/Core/File.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <map>

namespace Engine::Editor
{

static constexpr double s_Silence = -100;
static constexpr double s_WindowSeconds = static_cast<double>(LevelWindow::Frames) / AudioMixer::Rate;

double Decibels(float level)
{
	return level > 0 ? std::max(std::round(200 * std::log10(static_cast<double>(level))) / 10, s_Silence) : s_Silence;
}

static double Hundredths(double value)
{
	return std::round(value * 100) / 100;
}

Json DescribeLevels(
	const std::deque<LevelWindow>& levels, uint64_t from, double window, const std::vector<std::string>& groups)
{
	Json lines = Json::MakeArray();
	const size_t together = static_cast<size_t>(std::max(std::lround(window / s_WindowSeconds), 1l));
	for (size_t first = 0; first < levels.size();)
	{
		if (levels[first].Number < from)
		{
			++first;
			continue;
		}
		const size_t end = std::min(first + together, levels.size());
		vec2 square(0.0f), peak(0.0f);
		std::vector<float> groupSquares(groups.size());
		float limit = 1;
		for (size_t at = first; at < end; ++at)
		{
			square += levels[at].All.Square;
			peak = glm::max(peak, levels[at].All.Peak);
			limit = std::min(limit, levels[at].Limit);
			for (size_t group = 0; group < groups.size(); ++group)
				groupSquares[group] += levels[at].Groups[group].Square.x + levels[at].Groups[group].Square.y;
		}
		const float count = static_cast<float>(end - first);
		Json line =
			Json::MakeObject({{"At", Hundredths(static_cast<double>(levels[first].Number - from) * s_WindowSeconds)},
				{"Left", Decibels(std::sqrt(square.x / count))}, {"Right", Decibels(std::sqrt(square.y / count))},
				{"Peak", Decibels(std::max(peak.x, peak.y))}});
		Json inGroups = Json::MakeObject();
		for (size_t group = 0; group < groups.size(); ++group)
			if (const double level = Decibels(std::sqrt(groupSquares[group] / (2 * count))); level > s_Silence)
				inGroups.Set(groups[group], level);
		line.Set("Groups", std::move(inGroups));
		if (limit < 1)
			line.Set("TurnedDown", -Decibels(limit));
		lines.Append(std::move(line));
		first = end;
	}
	return lines;
}

namespace
{

// 16 bits, two channels: what every program can open.
Result<void> WriteWav(const std::filesystem::path& path, const std::vector<float>& stereo)
{
	std::vector<std::byte> bytes;
	bytes.reserve(44 + stereo.size() * 2);
	const auto text = [&](std::string_view word)
	{
		for (const char c : word)
			bytes.push_back(std::byte(c));
	};
	const auto number = [&](uint32_t value, int size)
	{
		for (int at = 0; at < size; ++at)
			bytes.push_back(std::byte(value >> (8 * at)));
	};
	const uint32_t size = static_cast<uint32_t>(stereo.size() * 2), rate = AudioMixer::Rate;
	text("RIFF");
	number(36 + size, 4);
	text("WAVEfmt ");
	number(16, 4);
	number(1, 2);
	number(2, 2);
	number(rate, 4);
	number(rate * 4, 4);
	number(4, 2);
	number(16, 2);
	text("data");
	number(size, 4);
	for (const float sample : stereo)
		number(static_cast<uint32_t>(static_cast<int32_t>(std::lround(std::clamp(sample, -1.0f, 1.0f) * 32767))), 2);
	return WriteFile(path, bytes);
}

struct Played // One sound from its beginning to its end.
{
	EntityId Owner;
	std::string OwnerName; // Empty: it was played by itself.
	AssetId Sound;
	std::string Group;
	double Begins = 0;
	double Ends = -1; // Not in this time.
	float Loudest = 0;
	float Nearest = std::numeric_limits<float>::infinity();
	float Far = 0; // 0: it is not in space.
	bool WasLeftOut = false;
};

class Check
{
public:
	Check(Session& session, int steps, int stepsPerSecond)
		: m_Session(session),
		  m_Steps(static_cast<uint64_t>(steps)),
		  m_StepSeconds(1.0 / stepsPerSecond)
	{
	}

	void Begin(Simulation& game) { game.Audio().RecordInto(&m_Heard); }
	void After(const Simulation& game)
	{
		const AudioWorld& audio = game.Audio();
		const World& world = game.Content();
		// What is heard goes on behind a Pause Menu, where the game's own clock stands still.
		const double now = static_cast<double>(game.StepCount()) * m_StepSeconds, before = now - m_StepSeconds;
		for (const SoundEvent& event : audio.Events())
		{
			if (event.Kind == SoundEventKind::Begins)
			{
				Played& played = m_Played[event.Handle.Number];
				played.Sound = event.Sound;
				played.Begins = before;
				if (event.Owner != Entity::None && world.IsAlive(event.Owner))
				{
					played.Owner = world.IdOf(event.Owner);
					played.OwnerName = world.NameOf(event.Owner);
				}
			}
			else if (event.Kind == SoundEventKind::Ends)
				m_Played[event.Handle.Number].Ends = now;
			else if (event.Kind == SoundEventKind::LeftOut)
				m_Played[event.Handle.Number].WasLeftOut = true;
		}
		size_t heard = 0;
		for (const PlayingSound& playing : audio.Playing())
		{
			Played& played = m_Played[playing.Handle.Number];
			played.Group = playing.Group;
			if (playing.IsHeard)
			{
				played.Loudest = std::max(played.Loudest, playing.Volume);
				++heard;
			}
			if (playing.At)
			{
				played.Nearest = std::min(played.Nearest, playing.Distance);
				const SoundSource* source =
					world.IsAlive(playing.Owner) ? world.TryGet<SoundSource>(playing.Owner) : nullptr;
				if (source)
					played.Far = source->Far;
			}
		}
		m_MostHeard = std::max(m_MostHeard, heard);

		if (now >= m_NextLevels || game.StepCount() == m_Steps)
		{
			for (const LevelWindow& level : audio.Mixer()->Levels())
				if (m_Levels.empty() || level.Number > m_Levels.back().Number)
					m_Levels.push_back(level);
			m_NextLevels = now + 10; // It keeps the last minute.
		}
		if (game.StepCount() == m_Steps)
		{
			// Everything comes a little later out of the mixer, and is to stand where it belongs.
			audio.Mixer()->Advance(AudioMixer::Latency, &m_Heard);
			m_Heard.erase(m_Heard.begin(), m_Heard.begin() + 2 * AudioMixer::Latency);
		}
		if (game.StepCount() == 1)
		{
			m_Ears = FindEars(world, &m_AreSeveralListeners);
			if (m_Ears.At != Entity::None)
				m_EarsName =
					Json::MakeObject({{"Entity", world.IdOf(m_Ears.At).ToText()}, {"Name", world.NameOf(m_Ears.At)}});
			for (const SoundGroup& group : audio.Groups())
				if (group.Name != s_MasterGroup)
					m_Groups.push_back(group.Name);
			m_MostSounds = audio.MostSounds();
		}
	}

	Result<Json> Answer(const SoundCheck& how)
	{
		Json out = Json::MakeObject();
		out.Set("Seconds", Hundredths(static_cast<double>(m_Heard.size() / 2) / AudioMixer::Rate));
		out.Set("Listener", m_EarsName);
		out.Set("IsFlat", m_Ears.IsFlat);
		float peak = 0, limit = 1;
		double square = 0;
		for (const float sample : m_Heard)
		{
			peak = std::max(peak, std::abs(sample));
			square += static_cast<double>(sample) * static_cast<double>(sample);
		}
		for (const LevelWindow& level : m_Levels)
			limit = std::min(limit, level.Limit);
		out.Set("Peak", Decibels(peak));
		out.Set("Loudness",
			Decibels(static_cast<float>(std::sqrt(square / static_cast<double>(std::max<size_t>(m_Heard.size(), 1))))));
		out.Set("MostAtOnce", static_cast<int64_t>(m_MostHeard));

		Json sounds = Json::MakeArray();
		for (const auto& [_, played] : m_Played)
		{
			Json sound = Json::MakeObject({{"Sound", played.Sound.ToText()}, {"Name", NameOf(played.Sound)}});
			sound.Set("Entity", played.Owner ? Json(played.Owner.ToText()) : Json());
			if (played.Owner)
				sound.Set("EntityName", played.OwnerName);
			sound.Set("Group", played.Group);
			sound.Set("Begins", Hundredths(played.Begins));
			sound.Set("Ends", played.Ends < 0 ? Json() : Json(Hundredths(played.Ends)));
			sound.Set("Volume", Decibels(played.Loudest));
			if (std::isfinite(played.Nearest))
				sound.Set("Nearest", Hundredths(static_cast<double>(played.Nearest)));
			if (sounds.AsArray().size() < s_MostListed)
				sounds.Append(std::move(sound));
		}
		out.Set("Sounds", std::move(sounds));
		out.Set("Count", static_cast<int64_t>(m_Played.size()));
		out.Set("Levels", DescribeLevels(m_Levels, 0, how.Window, m_Groups));
		out.Set("Warnings", Warnings(peak, limit));
		if (!how.File.empty())
		{
			if (const Result<void> written = WriteWav(how.File, m_Heard); !written)
				return written.GetError();
			out.Set("Path", m_Session.NameFile(how.File));
		}
		return out;
	}

private:
	static constexpr size_t s_MostListed = 200;

	std::string NameOf(AssetId sound) const
	{
		const AssetEntry* entry = m_Session.Assets().Find(sound);
		return entry ? entry->Name : sound.ToText();
	}

	Json Warnings(float peak, float limit) const
	{
		Json warnings = Json::MakeArray();
		m_Session.Scene().Each<SoundSource>(
			[&](Entity entity, const SoundSource& source)
			{
				const std::string& name = m_Session.Scene().NameOf(entity);
				if (!source.Sound)
					warnings.Append(std::format("\"{}\" has a SoundSource without a Sound", name));
				else if (const auto loaded = m_Session.Assets().Load<Sound>(source.Sound); !loaded)
					warnings.Append(std::format("\"{}\" cannot be heard: {}", name, loaded.GetError().Describe()));
				if (!source.Group.empty() && source.Group != s_MasterGroup &&
					std::ranges::find(m_Groups, source.Group) == m_Groups.end())
					warnings.Append(
						std::format("\"{}\" is in the group \"{}\", which the project's Audio.Groups do not have", name,
							source.Group));
			});
		if (m_Played.empty())
			warnings.Append("Nothing was played. A SoundSource begins with the game if its IsPlaying is set");
		bool isAnyInSpace = false;
		size_t leftOut = 0;
		for (const auto& [_, played] : m_Played)
		{
			isAnyInSpace |= std::isfinite(played.Nearest);
			leftOut += played.WasLeftOut;
			if (played.Loudest == 0 && played.Far > 0 && played.Nearest >= played.Far)
				warnings.Append(
					std::format("\"{}\" was never nearer than {:.1f} m to where the game is heard from, and is "
								"heard up to {:.1f} m",
						played.OwnerName, played.Nearest, played.Far));
		}
		if (isAnyInSpace && m_Ears.At == Entity::None)
			warnings.Append(
				"There is neither a SoundListener nor a Camera, so it is heard from the middle of the world");
		if (m_AreSeveralListeners)
			warnings.Append("There are several SoundListeners. The first in the outliner counts");
		if (leftOut > 0)
			warnings.Append(
				std::format("{} sounds were left out at times: there were more than the {} of the project's "
							"Audio.MostSounds",
					leftOut, m_MostSounds));
		if (limit < 1)
			warnings.Append(
				std::format("Together it was too loud, so everything was turned down by up to {:.1f} dB. Make some of "
							"it softer: the project's Audio.Volume does that for all",
					-Decibels(limit)));
		else if (!m_Played.empty() && peak > 0 && Decibels(peak) < -40)
			warnings.Append("All of it is very soft");
		return warnings;
	}

	Session& m_Session;
	uint64_t m_Steps;
	double m_StepSeconds;
	std::vector<float> m_Heard;
	std::deque<LevelWindow> m_Levels;
	double m_NextLevels = 0;
	std::map<uint64_t, Played> m_Played;
	std::vector<std::string> m_Groups;
	Ears m_Ears;
	Json m_EarsName;
	bool m_AreSeveralListeners = false;
	size_t m_MostHeard = 0;
	int m_MostSounds = 0;
};

} // namespace

Result<Json> CheckSound(Session& session, const SoundCheck& how)
{
	const int stepsPerSecond = session.Project() ? session.Project()->StepsPerSecond : ProjectSettings().StepsPerSecond;
	const int steps = std::max(static_cast<int>(std::lround(how.Seconds * stepsPerSecond)), 1);
	Check check(session, steps, stepsPerSecond);
	const Result<void> played = session.PlayAside(
		steps, [&](Simulation& game) { check.Begin(game); }, [&](const Simulation& game) { check.After(game); });
	if (!played)
		return played.GetError();
	return check.Answer(how);
}

} // namespace Engine::Editor
