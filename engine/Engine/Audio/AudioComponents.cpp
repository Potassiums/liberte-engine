#include "Engine/Audio/AudioComponents.h"

#include "Engine/Audio/Sound.h"

#include <algorithm>
#include <format>

namespace Engine
{

namespace
{

constexpr float LeastPitch = 0.05f, MostPitch = 16;

} // namespace

void Describe(EnumBuilder<SoundFalloff>& type)
{
	type.Name("SoundFalloff");
	type.Value("Natural", SoundFalloff::Natural,
		"As in the open: half as loud at twice the distance, and gone at Far. Most of it is lost close by");
	type.Value("Linear", SoundFalloff::Linear, "Evenly from Near to Far: it stays loud for longer");
}

float FalloffAt(float distance, float near, float far, SoundFalloff falloff)
{
	if (!(distance > near)) // Also where it cannot be told.
		return 1;
	if (distance >= far)
		return 0;
	const float share = (distance - near) / (far - near);
	if (falloff == SoundFalloff::Linear)
		return 1 - share;
	// By its nature it would never end. It is led to 0 so late that the first half hardly shows it.
	const float rest = 1 - share * share * share * share;
	return near / distance * rest * rest;
}

void Describe(StructBuilder<SoundSource>& type)
{
	type.Name("SoundSource").Note("Plays a sound while the game is played, from where the entity is or everywhere");
	type.Field("Sound", &SoundSource::Sound, {.AssetKind = Sound::s_AssetKind});
	type.Field("IsPlaying", &SoundSource::IsPlaying,
		{.Note = "In a scene: it is played from the beginning of the game. In a game: setting it plays the sound, "
				 "clearing it ends it, and when the sound is over it is cleared"});
	type.Field("Loops", &SoundSource::Loops, {.Note = "Begins again without a gap whenever it is over"});
	type.Field("Volume", &SoundSource::Volume, {.Note = "1: as loud as the file. 0.5 is 6 dB less", .Min = 0});
	type.Field("Pitch", &SoundSource::Pitch,
		{.Note = "2: twice as fast and an octave higher. 0.5: half as fast and an octave lower",
			.Min = LeastPitch,
			.Max = MostPitch});
	type.Field("Group", &SoundSource::Group,
		{.Note = "One of the project's Audio.Groups, with which its volume is changed. Empty: only that of everything "
				 "counts"});
	type.Field("IsInSpace", &SoundSource::IsInSpace,
		{.Note = "It comes from where the entity is and gets weaker with its distance. False: it is the same "
				 "everywhere, for music, menus and games without places"});
	type.Field("Near", &SoundSource::Near,
		{.Note = "Up to here it is at its full volume. Only if it IsInSpace", .Unit = "m", .Min = 0.01});
	type.Field("Far", &SoundSource::Far,
		{.Note = "From here on it is not heard any more. Only if it IsInSpace", .Unit = "m", .Min = 0.01});
	type.Field("Falloff", &SoundSource::Falloff, {.Note = "How it gets weaker between Near and Far"});
	type.Field("FadeSeconds", &SoundSource::FadeSeconds,
		{.Note = "How long it takes to come and to go when IsPlaying is changed, and to go over into another Sound. 0: "
				 "at once, without a click",
			.Unit = "s",
			.Min = 0});
	type.Field("Start", &SoundSource::Start,
		{.Note = "How far into the sound it begins, so that not all torches crackle alike", .Unit = "s", .Min = 0});
	type.Field("Priority", &SoundSource::Priority,
		{.Note = "When there are more sounds than the project's Audio.MostSounds, those with a lower one are left out "
				 "first, and of equal ones the softest. Music wants a higher one"});
	type.Check(
		[](const SoundSource& source) -> Result<void>
		{
			if (source.Far <= source.Near)
				return Error{std::format("Far ({} m) has to be more than Near ({} m)", source.Far, source.Near)};
			return {};
		});
}

void Describe(StructBuilder<SoundListener>& type)
{
	type.Name("SoundListener")
		.Note("The game is heard from here, facing along -Z. One is enough: of several the first in the outliner "
			  "counts. Without one the game is heard from its camera");
}

void Describe(StructBuilder<SoundGroup>& type)
{
	type.Name("SoundGroup");
	type.Field("Name", &SoundGroup::Name, {.Note = "What SoundSource.Group calls it", .IsRequired = true});
	type.Field("Volume", &SoundGroup::Volume,
		{.Note = "What the game begins with. Everything in the group is multiplied by it", .Min = 0});
}

void Describe(StructBuilder<AudioSettings>& type)
{
	type.Name("AudioSettings");
	type.Field("Volume", &AudioSettings::Volume, {.Note = "Of everything. A game calls it \"Master\"", .Min = 0});
	type.Field("Groups", &AudioSettings::Groups,
		{.Note = "What SoundSource.Group can name, so that players can turn down the music and leave the rest"});
	type.Field("MostSounds", &AudioSettings::MostSounds,
		{.Note = "So many are heard at once. Of more, the least important and then the softest are left out until "
				 "there is room; they go on unheard meanwhile",
			.Min = 1,
			.Max = 256});
	type.Check(
		[](const AudioSettings& settings) -> Result<void>
		{
			const std::vector<SoundGroup>& groups = settings.Groups;
			if (groups.size() > SoundGroup::Most)
				return Error{std::format("there can be {} Groups at most, not {}", SoundGroup::Most, groups.size())};
			for (auto at = groups.begin(); at != groups.end(); ++at)
			{
				if (at->Name.empty())
					return Error{std::format("Groups[{}] needs a Name", at - groups.begin())};
				if (at->Name == s_MasterGroup)
					return Error{
						std::format("no group can be named \"{}\": that is everything together, whose volume is Volume",
							s_MasterGroup)};
				if (std::ranges::find(groups.begin(), at, at->Name, &SoundGroup::Name) != at)
					return Error{std::format("two Groups are named \"{}\"", at->Name)};
			}
			return {};
		});
}

} // namespace Engine
