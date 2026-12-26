#pragma once
// Where sun, moon and stars stand, by the short formulas of the Astronomical Almanac: the sun to a hundredth of a
// degree, the moon to a third of one. Bearings are degrees from north by east. Air bends light near the horizon by up
// to half a degree; that is left out, so the sun sets some minutes earlier than it is seen to.
#include "Engine/Sky/Atmosphere.h"

namespace Engine
{

struct Heavens
{
	vec3 ToSun{0, 1, 0}; // In the world, one long.
	vec3 ToMoon{0, -1, 0};
	float SunHeight = 90; // Degrees above the horizon.
	float SunBearing = 0;
	float MoonHeight = -90;
	float MoonBearing = 0;
	float MoonLit = 0;    // How much of its face, 0 to 1.
	float MoonPhase = 0;  // As that of an Atmosphere, whether it was set there or comes of the date.
	float MoonBehind = 0; // The same.
	// From where its light comes: the sun, or wherever that would have to be for a phase that somebody has set.
	vec3 MoonLitFrom{0, 1, 0};
	float Declination = 0;    // Of the sun: degrees north of the equator.
	float EquationOfTime = 0; // How many minutes a sundial is ahead of the clock.
	vec3 StarsX{1, 0, 0};     // The axes between which the stars stand still, in the world: to the spring point,
	vec3 StarsY{0, 1, 0};
	vec3 StarsZ{0, 0, 1}; // and to the pole in the north.
};
Heavens HeavensOf(const Atmosphere& atmosphere);

double DaysSince2000(const Atmosphere& atmosphere); // Since noon of its first day.

// The hour of that day at which the sun stands so high, before noon or after. Where it never does: noon or midnight,
// whichever is nearer to it.
double TimeOfSun(const Atmosphere& atmosphere, float height, bool isAfternoon);

// The same sky with the sun in this direction, of any length. The clock goes there, on the same side of noon, and north
// turns; the place moves only as far as it must for the sun to stand so high or so low on that day.
Atmosphere WithSunAt(const Atmosphere& atmosphere, vec3 toSun);

vec3 DirectionInSky(float height, float bearing, float north);

} // namespace Engine
