#include "Engine/Sky/Atmosphere.h"

#include "Engine/World/World.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>

namespace Engine
{

static std::chrono::year_month_day DateOf(const Atmosphere& atmosphere)
{
	return std::chrono::year(atmosphere.Year) / atmosphere.Month / atmosphere.Day;
}

void Describe(StructBuilder<Atmosphere>& type)
{
	type.Name("Atmosphere")
		.Version(2)
		.Note("A sky from a place, a date and a time: sun, moon, stars, thin clouds and haze, and all light that comes "
			  "from them. It takes the place of a DirectionalLight and a Sky. A scene needs only one");
	type.Upgrade(1,
		[](Json& fields) // In version 1 the phase said where the moon stands as well.
		{
			if (const Json* phase = fields.Find("MoonPhase"); phase && phase->IsNumber())
				fields.Set("MoonBehind", 360 * phase->AsReal());
		});
	type.Field("Time", &Atmosphere::Time,
		{.Note = "Of the day, by the sun of the place: at 12 it stands about at its highest",
			.Unit = "hours",
			.Min = 0,
			.Max = 24});
	type.Field("Speed", &Atmosphere::Speed,
		{.Note = "How many minutes of the day pass in a second while the game runs. 0: the time stands still; 0.0167: "
				 "as in the world outside",
			.Unit = "min/s",
			.Min = -1440,
			.Max = 1440});
	type.Field("Year", &Atmosphere::Year, {.Note = "The moon is right from 1900 to 2100", .Min = 1, .Max = 9999});
	type.Field("Month", &Atmosphere::Month, {.Min = 1, .Max = 12});
	type.Field("Day", &Atmosphere::Day, {.Note = "Of the month", .Min = 1, .Max = 31});
	type.Field("Latitude", &Atmosphere::Latitude,
		{.Note = "How far north of the equator the place is; south of it: below 0. With the date it decides how high "
				 "the sun gets and how long the day is",
			.Unit = "degrees",
			.Min = -90,
			.Max = 90});
	type.Field("North", &Atmosphere::North,
		{.Note = "Where north is, around the vertical, counter-clockwise from above. 0: along -Z, so that the sun "
				 "rises toward +X",
			.Unit = "degrees"});

	type.Field("Air", &Atmosphere::Air,
		{.Note = "How dense the clear air is. More: a deeper blue and redder evenings", .Min = 0, .Max = 8});
	type.Field("Haze", &Atmosphere::Haze,
		{.Note = "Dust and droplets. More: a pale horizon, a glow around the sun, and less to see of what is far away. "
				 "0.1: the air of high mountains; 1: a clear day, on which one sees 60 km; 5: a hazy one, 16 km; 30: "
				 "mist, 3 km. For fog raise Distance too: 30 and a Distance of 20 leave 150 m",
			.Min = 0,
			.Max = 30});
	type.Field("HazeColor", &Atmosphere::HazeColor, {.Note = "Linear", .Min = 0, .Max = 1, .IsColor = true});
	type.Field("HazeGlow", &Atmosphere::HazeGlow,
		{.Note = "How closely the glow keeps to the sun. 0: the haze is as bright all round", .Min = 0, .Max = 0.95});
	type.Field(
		"Ozone", &Atmosphere::Ozone, {.Note = "It keeps the sky above blue when the sun is down", .Min = 0, .Max = 8});
	type.Field("Distance", &Atmosphere::Distance,
		{.Note = "How much air lies between here and what is far away, against how much there would be. More makes a "
				 "small landscape look large. The sky stays as it is",
			.Min = 0,
			.Max = 1000});
	type.Field("GroundColor", &Atmosphere::GroundColor,
		{.Note = "Linear. Of the ground beyond the scene: seen below the horizon, and in the light that comes from "
				 "below",
			.Min = 0,
			.Max = 1,
			.IsColor = true});

	type.Field("SunIntensity", &Atmosphere::SunIntensity,
		{.Note = "Of sunlight before it comes through the air. All else follows: the sky, the moon and the night",
			.Unit = "lux",
			.Min = 0});
	type.Field("SunSize", &Atmosphere::SunSize, {.Note = "Against its real one", .Min = 0.1, .Max = 50});
	type.Field("MoonIntensity", &Atmosphere::MoonIntensity,
		{.Note = "Of moonlight, against how strong it is by the moon's phase", .Min = 0, .Max = 100});
	type.Field("MoonSize", &Atmosphere::MoonSize, {.Note = "Against its real one", .Min = 0.1, .Max = 50});
	type.Field("MoonFollowsDate", &Atmosphere::MoonFollowsDate,
		{.Note = "The moon stands where it really does on that date, lit as it is then. If not, MoonPhase and "
				 "MoonBehind "
				 "say it"});
	type.Field("MoonPhase", &Atmosphere::MoonPhase,
		{.Note = "How much of its face lies in shadow. 0: all, 0.12: all but a crescent, 0.25: one half, 0.5: nothing, "
				 "0.75: the other half, 1: all again",
			.Min = 0,
			.Max = 1,
			.GoesWith = "MoonFollowsDate: false"});
	type.Field("MoonBehind", &Atmosphere::MoonBehind,
		{.Note = "How far the moon is behind the sun on its way. 0: beside it, up by day; 90: up in the evening; 180: "
				 "opposite, up all night; 270: up in the morning",
			.Unit = "degrees",
			.Min = 0,
			.Max = 360,
			.GoesWith = "MoonFollowsDate: false"});
	type.Field("Stars", &Atmosphere::Stars, {.Note = "How bright they are. 0: none", .Min = 0, .Max = 20});
	type.Field("MilkyWay", &Atmosphere::MilkyWay, {.Note = "How bright it is. 0: none", .Min = 0, .Max = 20});
	type.Field("Clouds", &Atmosphere::Clouds,
		{.Note = "Thin ones, high up: how much of the sky they cover. They move with the time", .Min = 0, .Max = 1});

	type.Field("Color", &Atmosphere::Color,
		{.Note = "Linear. All light from the sky is multiplied with it", .Min = 0, .IsColor = true});
	type.Field("Adaptation", &Atmosphere::Adaptation,
		{.Note = "How far the eye is used to the light of the hour. 1: a moonlit night is dim but can be seen, so "
				 "PostEffects needs no other Exposure for it, and lamps outshine the moon. 0: as bright as it is, less "
				 "than a hundred thousandth of the day",
			.Min = 0,
			.Max = 1});
	type.Field("CastsShadows", &Atmosphere::CastsShadows, {.Note = "Of the sun, or the moon at night"});
	type.Field("ShadowSoftness", &Atmosphere::ShadowSoftness,
		{.Note = "How far the edge of a shadow is blurred", .Unit = "m", .Min = 0, .Max = 1});
	type.Field("ShadowDistance", &Atmosphere::ShadowDistance,
		{.Note = "Beyond it there are no shadows from the sky. Less makes the near ones sharper",
			.Unit = "m",
			.Min = 1,
			.Max = 10000});
	type.Check(
		[](const Atmosphere& atmosphere) -> Result<void>
		{
			if (DateOf(atmosphere).ok())
				return {};
			const auto last = std::chrono::year(atmosphere.Year) / atmosphere.Month / std::chrono::last;
			return Error{std::format("Day must be from 1 to {} in month {} of {}", static_cast<unsigned>(last.day()),
				atmosphere.Month, atmosphere.Year)};
		});
}

void MoveClock(Atmosphere& atmosphere, double seconds)
{
	const double time = atmosphere.Time + atmosphere.Speed * seconds / 60, days = std::floor(time / 24);
	atmosphere.Time = std::clamp(time - days * 24, 0.0, 24.0);
	if (days == 0)
		return;
	const std::chrono::year_month_day date =
		std::chrono::sys_days(DateOf(atmosphere)) + std::chrono::days(static_cast<int>(days));
	const int year = static_cast<int>(date.year());
	if (year < 1 || year > 9999)
		return;
	atmosphere.Year = year;
	atmosphere.Month = static_cast<int>(static_cast<unsigned>(date.month()));
	atmosphere.Day = static_cast<int>(static_cast<unsigned>(date.day()));
}

void MoveClocks(World& world, double seconds)
{
	world.Each<Atmosphere>(
		[&](Entity, Atmosphere& atmosphere)
		{
			if (atmosphere.Speed != 0)
				MoveClock(atmosphere, seconds);
		});
}

} // namespace Engine
