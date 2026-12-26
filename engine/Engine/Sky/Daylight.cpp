#include "Engine/Sky/Daylight.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>

namespace Engine
{

static constexpr float s_Pi = std::numbers::pi_v<float>;
// All for a sun of 1 above the air.
static constexpr float s_FullMoon = 2.4e-6f;
static constexpr vec3 s_MoonColor{0.66f, 0.88f, 1.32f}; // Bluish, as eyes that are used to the dark see it.
static constexpr vec3 s_NightGlow{0.95e-8f, 1.6e-8f, 2.6e-8f};
// How much of its light the sky is drawn with at night: less than falls from it on things, or a sky to which the eye is
// used would look like one of the day, and moonlight would drown the stars.
static constexpr float s_MoonInAir = 0.24f, s_GlowInAir = 0.42f;
static constexpr float s_Noon = 0.24f; // How bright a scene is then.

static float Luminance(const vec3& color)
{
	return glm::dot(color, vec3(0.2126f, 0.7152f, 0.0722f));
}

float ShownBrightness(float light)
{
	// By how many powers of ten it is below noon: full through the day, two thirds with the sun on the horizon, a
	// quarter at the end of twilight, and a night in which one can still see where one goes.
	static constexpr float Points[][2] = {{-9, 0.06f}, {-7.2f, 0.10f}, {-5.8f, 0.24f}, {-4.4f, 0.37f}, {-3, 0.53f},
		{-1.9f, 0.72f}, {-0.9f, 0.92f}, {0, 1}, {1, 1.02f}};
	constexpr size_t Last = std::size(Points) - 1;
	const float at = std::clamp(std::log10(std::max(light, 1e-12f)), Points[0][0], Points[Last][0]);
	size_t i = 0;
	while (i + 1 < Last && at > Points[i + 1][0])
		i++;
	// A curve through the points that has no corners and never turns back (Fritsch and Carlson 1980).
	const auto rise = [](size_t from)
	{ return (Points[from + 1][1] - Points[from][1]) / (Points[from + 1][0] - Points[from][0]); };
	const auto slope = [&](size_t point)
	{
		if (point == 0 || point == Last)
			return rise(std::min(point, Last - 1));
		const float before = rise(point - 1), after = rise(point);
		return 2 * before * after / (before + after);
	};
	const float width = Points[i + 1][0] - Points[i][0], t = (at - Points[i][0]) / width;
	const float squared = t * t, cubed = squared * t;
	return (2 * cubed - 3 * squared + 1) * Points[i][1] + (cubed - 2 * squared + t) * width * slope(i) +
		   (3 * squared - 2 * cubed) * Points[i + 1][1] + (cubed - squared) * width * slope(i + 1);
}

const Daylight& DaylightMaker::Of(const Atmosphere& atmosphere)
{
	if (m_IsMade && m_MadeFor == atmosphere)
		return m_Light;
	m_IsMade = true;
	m_MadeFor = atmosphere;
	m_Air.Set(MixOf(atmosphere));
	m_Light = {};
	Daylight& light = m_Light;
	light.At = HeavensOf(atmosphere);
	const Heavens& at = light.At;

	// By its phase the moon loses light faster than its lit face gets smaller (Allen 1973); here a little less so, or
	// nights of a half moon would be as dark as those without one.
	const float fromFull = glm::degrees(std::acos(std::clamp(2 * at.MoonLit - 1, -1.0f, 1.0f)));
	const float byPhase = std::pow(10.0f, -0.24f * (0.026f * fromFull + 4e-9f * std::pow(fromFull, 4.0f)));
	const vec3 moon = s_MoonColor * (s_FullMoon * atmosphere.MoonIntensity * byPhase);
	const vec3 sunHere = m_Air.Through(0, at.ToSun.y), moonHere = m_Air.Through(0, at.ToMoon.y) * moon;
	const vec3 sunInAir = m_Air.FromSky(at.ToSun.y), moonInAir = m_Air.FromSky(at.ToMoon.y) * moon;
	const vec3 fromSky = sunInAir + moonInAir + s_NightGlow * s_Pi;

	// --- the eye ---

	// On what stands and what lies. The sky counts for more than it gives, or the shade would become far brighter while
	// the last sunlight goes. As it is, it gets twice as bright from the afternoon to sunset, and darker from then on.
	const auto falls = [](const vec3& strength, float up) { return Luminance(strength) * std::max(up, 0.65f); };
	const float brightness =
		(falls(sunHere, at.ToSun.y) + falls(moonHere, at.ToMoon.y) + 3.5f * Luminance(fromSky)) / (1.35f * s_Pi);
	const float shown = ShownBrightness(brightness / s_Noon);
	const float gain = shown * s_Noon / std::max(brightness, 1e-12f);
	light.Gain = std::pow(gain, atmosphere.Adaptation);
	light.Dimming = light.Gain / gain;

	// --- what falls on the scene ---

	const vec3 all = atmosphere.Color * atmosphere.SunIntensity;
	// It goes within the last two degrees, not in the few minutes in which the disc sets.
	const auto last = [](float up) { return glm::smoothstep(-0.005f, 0.032f, up); };
	light.Sun = sunHere * all * (light.Gain * last(at.ToSun.y));
	light.Moon = moonHere * all * (light.Gain * last(at.ToMoon.y));
	light.FromSky = fromSky * all * light.Gain;
	const float sunStrength = Luminance(light.Sun), moonStrength = Luminance(light.Moon);
	const bool isSun = sunStrength >= moonStrength;
	light.ToLight = isSun ? at.ToSun : at.ToMoon;
	const float weaker = std::min(sunStrength, moonStrength), stronger = std::max(sunStrength, moonStrength);
	light.Light = (isSun ? light.Sun : light.Moon) * (stronger > 0 ? 1 - weaker / stronger : 0.0f);

	// --- for the card ---

	Shaders::SkyMoment& moment = light.Moment;
	const vec3 drawn = all * gain;
	moment.Air = m_Air.Mix();
	moment.ToSun = at.ToSun;
	moment.SunTurn = std::atan2(at.ToSun.x, at.ToSun.z);
	moment.SunLight = drawn;
	moment.ToMoon = at.ToMoon;
	moment.MoonLitFrom = at.MoonLitFrom;
	moment.MoonLight = moon * s_MoonInAir * drawn;
	// Near the horizon both look larger than they are, to the eye though not to a camera.
	const auto looks = [](float height) { return 1 + 0.7f * std::exp(-std::max(height, 0.0f) / 7); };
	moment.SunRadius = glm::radians(0.2666f) * atmosphere.SunSize * looks(at.SunHeight);
	moment.MoonRadius = glm::radians(0.2590f) * atmosphere.MoonSize * looks(at.MoonHeight);
	moment.Starlight = std::clamp(gain / 4.5e4f, 0.0f, 1.0f);
	moment.NightGlow = s_NightGlow * s_GlowInAir * drawn;
	moment.Shown = shown * atmosphere.SunIntensity / 4;
	const vec3 onGround = fromSky + sunHere * std::max(at.ToSun.y, 0.0f) + moonHere * std::max(at.ToMoon.y, 0.0f);
	moment.GroundLight = onGround * drawn * atmosphere.GroundColor / s_Pi;
	moment.Clouds = atmosphere.Clouds;
	moment.CloudLight =
		(m_Air.Through(9, at.ToSun.y) + m_Air.Through(9, at.ToMoon.y) * moon * s_MoonInAir) * drawn / s_Pi;
	moment.SkyOnThings =
		Luminance(fromSky) / Luminance(sunInAir + moonInAir * s_MoonInAir + s_NightGlow * (s_GlowInAir * s_Pi));
	// Beside a sun that has just set the sky is a hundred times as bright as the ground: all white in a picture, though
	// the eye still sees its colours.
	moment.Brightest = 1.6f * moment.Shown;
	// Some fifty kilometres an hour, counted in heights of theirs. After a thousand their pattern begins again.
	moment.CloudDrift = static_cast<float>(std::fmod(DaysSince2000(atmosphere) * 24 * 6, 1000.0));
	moment.StarsX = at.StarsX;
	moment.Stars = atmosphere.Stars;
	moment.StarsY = at.StarsY;
	moment.MilkyWay = atmosphere.MilkyWay;
	moment.StarsZ = at.StarsZ;
	// Past white while it stands high, and dim enough low down to be looked at.
	moment.SunDisc = (3 + 25 * std::clamp(at.ToSun.y * 4, 0.0f, 1.0f)) * moment.Shown;
	return m_Light;
}

} // namespace Engine
