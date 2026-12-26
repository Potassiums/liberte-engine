#include "Engine/Core/Json.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Sky/Atmosphere.h"
#include "Engine/Sky/Daylight.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace Engine;
using doctest::Approx;

namespace
{

Atmosphere On(int year, int month, int day, double time, float latitude = 45)
{
	Atmosphere atmosphere;
	atmosphere.Time = time;
	atmosphere.Year = year;
	atmosphere.Month = month;
	atmosphere.Day = day;
	atmosphere.Latitude = latitude;
	return atmosphere;
}

float DegreesBetween(const vec3& a, const vec3& b)
{
	return glm::degrees(std::acos(std::clamp(glm::dot(a, b), -1.0f, 1.0f)));
}

float Bright(const vec3& color)
{
	return glm::dot(color, vec3(0.2126f, 0.7152f, 0.0722f));
}

// For how many hours it stands above the horizon.
double DayLength(const Atmosphere& atmosphere)
{
	return TimeOfSun(atmosphere, 0, true) - TimeOfSun(atmosphere, 0, false);
}

} // namespace

TEST_SUITE_BEGIN("Sky");

TEST_CASE("The sun stands where the almanac says")
{
	CHECK_EQ(HeavensOf(On(2026, 6, 21, 12)).Declination, Approx(23.44).epsilon(0.001));
	CHECK_EQ(HeavensOf(On(2026, 12, 21, 12)).Declination, Approx(-23.44).epsilon(0.001));
	CHECK_LT(std::abs(HeavensOf(On(2026, 3, 20, 14.77)).Declination), 0.02f); // The equinox.
	CHECK_LT(std::abs(HeavensOf(On(2026, 2, 11, 12)).EquationOfTime + 14.2f), 0.2f);
	CHECK_LT(std::abs(HeavensOf(On(2026, 11, 3, 12)).EquationOfTime - 16.4f), 0.2f);

	CHECK_EQ(DayLength(On(2026, 6, 21, 12, 41)), Approx(14.95).epsilon(0.002));
	CHECK_EQ(DayLength(On(2026, 12, 21, 12, 41)), Approx(9.05).epsilon(0.002));
	CHECK_EQ(DayLength(On(2026, 12, 21, 12, -41)), Approx(14.95).epsilon(0.002));
	CHECK_GT(HeavensOf(On(2026, 6, 21, 0, 75)).SunHeight, 7);
	CHECK_LT(HeavensOf(On(2026, 12, 21, 12, 75)).SunHeight, -7);
	CHECK_GT(HeavensOf(On(2026, 3, 20, 12.12, 0)).SunHeight, 89);

	Atmosphere low = On(2026, 9, 1, 0);
	for (const float height : {-12.0f, 0.0f, 25.0f})
		for (const bool isAfternoon : {false, true})
		{
			low.Time = TimeOfSun(low, height, isAfternoon);
			CHECK_LT(std::abs(HeavensOf(low).SunHeight - height), 0.02f);
			CHECK_EQ(low.Time > 12, isAfternoon);
		}
}

TEST_CASE("The sun rises in the east, wherever north is")
{
	// On an equinox: up at six right in the east, and at noon in the south, or in the north from below the equator.
	Atmosphere spring = On(2026, 3, 20, 6.125);
	CHECK_LT(DegreesBetween(HeavensOf(spring).ToSun, vec3(1, 0, 0)), 0.5f);
	spring.Time = 12.125;
	CHECK_LT(DegreesBetween(HeavensOf(spring).ToSun, glm::normalize(vec3(0, 1, 1))), 0.5f);
	spring.Latitude = -45;
	CHECK_LT(DegreesBetween(HeavensOf(spring).ToSun, glm::normalize(vec3(0, 1, -1))), 0.5f);
	// With north along -X, a quarter turn to the left, east is along -Z.
	spring.Time = 6.125;
	spring.North = 90;
	CHECK_LT(DegreesBetween(HeavensOf(spring).ToSun, vec3(0, 0, -1)), 0.5f);
	CHECK_LT(DegreesBetween(DirectionInSky(0, 0, 90), vec3(-1, 0, 0)), 0.01f);
}

TEST_CASE("The moon is new, full and in eclipse when it was")
{
	const auto apart = [](const Atmosphere& atmosphere)
	{
		const Heavens at = HeavensOf(atmosphere);
		return DegreesBetween(at.ToSun, at.ToMoon);
	};
	CHECK_LT(HeavensOf(On(2000, 1, 6, 18.23)).MoonLit, 0.004f);
	CHECK_LT(apart(On(2026, 8, 12, 17.77)), 1.3f);      // It covers the sun, as seen from Iceland.
	CHECK_GT(apart(On(2000, 1, 21, 4.73)), 180 - 0.7f); // It goes through the shadow of the Earth.
	CHECK_GT(apart(On(2025, 3, 14, 6.98)), 180 - 0.7f);
	CHECK_EQ(HeavensOf(On(2026, 6, 21, 21.9)).MoonLit, Approx(0.5).epsilon(0.05)); // Its first quarter.

	// By hand: half of it is lit, and it stands in the south when the sun sets.
	Atmosphere evening = On(2026, 3, 20, 18.12);
	evening.MoonFollowsDate = false;
	evening.MoonPhase = 0.25f;
	evening.MoonBehind = 90;
	CHECK_EQ(HeavensOf(evening).MoonLit, Approx(0.5).epsilon(0.02));
	CHECK_LT(std::abs(HeavensOf(evening).MoonBearing - 180), 10);
	evening.MoonPhase = 0.5f;
	evening.MoonBehind = 180;
	CHECK_GT(HeavensOf(evening).MoonLit, 0.99f);
	CHECK_LT(std::abs(HeavensOf(evening).MoonBearing - 90), 10); // Rising.
}

TEST_CASE("The shadow on the moon goes where one wants it, and the moon stays where it is")
{
	Atmosphere atmosphere = On(2026, 6, 21, 21.9);
	const Heavens byDate = HeavensOf(atmosphere);
	CHECK_EQ(byDate.MoonPhase, Approx(0.25).epsilon(0.1));
	CHECK_EQ(byDate.MoonLitFrom, byDate.ToSun);

	// Taken over by hand, it is as it was.
	atmosphere.MoonFollowsDate = false;
	atmosphere.MoonPhase = byDate.MoonPhase;
	atmosphere.MoonBehind = byDate.MoonBehind;
	const Heavens byHand = HeavensOf(atmosphere);
	CHECK_LT(DegreesBetween(byHand.ToMoon, byDate.ToMoon), 1);
	CHECK_LT(DegreesBetween(byHand.MoonLitFrom, byDate.ToSun), 6);
	CHECK_EQ(byHand.MoonLit, Approx(byDate.MoonLit).epsilon(0.05));

	for (int i = 0; i <= 16; i++)
	{
		atmosphere.MoonPhase = static_cast<float>(i) / 16;
		const Heavens at = HeavensOf(atmosphere);
		INFO("phase ", atmosphere.MoonPhase);
		CHECK_EQ(at.ToMoon, byHand.ToMoon);
		CHECK_EQ(glm::length(at.MoonLitFrom), Approx(1).epsilon(1e-4));
		CHECK_LT(std::abs(at.MoonLit - 0.5f * (1 - std::cos(glm::radians(360 * atmosphere.MoonPhase)))), 1e-4f);
		// It grows from the side of the sun that has just set, and is lost there last.
		const float side = glm::dot(at.MoonLitFrom, byDate.ToSun - at.ToMoon * glm::dot(byDate.ToSun, at.ToMoon));
		if (i % 8 != 0)
			CHECK_EQ(side > 0, i < 8);
	}
}

TEST_CASE("The moon of an older scene stays where its phase had put it")
{
	const auto read = [](int version, const char* fields)
	{
		Atmosphere atmosphere;
		CHECK(FromVersionedJson(TypeOf<Atmosphere>(), &atmosphere, version, *ReadJson(fields), "Atmosphere").IsOk());
		return atmosphere;
	};
	CHECK_EQ(read(1, R"({"MoonFollowsDate": false, "MoonPhase": 0.25})").MoonBehind, 90);
	CHECK_EQ(read(1, "{}").MoonBehind, 180);
	CHECK_EQ(read(2, R"({"MoonFollowsDate": false, "MoonPhase": 0.25})").MoonBehind, 180);
}

TEST_CASE("The sun can be put anywhere in the sky")
{
	int others = 0;
	for (const float latitude : {0.0f, 45.0f, 68.0f, -35.0f, 90.0f})
		for (const double time : {4.0, 10.0, 15.0, 22.0})
		{
			const Atmosphere before = On(2026, 6, 21, time, latitude);
			for (const float height : {-70.0f, -20.0f, 0.0f, 30.0f, 66.0f, 85.0f})
				for (const float bearing : {-170.0f, -60.0f, 0.0f, 100.0f})
				{
					INFO("latitude ", latitude, ", time ", time, ", height ", height, ", bearing ", bearing);
					const vec3 wanted = DirectionInSky(height, bearing, 0);
					const Atmosphere after = WithSunAt(before, wanted * 3.0f);
					CHECK_LT(DegreesBetween(HeavensOf(after).ToSun, wanted), 0.5f);
					CHECK_EQ(after.Time > 12.05, time > 12.05 && after.Time > 12.05); // At noon it can be either.
					CHECK_EQ(after.Time < 12, time < 12 && after.Time < 12);
					CHECK_EQ(after.Day, before.Day);
					Atmosphere there = before;
					there.Time = TimeOfSun(before, height, time > 12);
					const bool isReached = std::abs(HeavensOf(there).SunHeight - height) < 0.05f;
					if (isReached)
						CHECK_EQ(after.Latitude, Approx(latitude).epsilon(1e-3));
					else
						others++;
				}
			const Atmosphere same = WithSunAt(before, HeavensOf(before).ToSun);
			CHECK_LT(DegreesBetween(HeavensOf(same).ToSun, HeavensOf(before).ToSun), 0.5f);
			if (latitude != 90) // There it is as high all day, so another time and another north do as well.
			{
				CHECK_LT(std::abs(same.North), 0.6f);
				CHECK_LT(std::abs(same.Time - time), 0.05);
			}
		}
	CHECK_GT(others, 50);
	// Straight up: north stays where it was.
	Atmosphere turned = On(2026, 6, 21, 10);
	turned.North = 40;
	CHECK_EQ(WithSunAt(turned, {0, 1, 0}).North, 40);
}

TEST_CASE("The stars turn around the pole, once in four minutes less than a day")
{
	const Heavens now = HeavensOf(On(2026, 3, 20, 14.77, 50));
	CHECK_LT(DegreesBetween(now.StarsZ, DirectionInSky(50, 0, 0)), 0.01f);
	CHECK_LT(glm::distance(glm::cross(now.StarsX, now.StarsY), now.StarsZ), 1e-4f);
	CHECK_LT(DegreesBetween(now.StarsX, now.ToSun), 0.05f); // The sun is at the spring point.
	const Heavens nextDay = HeavensOf(On(2026, 3, 21, 14.77 - 0.06571, 50));
	CHECK_LT(DegreesBetween(now.StarsX, nextDay.StarsX), 0.01f);
	CHECK_GT(DegreesBetween(now.StarsX, HeavensOf(On(2026, 3, 21, 14.77, 50)).StarsX), 0.5f);
}

TEST_CASE("After midnight comes the next day, after some minutes of the game as many as Speed says")
{
	const auto after = [](Atmosphere atmosphere, float speed, double seconds)
	{
		atmosphere.Speed = speed;
		MoveClock(atmosphere, seconds);
		return atmosphere;
	};
	const auto isOn = [](const Atmosphere& atmosphere, int year, int month, int day, double time)
	{
		return atmosphere.Year == year && atmosphere.Month == month && atmosphere.Day == day &&
			   std::abs(atmosphere.Time - time) < 1e-6;
	};
	CHECK(isOn(after(On(2026, 6, 21, 10), 1, 90), 2026, 6, 21, 11.5));
	CHECK(isOn(after(On(2026, 12, 31, 23), 60, 2), 2027, 1, 1, 1));
	CHECK(isOn(after(On(2026, 1, 1, 1), -60, 2), 2025, 12, 31, 23));
	CHECK(isOn(after(On(2028, 2, 28, 23.5), 60, 1), 2028, 2, 29, 0.5));
	CHECK(isOn(after(On(2027, 2, 28, 23.5), 60, 1), 2027, 3, 1, 0.5));
	CHECK(isOn(after(On(2026, 6, 21, 12), 1440, 10), 2026, 7, 1, 12));    // Ten days at once.
	CHECK(isOn(after(On(9999, 12, 31, 23.5), 60, 1), 9999, 12, 31, 0.5)); // The calendar ends, the days do not.

	// In small steps as in large ones.
	Atmosphere small = On(2026, 6, 21, 20), large = small;
	small.Speed = large.Speed = 37;
	for (int i = 0; i < 1200; i++)
		MoveClock(small, 1.0 / 60);
	for (int i = 0; i < 50; i++)
		MoveClock(large, 0.4);
	CHECK_EQ(small.Day, 22);
	CHECK_EQ(large.Day, 22);
	CHECK_EQ(small.Time, Approx(large.Time).epsilon(1e-9));
}

TEST_CASE("The air gives no light of its own, and half of what it takes from the sun comes down")
{
	Atmosphere clear;
	clear.Haze = 0;
	clear.GroundColor = vec3(0);
	clear.Ozone = 0;
	Air air;
	air.Set(MixOf(clear));
	for (const float up : {0.3f, 0.6f, 0.95f})
		for (int i = 0; i < 3; i++)
		{
			const float direct = air.Through(0, up)[i] * up, sky = air.FromSky(up)[i];
			CHECK_LT(direct + sky, up);
			CHECK_EQ(sky, Approx((up - direct) * 0.5f).epsilon(0.15));
		}
	// Nothing at all in the way.
	clear.Air = 0;
	air.Set(MixOf(clear));
	CHECK_GT(air.Through(0, 0.2f).b, 0.999f);
	CHECK_LT(air.FromSky(0.5f).b, 1e-4f);
}

TEST_CASE("The sky is blue at noon and at dusk, the low sun red")
{
	Atmosphere atmosphere;
	Air air;
	air.Set(MixOf(atmosphere));
	const vec3 up(0, 1, 0);
	const auto sun = [](float height) { return DirectionInSky(height, 90, 0); };
	const vec3 noon = air.SkyIn(up, sun(50), 40, 0.8f), dusk = air.SkyIn(up, sun(-5), 40, 0.8f),
			   low = air.Through(0, sun(3).y);
	CHECK_GT(noon.b, 2.5f * noon.r);
	CHECK_GT(noon.g, noon.r);
	CHECK_GT(low.r, 3 * low.b);
	CHECK_GT(low.r, low.g);
	CHECK_GT(dusk.b, 1.8f * dusk.r);
	CHECK_GT(dusk.g, dusk.r); // Blue, not violet.
	// That is the work of the ozone.
	atmosphere.Ozone = 0;
	air.Set(MixOf(atmosphere));
	const vec3 without = air.SkyIn(up, sun(-5), 40, 0.8f);
	CHECK_LT(without.b / without.r, 0.6f * dusk.b / dusk.r);
}

TEST_CASE("One sees as far through the haze as its note says")
{
	// What is black fades from sight where a fiftieth of its darkness is left (Koschmieder 1924).
	const auto sight = [](float haze)
	{
		Atmosphere atmosphere;
		atmosphere.Haze = haze;
		return 3.912f / Shaders::AirAt(MixOf(atmosphere), 0).Loss.g;
	};
	CHECK_EQ(sight(1), Approx(60).epsilon(0.15));
	CHECK_EQ(sight(5), Approx(16).epsilon(0.1));
	CHECK_EQ(sight(30), Approx(3).epsilon(0.1));
}

TEST_CASE("The light changes without a jump through whole days, also from the sun to the moon")
{
	// The greatest changes from one step of the time to the next. In steps a quarter as long they are a quarter as
	// large, but a jump would stay as it is.
	struct Changes
	{
		float Sky = 0, Light = 0, LightWhenOther = 0;
		int Others = 0;
	};
	DaylightMaker maker;
	const auto throughDay = [&](Atmosphere atmosphere, int stepsOfHour)
	{
		Changes changes;
		atmosphere.Speed = 60;
		Daylight before = maker.Of(atmosphere);
		for (int i = 0; i < 25 * stepsOfHour; i++) // Past midnight.
		{
			MoveClock(atmosphere, 1.0 / stepsOfHour);
			const Daylight& now = maker.Of(atmosphere);
			const float light = Bright(now.Light), last = Bright(before.Light);
			changes.Sky = std::max(changes.Sky, std::abs(Bright(now.FromSky) - Bright(before.FromSky)));
			changes.Light = std::max(changes.Light, std::abs(light - last));
			if (DegreesBetween(now.ToLight, before.ToLight) > 1) // The other of the two.
			{
				changes.Others++;
				changes.LightWhenOther = std::max({changes.LightWhenOther, light, last});
			}
			before = now;
		}
		return changes;
	};
	int others = 0;
	for (const float latitude : {0.0f, 45.0f, 68.0f, -35.0f})
		for (const int month : {3, 6, 12})
		{
			Atmosphere atmosphere = On(2026, month, 20, 0, latitude);
			atmosphere.MoonFollowsDate = false;
			atmosphere.MoonPhase = month == 6 ? 0.3f : 0.5f;
			atmosphere.MoonBehind = 360 * atmosphere.MoonPhase;
			const Changes coarse = throughDay(atmosphere, 60), fine = throughDay(atmosphere, 240);
			INFO("latitude ", latitude, ", month ", month);
			CHECK_LT(fine.Sky, 0.35f * coarse.Sky);
			CHECK_LT(fine.Light, 0.35f * coarse.Light);
			CHECK_LT(fine.LightWhenOther, 0.01f); // Of about 3 lux at noon.
			others += fine.Others;
		}
	CHECK_GE(others, 20);
}

TEST_CASE("Days are brighter than nights, and nights with a moon than those without")
{
	DaylightMaker maker;
	Atmosphere atmosphere = On(2026, 3, 20, 12);
	atmosphere.MoonFollowsDate = false;
	const auto lightAt = [&](double time, float phase)
	{
		atmosphere.Time = time;
		atmosphere.MoonPhase = phase;
		atmosphere.MoonBehind = 360 * phase;
		return maker.Of(atmosphere);
	};
	const auto onGround = [](const Daylight& light)
	{ return Bright(light.FromSky) + Bright(light.Light) * std::max(light.ToLight.y, 0.0f); };
	const Daylight noon = lightAt(12, 0), evening = lightAt(18, 0), dusk = lightAt(18.6, 0), moonlit = lightAt(0, 0.5f),
				   dark = lightAt(0, 0);
	CHECK_GT(onGround(noon), 2 * onGround(evening));
	CHECK_GT(onGround(evening), onGround(dusk));
	CHECK_GT(onGround(dusk), 2 * onGround(dark));
	CHECK_GT(onGround(moonlit), 2 * onGround(dark));
	// The eye opens as it gets darker, but shade stays shade: there is never more light in it than at noon in the sun.
	CHECK_LT(noon.Gain, evening.Gain);
	CHECK_LT(evening.Gain, dusk.Gain);
	CHECK_LT(dusk.Gain, moonlit.Gain);
	CHECK_LT(moonlit.Gain, dark.Gain);
	for (double time = 12; time < 20; time += 0.1)
		CHECK_LT(Bright(lightAt(time, 0).FromSky), 0.4f * onGround(noon));
	CHECK_GT(onGround(dark), 0.01f); // One still sees where one goes.
	CHECK_EQ(noon.ToLight, noon.At.ToSun);
	CHECK_EQ(moonlit.ToLight, moonlit.At.ToMoon);
	CHECK_GT(Bright(moonlit.Light), Bright(moonlit.FromSky));
	CHECK_EQ(dark.Light, vec3(0));

	// Without the eye's work a night is what it is.
	atmosphere.Adaptation = 0;
	const Daylight realNoon = lightAt(12, 0), realNight = lightAt(0, 0.5f);
	CHECK_LT(onGround(realNight), 1e-5f * onGround(realNoon));
	CHECK_GT(onGround(realNight), 1e-7f * onGround(realNoon));
	CHECK_EQ(realNoon.Gain, 1);
	CHECK_LT(noon.Gain, 1.4f); // By day it has little to do.

	// All follows the sun's strength.
	atmosphere.Adaptation = 1;
	atmosphere.SunIntensity *= 3;
	CHECK_EQ(onGround(lightAt(0, 0.5f)), Approx(3 * onGround(moonlit)).epsilon(0.001));

	float last = 0;
	for (float power = -10; power < 1; power += 0.05f)
	{
		const float shown = ShownBrightness(std::pow(10.0f, power));
		CHECK_GE(shown, last);
		last = shown;
	}
}

TEST_SUITE_END();
