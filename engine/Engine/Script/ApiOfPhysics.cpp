// What can be asked about bodies, and sounds that a script plays by itself.
#include "Engine/Core/Text.h"
#include "Engine/Script/ScriptBind.h"

#include <algorithm>
#include <format>

namespace Engine
{

struct ScriptHit
{
	EntityId Entity;
	EntityId Part;
	vec3 Position{0.0f};
	vec3 Normal{0.0f};
	float Distance = 0;
};
static void Describe(StructBuilder<ScriptHit>& type)
{
	type.Name("Hit").Note("Something that lies in the way");
	type.Field("Entity", &ScriptHit::Entity,
		{.Note = "With the Body or the Character; of what has neither, the one with the Collider"});
	type.Field("Part", &ScriptHit::Part, {.Note = "With the Collider"});
	type.Field("Position", &ScriptHit::Position, {.Note = "Where, in the world"});
	type.Field("Normal", &ScriptHit::Normal, {.Note = "Of the surface, towards who asks"});
	type.Field("Distance", &ScriptHit::Distance, {.Unit = "m"});
}

struct ScriptFilter
{
	std::vector<std::string> Layers;
	bool SeesTriggers = false;
	EntityId Except;
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
};
static void Describe(StructBuilder<ScriptFilter>& type)
{
	type.Name("PhysicsOptions").Note("What counts when the physics are asked something");
	type.Field("Layers", &ScriptFilter::Layers, {.Note = "Only colliders in one of these. Empty: all"});
	type.Field("SeesTriggers", &ScriptFilter::SeesTriggers);
	type.Field("Except", &ScriptFilter::Except, {.Note = "Mostly self.Entity: who asks does not look for itself"});
	type.Field("Rotation", &ScriptFilter::Rotation, {.Note = "Of a shape"});
}

struct ScriptSound
{
	std::string Group = "Effects";
	float Volume = 1;
	float Pitch = 1;
	bool Loops = false;
	float Near = 1;
	float Far = 30;
	SoundFalloff Falloff = SoundFalloff::Natural;
	float FadeSeconds = 0;
	float Start = 0;
	int Priority = 0;
};
static void Describe(StructBuilder<ScriptSound>& type)
{
	type.Name("SoundOptions").Note("How a sound is played: as in a SoundSource");
	type.Field("Group", &ScriptSound::Group, {.Note = "One of the project's Audio.Groups"});
	type.Field("Volume", &ScriptSound::Volume, {.Min = 0, .Max = 16});
	type.Field(
		"Pitch", &ScriptSound::Pitch, {.Note = "2 is twice as fast and an octave higher", .Min = 0.01, .Max = 100});
	type.Field("Loops", &ScriptSound::Loops);
	type.Field("Near", &ScriptSound::Near, {.Note = "Up to here it is as loud as it can be", .Unit = "m", .Min = 0});
	type.Field("Far", &ScriptSound::Far, {.Note = "From here on it is not heard", .Unit = "m", .Min = 0});
	type.Field("Falloff", &ScriptSound::Falloff);
	type.Field("FadeSeconds", &ScriptSound::FadeSeconds, {.Note = "How long it takes to come", .Unit = "s", .Min = 0});
	type.Field("Start", &ScriptSound::Start, {.Note = "How far into it", .Unit = "s", .Min = 0});
	type.Field(
		"Priority", &ScriptSound::Priority, {.Note = "Which are heard when there are too many: the higher ones"});
}

namespace
{

PhysicsFilter FilterOf(const ScriptGame& game, const std::optional<ScriptFilter>& options)
{
	if (!options)
		return {};
	const std::vector<std::string>& known = game.Physics().LayerNames();
	for (const std::string& layer : options->Layers)
		if (std::ranges::find(known, layer) == known.end())
			FailScript(std::format("there is no layer \"{}\" in the project's Physics.Layers.{}{}", layer,
				Suggest(layer, known), known.empty() ? "" : " There are " + JoinWords(known)));
	return {options->Layers, options->SeesTriggers, game.Content().Find(options->Except)};
}

std::optional<ScriptHit> Tellable(const World& world, const std::optional<PhysicsHit>& hit)
{
	if (!hit)
		return {};
	const auto id = [&](Entity entity) { return world.IsAlive(entity) ? world.IdOf(entity) : EntityId(); };
	return ScriptHit{id(hit->Thing), id(hit->Part), hit->Position, hit->Normal, hit->Distance};
}

LuaSound PlaySound(ScriptCall& call, AssetId sound, std::optional<vec3> at, const std::optional<ScriptSound>& options)
{
	const ScriptSound how = options.value_or(ScriptSound());
	LuaSound out;
	out.Number = call.Game()
					 .Audio()
					 .Play({.Sound = sound,
						 .At = at,
						 .Group = how.Group,
						 .Volume = how.Volume,
						 .Pitch = how.Pitch,
						 .Loops = how.Loops,
						 .Near = how.Near,
						 .Far = how.Far,
						 .Falloff = how.Falloff,
						 .FadeSeconds = how.FadeSeconds,
						 .Start = how.Start,
						 .Priority = how.Priority})
					 .Number;
	return out;
}

void ExpectGroup(ScriptCall& call, const std::string& name)
{
	std::vector<std::string> known;
	for (const SoundGroup& group : call.Game().Audio().Groups())
		known.push_back(group.Name);
	if (std::ranges::find(known, name) == known.end())
		FailScript(std::format("there is no group \"{}\" in the project's Audio.Groups.{} There are {}", name,
			Suggest(name, known), JoinWords(known)));
}

} // namespace

void AddPhysicsApi(ApiBuilder& api)
{
	api.Table("Physics", "What is where, as of the last step of the physics");
	api.Function("CastRay", {"from", "direction", "length", "options"},
		"The first thing that lies along the way, or nil. What it starts in is not hit.",
		[](ScriptCall& call, const vec3& from, const vec3& direction, float length,
			const std::optional<ScriptFilter>& options)
		{
			const ScriptGame& game = call.Game();
			return Tellable(game.Content(), game.Physics().CastRay(from, direction, length, FilterOf(game, options)));
		});
	api.Function("CastShape", {"shape", "from", "direction", "length", "options"},
		"The same for a shape that is moved along: { Shape = \"Sphere\", Radius = 0.5 }, as in a Collider. What it "
		"lies "
		"in at the start is hit at a Distance of 0.",
		[](ScriptCall& call, const Collider& shape, const vec3& from, const vec3& direction, float length,
			const std::optional<ScriptFilter>& options)
		{
			const ScriptGame& game = call.Game();
			return Tellable(
				game.Content(), game.Physics().CastShape(shape, from, options ? options->Rotation : quat(1, 0, 0, 0),
									direction, length, FilterOf(game, options)));
		});
	api.Function("Overlap", {"shape", "at", "options"}, "A list of everything that a shape would touch there.",
		[](ScriptCall& call, const Collider& shape, const vec3& at, const std::optional<ScriptFilter>& options)
		{
			const ScriptGame& game = call.Game();
			return game.Physics().Overlap(
				shape, at, options ? options->Rotation : quat(1, 0, 0, 0), FilterOf(game, options));
		});
}

void AddSoundApi(ApiBuilder& api)
{
	api.Table("Sound", "Sounds that are played by themselves. What an entity always has with it is a SoundSource");
	api.Function("Play", {"sound", "options"}, "The same everywhere: the click of a button.",
		[](ScriptCall& call, AssetOf<Sound> sound, const std::optional<ScriptSound>& options)
		{ return PlaySound(call, sound.Id, {}, options); });
	api.Function("PlayAt", {"sound", "place", "options"}, "At a place in the world: a shot, a step.",
		[](ScriptCall& call, AssetOf<Sound> sound, const vec3& place, const std::optional<ScriptSound>& options)
		{ return PlaySound(call, sound.Id, place, options); });
	api.Function("Prepare", {"sound"}, "Reads it now, so that it need not be read when it is played first.",
		[](ScriptCall& call, AssetOf<Sound> sound) { call.Game().Audio().Prepare(sound.Id); });
	api.Function("SetGroupVolume", {"group", "volume", "fadeSeconds"},
		"Of one of the project's Audio.Groups, or of \"Master\", which is everything.",
		[](ScriptCall& call, const std::string& group, float volume, std::optional<float> fadeSeconds)
		{
			ExpectGroup(call, group);
			call.Game().Audio().SetGroupVolume(group, volume, fadeSeconds.value_or(0));
		});
	api.Function("GroupVolume", {"group"}, "As it is now.",
		[](ScriptCall& call, const std::string& group)
		{
			ExpectGroup(call, group);
			return call.Game().Audio().GroupVolume(group);
		});

	api.Object("PlayingSound", "What Sound.Play gives back. When the sound is over nothing happens any more with it");
	api.Function("IsPlaying", {}, "Whether it is not over yet.",
		[](ScriptCall& call, LuaSound self) { return call.Game().Audio().IsPlaying({self.Number}); });
	api.Function("Seconds", {}, "How far into it. 0 when it is over.",
		[](ScriptCall& call, LuaSound self) { return call.Game().Audio().SecondsOf({self.Number}); });
	api.Function("Stop", {"fadeSeconds"}, "Ends it, at once or slowly.",
		[](ScriptCall& call, LuaSound self, std::optional<float> fadeSeconds)
		{ call.Game().Audio().Stop({self.Number}, fadeSeconds.value_or(0)); });
	api.Function("SetVolume", {"volume", "fadeSeconds"}, "1 is as it was recorded.",
		[](ScriptCall& call, LuaSound self, float volume, std::optional<float> fadeSeconds)
		{ call.Game().Audio().SetVolume({self.Number}, volume, fadeSeconds.value_or(0)); });
	api.Function("SetPitch", {"pitch"}, "2 is twice as fast and an octave higher.",
		[](ScriptCall& call, LuaSound self, float pitch) { call.Game().Audio().SetPitch({self.Number}, pitch); });
	api.Function("Move", {"place"}, "One that was begun with Sound.PlayAt.",
		[](ScriptCall& call, LuaSound self, const vec3& place) { call.Game().Audio().Move({self.Number}, place); });
}

} // namespace Engine
