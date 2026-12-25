#include "Engine/Particles/ParticleSource.h"

#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/Particles/ParticleProgram.h"
#include "Engine/World/World.h"

#include <algorithm>

namespace Engine
{

void Describe(StructBuilder<ParticleParameterValue>& type)
{
	type.Name("ParticleParameterValue")
		.Note("As in [\"Rate\", 40], of a vector [\"Wind\", 1, 0, 2], and of a colour [\"Tint\", 1, 0.5, 0, 1]")
		.Row();
	type.Field("Name", &ParticleParameterValue::Name, {.Note = "Of a parameter of the effect", .IsRequired = true});
	type.Field("X", &ParticleParameterValue::X, {.Note = "Of a number the only one; of a colour red"});
	type.Field("Y", &ParticleParameterValue::Y, {.Note = "Of a colour green"});
	type.Field("Z", &ParticleParameterValue::Z, {.Note = "Of a colour blue"});
	type.Field("W", &ParticleParameterValue::W, {.Note = "Of a colour its opacity"});
}

void Describe(StructBuilder<ParticleSource>& type)
{
	type.Name("ParticleSource").Note("Plays an effect made of particles where the entity is: fire, smoke, sparks");
	type.Field("Effect", &ParticleSource::Effect, {.AssetKind = ParticleEffect::s_AssetKind});
	type.Field("IsPlaying", &ParticleSource::IsPlaying,
		{.Note =
				"In a scene: it plays from the beginning of the game. In a game: setting it begins it, and clearing it "
				"makes no more particles, while those there are live on. When all of it is over it is cleared"});
	type.Field("Speed", &ParticleSource::Speed, {.Note = "Of its time. 0 holds it", .Min = 0, .Max = 100});
	type.Field("Start", &ParticleSource::Start,
		{.Note = "How far into it it begins, so that a fire burns already and not all flicker alike",
			.Unit = "s",
			.Min = 0,
			.Max = 60});
	type.Field("Seed", &ParticleSource::Seed,
		{.Note = "Chance goes by it: with the same one the same particles come. 0: another one for each entity"});
	type.Field("Layer", &ParticleSource::Layer,
		{.Note = "Among sprites: what has a higher one covers what has a lower one, wherever they are"});
	type.Field("RemovesEntity", &ParticleSource::RemovesEntity,
		{.Note = "When it is over the entity goes, with everything below it: for effects that a script puts there"});
	type.Field("Parameters", &ParticleSource::Parameters,
		{.Note = "Those of its Effect that are something else than the effect says. Meant to be changed while the game "
				 "is played",
			.KeyedBy = "Name",
			.IsSet = true});
}

void StepParticles(World& world, AssetDatabase& assets, double seconds)
{
	std::vector<Entity> over;
	world.Each<ParticleSource>(
		[&](Entity entity, ParticleSource& source)
		{
			if (source.Seconds < 0 || std::exchange(source.BeginsAgain, false))
			{
				source.Seconds = static_cast<double>(source.Start);
				source.BeganAt = 0;
				source.EndedAt = source.IsPlaying ? std::numeric_limits<double>::infinity() : 0;
				source.WasPlaying = source.IsPlaying;
				source.Round++;
			}
			else if (source.IsPlaying != source.WasPlaying)
			{
				(source.IsPlaying ? source.BeganAt : source.EndedAt) = source.Seconds;
				if (source.IsPlaying)
					source.EndedAt = std::numeric_limits<double>::infinity();
				source.WasPlaying = source.IsPlaying;
			}
			source.Seconds += seconds * static_cast<double>(source.Speed);
			if (!source.Effect || (!source.IsPlaying && !source.RemovesEntity))
				return;
			const Result<std::shared_ptr<const ParticleEffect>> effect = assets.Load<ParticleEffect>(source.Effect);
			if (!effect) // The renderer says so.
				return;
			const ParticleSpan span = SpanOf(**effect, source.Parameters);
			const double madeUntil = std::min(source.EndedAt, source.BeganAt + span.Emission);
			if (source.Seconds < madeUntil + span.Life)
				return;
			source.IsPlaying = source.WasPlaying = false;
			source.EndedAt = madeUntil;
			// One that was never played is not over.
			if (source.RemovesEntity && madeUntil > source.BeganAt)
				over.push_back(entity);
		});
	for (const Entity entity : over)
		if (world.IsAlive(entity)) // It may have been below another one.
			world.Destroy(entity);
}

} // namespace Engine
