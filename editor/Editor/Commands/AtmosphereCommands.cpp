#include "Editor/Commands/AtmosphereCommands.h"

#include "Editor/Session.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Sky/Daylight.h"

#include <cmath>
#include <format>

namespace Engine::Editor
{

namespace
{

struct AtmosphereArguments
{
	EntityId Entity;
};
void Describe(StructBuilder<AtmosphereArguments>& type)
{
	type.Name("AtmosphereArguments");
	type.Field("Entity", &AtmosphereArguments::Entity, {.IsRequired = true});
}

struct SetSunArguments
{
	EntityId Entity;
	float Height = 0;
	bool IsAfternoon = true;
	bool TurnsNorth = false;
	float Turn = 0;
};
void Describe(StructBuilder<SetSunArguments>& type)
{
	type.Name("SetSunArguments");
	type.Field("Entity", &SetSunArguments::Entity, {.IsRequired = true});
	type.Field("Height", &SetSunArguments::Height,
		{.Note = "Of its middle above the horizon. 60: high; 6: low and warm; 0: it sets; -5: dusk; -18: night",
			.Unit = "degrees",
			.Min = -90,
			.Max = 90,
			.IsRequired = true});
	type.Field("IsAfternoon", &SetSunArguments::IsAfternoon, {.Note = "If not, it stands there in the morning"});
	type.Field("TurnsNorth", &SetSunArguments::TurnsNorth,
		{.Note = "Changes North as well, so that the sun is seen where Turn says"});
	type.Field("Turn", &SetSunArguments::Turn,
		{.Note = "Only with TurnsNorth. Around the vertical, counter-clockwise from above. 0: along -Z; 90: along -X",
			.Unit = "degrees"});
}

// ---------------------------------------------------------------------------------------------------------------------

Result<const Atmosphere*> AtmosphereOf(const World& world, Entity entity)
{
	if (const Atmosphere* atmosphere = world.TryGet<Atmosphere>(entity))
		return atmosphere;
	return Error{std::format("\"{}\" has no Atmosphere", world.NameOf(entity))};
}

// Null on a day on which the sun does not cross the horizon.
Json WhenItCrosses(const Atmosphere& atmosphere, bool isAfternoon)
{
	Atmosphere then = atmosphere;
	then.Time = TimeOfSun(atmosphere, 0, isAfternoon);
	return std::abs(HeavensOf(then).SunHeight) < 0.1f ? Json(then.Time) : Json();
}

Result<Json> ReadAtmosphere(const World& world, const AtmosphereArguments& arguments)
{
	const Entity entity = world.Find(arguments.Entity);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", arguments.Entity.ToText())};
	const Result<const Atmosphere*> found = AtmosphereOf(world, entity);
	if (!found)
		return found.GetError();
	const Atmosphere& atmosphere = **found;
	DaylightMaker maker;
	const Daylight& light = maker.Of(atmosphere);
	const Heavens& at = light.At;

	const bool isSun = light.ToLight == at.ToSun, isLit = light.Light != vec3(0);
	return Json::MakeObject({
		{"Time", atmosphere.Time},
		{"Sun",
			Json::MakeObject({{"Height", at.SunHeight}, {"Bearing", at.SunBearing}, {"Direction", ToJson(at.ToSun)}})},
		{"Moon",
			Json::MakeObject({{"Height", at.MoonHeight}, {"Bearing", at.MoonBearing}, {"Direction", ToJson(at.ToMoon)},
				{"Lit", at.MoonLit}, {"Phase", at.MoonPhase}, {"Behind", at.MoonBehind}})},
		{"Sunrise", WhenItCrosses(atmosphere, false)},
		{"Noon", TimeOfSun(atmosphere, 90, true)},
		{"Sunset", WhenItCrosses(atmosphere, true)},
		{"Light", Json::MakeObject({{"From", isLit ? Json(isSun ? "Sun" : "Moon") : Json()},
					  {"Color", ToJson(light.Light)}, {"FromSky", ToJson(light.FromSky)}})},
	});
}

Result<Json> SetSun(EditContext& edit, const SetSunArguments& arguments)
{
	const Result<Entity> entity = edit.Find(arguments.Entity);
	if (!entity)
		return entity.GetError();
	const Result<const Atmosphere*> found = AtmosphereOf(edit.Scene(), *entity);
	if (!found)
		return found.GetError();
	Atmosphere atmosphere = **found;
	const auto heightAt = [&](float wanted)
	{
		atmosphere.Time = TimeOfSun(atmosphere, wanted, arguments.IsAfternoon);
		return HeavensOf(atmosphere).SunHeight;
	};
	if (std::abs(heightAt(arguments.Height) - arguments.Height) > 0.1f)
	{
		const float lowest = heightAt(-90), highest = heightAt(90);
		return Error{std::format(
			"the sun does not stand {} degrees high at a latitude of {} on {:04}-{:02}-{:02}: it "
			"goes from {:.1f} to {:.1f} degrees there. Another Latitude, Month or Day changes that",
			arguments.Height, atmosphere.Latitude, atmosphere.Year, atmosphere.Month, atmosphere.Day, lowest, highest)};
	}
	Json values = Json::MakeObject({{"Time", atmosphere.Time}});
	if (arguments.TurnsNorth)
	{
		// Kept from -180 to 180: a sum of turns would read badly.
		const float north = HeavensOf(atmosphere).SunBearing + arguments.Turn;
		values.Set("North", north - 360 * std::floor(north / 360 + 0.5f));
	}
	if (const Result<void> set = edit.SetFields(*entity, "Atmosphere", values); !set)
		return set.GetError();
	return values;
}

} // namespace

void AddAtmosphereCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<AtmosphereArguments>(
		{"Atmosphere.Read", "Read atmosphere",
			"Where sun and moon stand at the atmosphere's time, and what light comes from them. Height is in degrees "
			"above the horizon, Bearing in degrees from north by east, Direction points to it in the world. Lit says "
			"how much of the moon's face is. Sunrise, Noon and Sunset are hours of that day, null if the sun does not "
			"rise or set. Light tells From what the light with the shadows comes, Sun, Moon or null, its Color in lux, "
			"and what falls FromSky on level ground."},
		[&](const AtmosphereArguments& arguments) { return ReadAtmosphere(session.Shown(), arguments); });
	commands.AddEdit<SetSunArguments>(
		{"Atmosphere.SetSun", "Place the sun",
			"Sets the Time at which the sun stands so high on the atmosphere's date, as in {\"Height\": 4} for a low "
			"evening sun, and returns it. Where the sun is then comes from the place and the date; TurnsNorth turns "
			"the whole sky so that it stands where Turn says."},
		SetSun);
}

} // namespace Engine::Editor
