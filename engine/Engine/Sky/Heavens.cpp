#include "Engine/Sky/Heavens.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>

namespace Engine
{

namespace
{

constexpr double s_Pi = std::numbers::pi, s_Radians = s_Pi / 180;

double Wrap(double value, double around)
{
	return value - around * std::floor(value / around);
}

double SineOf(double degrees)
{
	return std::sin(Wrap(degrees, 360) * s_Radians);
}

struct Place // Among the stars, in radians.
{
	double Ascension = 0;
	double Declination = 0;
};

Place FromEcliptic(double longitude, double latitude, double tilt)
{
	const double x = std::cos(latitude) * std::cos(longitude);
	const double y = std::cos(tilt) * std::cos(latitude) * std::sin(longitude) - std::sin(tilt) * std::sin(latitude);
	const double z = std::sin(tilt) * std::cos(latitude) * std::sin(longitude) + std::cos(tilt) * std::sin(latitude);
	return {std::atan2(y, x), std::asin(std::clamp(z, -1.0, 1.0))};
}

struct Sighting // From the ground, in degrees.
{
	float Height = 0;
	float Bearing = 0;
};

// hourAngle: how far west of south it has turned.
Sighting SeenFrom(double latitude, double hourAngle, double declination)
{
	const double sineOfHeight =
		std::sin(latitude) * std::sin(declination) + std::cos(latitude) * std::cos(declination) * std::cos(hourAngle);
	const double bearing = std::atan2(-std::cos(declination) * std::sin(hourAngle),
		std::sin(declination) * std::cos(latitude) - std::cos(declination) * std::sin(latitude) * std::cos(hourAngle));
	return {static_cast<float>(std::asin(std::clamp(sineOfHeight, -1.0, 1.0)) / s_Radians),
		static_cast<float>(Wrap(bearing / s_Radians, 360))};
}

} // namespace

double DaysSince2000(const Atmosphere& atmosphere)
{
	using namespace std::chrono;
	const sys_days day = year(atmosphere.Year) / atmosphere.Month / atmosphere.Day;
	return static_cast<double>((day - sys_days(year(2000) / 1 / 1)).count()) - 0.5 + atmosphere.Time / 24;
}

vec3 DirectionInSky(float height, float bearing, float north)
{
	const float up = glm::radians(height), turn = glm::radians(bearing - north);
	return {std::sin(turn) * std::cos(up), std::sin(up), -std::cos(turn) * std::cos(up)};
}

Heavens HeavensOf(const Atmosphere& atmosphere)
{
	const double days = DaysSince2000(atmosphere), latitude = static_cast<double>(atmosphere.Latitude) * s_Radians;
	const double tilt = (23.439 - 4e-7 * days) * s_Radians;

	const double mean = 280.460 + 0.9856474 * days, anomaly = 357.528 + 0.9856003 * days;
	const double sunLongitude = (mean + 1.915 * SineOf(anomaly) + 0.020 * SineOf(2 * anomaly)) * s_Radians;
	const Place sun = FromEcliptic(sunLongitude, 0, tilt);
	double lead = Wrap(mean, 360) * s_Radians - sun.Ascension; // Of the sundial over the clock.
	lead -= 2 * s_Pi * std::floor(lead / (2 * s_Pi) + 0.5);
	const double hourAngle = (atmosphere.Time - 12) * s_Pi / 12 + lead;

	double moonLongitude, moonLatitude;
	if (atmosphere.MoonFollowsDate)
	{
		const double t = days / 36525;
		moonLongitude =
			(218.32 + 481267.881 * t + 6.29 * SineOf(135.0 + 477198.87 * t) - 1.27 * SineOf(259.3 - 413335.36 * t) +
				0.66 * SineOf(235.7 + 890534.22 * t) + 0.21 * SineOf(269.9 + 954397.74 * t) -
				0.19 * SineOf(357.5 + 35999.05 * t) - 0.11 * SineOf(186.5 + 966404.03 * t)) *
			s_Radians;
		moonLatitude = (5.13 * SineOf(93.3 + 483202.02 * t) + 0.28 * SineOf(228.2 + 960400.89 * t) -
						   0.28 * SineOf(318.3 + 6003.15 * t) - 0.17 * SineOf(217.6 - 407332.21 * t)) *
					   s_Radians;
	}
	else // As far along its way as the phase says, and as far beside the sun's as it is there.
	{
		moonLongitude = sunLongitude + 2 * s_Pi * static_cast<double>(atmosphere.MoonPhase);
		moonLatitude = 5.13 * s_Radians * std::sin(moonLongitude - (125.04 - 0.0529538 * days) * s_Radians);
	}
	const Place moon = FromEcliptic(moonLongitude, moonLatitude, tilt);

	Heavens heavens;
	heavens.Declination = static_cast<float>(sun.Declination / s_Radians);
	heavens.EquationOfTime = static_cast<float>(lead * 720 / s_Pi);
	const Sighting sunSeen = SeenFrom(latitude, hourAngle, sun.Declination);
	heavens.SunHeight = sunSeen.Height;
	heavens.SunBearing = sunSeen.Bearing;
	heavens.ToSun = DirectionInSky(sunSeen.Height, sunSeen.Bearing, atmosphere.North);
	const double sidereal = hourAngle + sun.Ascension;
	const Sighting moonSeen = SeenFrom(latitude, sidereal - moon.Ascension, moon.Declination);
	heavens.MoonHeight = moonSeen.Height;
	heavens.MoonBearing = moonSeen.Bearing;
	heavens.ToMoon = DirectionInSky(moonSeen.Height, moonSeen.Bearing, atmosphere.North);
	heavens.MoonLit = 0.5f * (1 - glm::dot(heavens.ToSun, heavens.ToMoon));

	const Sighting spring = SeenFrom(latitude, sidereal, 0), sixHoursOn = SeenFrom(latitude, sidereal - s_Pi / 2, 0);
	heavens.StarsX = DirectionInSky(spring.Height, spring.Bearing, atmosphere.North);
	heavens.StarsY = DirectionInSky(sixHoursOn.Height, sixHoursOn.Bearing, atmosphere.North);
	heavens.StarsZ = DirectionInSky(atmosphere.Latitude, 0, atmosphere.North);
	return heavens;
}

double TimeOfSun(const Atmosphere& atmosphere, float height, bool isAfternoon)
{
	Atmosphere then = atmosphere;
	then.Time = isAfternoon ? 18 : 6;
	const double latitude = static_cast<double>(atmosphere.Latitude) * s_Radians;
	for (int i = 0; i < 4; i++) // Again, because its declination changes a little with the hour.
	{
		const Heavens heavens = HeavensOf(then);
		const double declination = static_cast<double>(heavens.Declination) * s_Radians;
		const double across = std::cos(latitude) * std::cos(declination);
		const double missing =
			std::sin(static_cast<double>(height) * s_Radians) - std::sin(latitude) * std::sin(declination);
		// At a pole it keeps its height all day.
		const double cosine = across > 1e-6 ? missing / across : (missing > 0 ? 1.0 : -1.0);
		const double fromNoon = std::acos(std::clamp(cosine, -1.0, 1.0)) / s_Pi * 12;
		const double noon = 12 - static_cast<double>(heavens.EquationOfTime) / 60;
		then.Time = std::clamp(noon + (isAfternoon ? fromNoon : -fromNoon), 0.0, 24.0);
	}
	return then.Time;
}

} // namespace Engine
