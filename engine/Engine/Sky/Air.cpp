#include "Engine/Sky/Air.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace Engine
{

using namespace Shaders;

static constexpr float s_Pi = std::numbers::pi_v<float>;
static constexpr int s_ThroughWidth = 64, s_ThroughHeight = 16;
static constexpr int s_ScatteredWidth = 24, s_ScatteredHeight = 6;
static constexpr int s_FromSkyWidth = 48;
static constexpr float s_Depth = AirRadius - GroundRadius;

AirMix MixOf(const Atmosphere& atmosphere)
{
	// Of clear air and of ozone: fitted to what the whole spectrum of sunlight becomes on ways of every length, as a
	// screen's red, green and blue show it. The usual numbers are those of three single wavelengths. They let ozone
	// swallow four times too little red, and dusk turns violet with them.
	AirMix mix{};
	mix.Rayleigh = vec3(6.88e-3f, 14.5e-3f, 33.4e-3f) * atmosphere.Air;
	// A haze of 1 is an ordinary clear day, on which one sees about 60 km. It is dust, which takes a little more of
	// blue than of red and swallows a tenth; the thicker it gets, the more of it is water, which does neither.
	const float water = glm::smoothstep(3.0f, 30.0f, atmosphere.Haze);
	const vec3 haze = glm::mix(vec3(0.87f, 1.0f, 1.24f), vec3(1), water) * (0.044f * atmosphere.Haze);
	const float swallowed = glm::mix(0.1f, 0.002f, water);
	mix.Haze = atmosphere.HazeColor * haze * (1 - swallowed);
	mix.HazeLoss = mix.Haze + haze * swallowed;
	mix.HazeGlow = atmosphere.HazeGlow;
	mix.Ozone = vec3(2.87e-3f, 1.92e-3f, 0) * atmosphere.Ozone;
	mix.Ground = atmosphere.GroundColor;
	return mix;
}

// Between the entries of a table, at a place counted in entries.
static vec3 Between(const std::vector<vec3>& table, int width, int height, float x, float y)
{
	x = std::clamp(x, 0.0f, static_cast<float>(width - 1));
	y = std::clamp(y, 0.0f, static_cast<float>(height - 1));
	const int left = std::min(static_cast<int>(x), width - 2), above = std::min(static_cast<int>(y), height - 2);
	const auto at = [&](int column, int row) { return table[static_cast<size_t>(row * width + column)]; };
	const float right = x - static_cast<float>(left);
	return glm::mix(glm::mix(at(left, above), at(left + 1, above), right),
		glm::mix(at(left, above + 1), at(left + 1, above + 1), right), y - static_cast<float>(above));
}

// The light falls a thousandfold in a few degrees of twilight. Where the sun is near the horizon the entries lie closer
// together, and between them logarithms are mixed.
static float SineOfColumn(int column, int width)
{
	const float share = 2 * static_cast<float>(column) / static_cast<float>(width - 1) - 1;
	return share * std::abs(share);
}
static float ColumnOfSine(float up, int width)
{
	const float root = std::sqrt(std::min(std::abs(up), 1.0f));
	return (0.5f + (up < 0 ? -0.5f : 0.5f) * root) * static_cast<float>(width - 1);
}
static vec3 ToLogarithm(const vec3& light)
{
	return glm::log2(glm::max(light, vec3(1e-12f)));
}

void Air::Set(const AirMix& mix)
{
	if (m_IsMade && std::memcmp(&m_Mix, &mix, sizeof(mix)) == 0)
		return;
	m_IsMade = true;
	m_Mix = mix;
	MakeThrough();
	MakeScattered();
	MakeFromSky();
}

vec3 Air::LossAlong(float height, float up) const
{
	constexpr int Steps = 24;
	const float radius = GroundRadius + height, end = WayToTop(radius, up);
	vec3 depth(0.0f);
	float last = 0;
	for (int i = 1; i <= Steps; i++) // Shorter ones close by, where the air is thick.
	{
		const float share = static_cast<float>(i) / Steps, next = end * share * share;
		const float above = RadiusAfter(radius, up, (last + next) * 0.5f) - GroundRadius;
		depth += AirAt(m_Mix, std::max(above, 0.0f)).Loss * (next - last);
		last = next;
	}
	return glm::exp(-depth);
}

void Air::MakeThrough() // As Bruneton and Neyret 2008 laid it out.
{
	m_Through.resize(static_cast<size_t>(s_ThroughWidth * s_ThroughHeight));
	for (int row = 0; row < s_ThroughHeight; row++)
	{
		const float level = LongestWay * static_cast<float>(row) / (s_ThroughHeight - 1);
		const float radius = std::sqrt(level * level + GroundRadius * GroundRadius);
		const float shortest = AirRadius - radius, longest = level + LongestWay;
		for (int column = 0; column < s_ThroughWidth; column++)
		{
			const float way = glm::mix(shortest, longest, static_cast<float>(column) / (s_ThroughWidth - 1));
			const float up =
				way <= 0 ? 1.0f
						 : std::clamp(
							   (LongestWay * LongestWay - level * level - way * way) / (2 * radius * way), -1.0f, 1.0f);
			m_Through[static_cast<size_t>(row * s_ThroughWidth + column)] = LossAlong(radius - GroundRadius, up);
		}
	}
}

vec3 Air::Through(float height, float up) const
{
	const float radius = GroundRadius + std::clamp(height, 0.0f, s_Depth - 0.01f);
	const float level = std::sqrt(std::max(0.0f, radius * radius - GroundRadius * GroundRadius));
	const float horizon = UpOfHorizon(radius);
	const float risen = glm::smoothstep(horizon - 0.0047f, horizon + 0.0047f, up); // The sun is no point.
	if (risen <= 0)
		return vec3(0);
	const float shortest = AirRadius - radius, longest = level + LongestWay;
	const float column = (WayToTop(radius, std::max(up, horizon)) - shortest) / (longest - shortest);
	return Between(m_Through, s_ThroughWidth, s_ThroughHeight, column * (s_ThroughWidth - 1),
			   level / LongestWay * (s_ThroughHeight - 1)) *
		   risen;
}

void Air::MakeScattered() // Hillaire 2020: scattered twice, and all that follows as the series it nearly is.
{
	constexpr int Rows = 6, Turns = 4, Steps = 10;
	m_Scattered.assign(static_cast<size_t>(s_ScatteredWidth * s_ScatteredHeight), vec3(0));
	for (int row = 0; row < s_ScatteredHeight; row++)
		for (int column = 0; column < s_ScatteredWidth; column++)
		{
			const float share = static_cast<float>(row) / (s_ScatteredHeight - 1);
			const float radius = GroundRadius + std::max(0.01f, s_Depth * share * share);
			const float up = SineOfColumn(column, s_ScatteredWidth);
			const vec3 toLight(std::sqrt(1 - up * up), up, 0);
			vec3 second(0.0f), again(0.0f);
			for (int i = 0; i < Rows * Turns; i++) // Half of all directions: the others mirror them.
			{
				const float rise = 2 * (static_cast<float>(i / Turns) + 0.5f) / Rows - 1;
				const float turn = s_Pi * (static_cast<float>(i % Turns) + 0.5f) / Turns;
				const float level = std::sqrt(1 - rise * rise);
				const vec3 direction(level * std::cos(turn), rise, level * std::sin(turn));
				const float ground = WayToGround(radius, rise), cosine = glm::dot(direction, toLight);
				const float end = ground >= 0 ? ground : WayToTop(radius, rise);
				vec3 left(1.0f);
				float last = 0;
				for (int step = 1; step <= Steps; step++)
				{
					const float part = static_cast<float>(step) / Steps, next = end * part * part;
					const float way = (last + next) * 0.5f, there = RadiusAfter(radius, rise, way);
					const float height = std::max(there - GroundRadius, 0.0f);
					const AirHere air = AirAt(m_Mix, height);
					const vec3 kept = glm::exp(-air.Loss * (next - last));
					const vec3 scattered = left * (air.Rayleigh + air.Haze) * (1.0f - kept) / air.Loss;
					second += scattered * Through(height, (radius * up + way * cosine) / there) / (4 * s_Pi);
					again += scattered;
					left *= kept;
					last = next;
				}
				if (ground >= 0)
				{
					const float there = (radius * up + ground * cosine) / GroundRadius;
					second += left * m_Mix.Ground * Through(0, there) * std::max(there, 0.0f) / s_Pi;
				}
			}
			second /= Rows * Turns;
			again /= Rows * Turns;
			m_Scattered[static_cast<size_t>(row * s_ScatteredWidth + column)] = ToLogarithm(second / (1.0f - again));
		}
}

vec3 Air::Scattered(float height, float up) const
{
	return glm::exp2(Between(m_Scattered, s_ScatteredWidth, s_ScatteredHeight, ColumnOfSine(up, s_ScatteredWidth),
		std::sqrt(std::clamp(height / s_Depth, 0.0f, 1.0f)) * (s_ScatteredHeight - 1)));
}

vec3 Air::SkyIn(const vec3& direction, const vec3& toLight, int steps, float glow) const
{
	const float radius = GroundRadius + EyeHeight, end = WayToTop(radius, direction.y);
	const float cosine = glm::dot(direction, toLight);
	const float rayleigh = RayleighPhase(cosine), haze = HazePhase(cosine, glow);
	vec3 sum(0.0f), left(1.0f);
	float last = 0;
	for (int step = 1; step <= steps; step++)
	{
		const float part = static_cast<float>(step) / static_cast<float>(steps), next = end * part * part;
		const float way = (last + next) * 0.5f, there = RadiusAfter(radius, direction.y, way);
		const float height = std::max(there - GroundRadius, 0.0f), up = (radius * toLight.y + way * cosine) / there;
		const AirHere air = AirAt(m_Mix, height);
		const vec3 kept = glm::exp(-air.Loss * (next - last));
		sum += left * (1.0f - kept) / air.Loss *
			   (Through(height, up) * (air.Rayleigh * rayleigh + air.Haze * haze) +
				   Scattered(height, up) * (air.Rayleigh + air.Haze));
		left *= kept;
		last = next;
	}
	return sum;
}

void Air::MakeFromSky()
{
	constexpr float Edges[] = {0, 0.06f, 0.16f, 0.32f, 0.52f, 0.76f, 1}; // Sines of heights between which it is even.
	constexpr int Turns = 6;
	// The glow is spread out, so that the sun does not slip between the few directions.
	const float glow = std::min(m_Mix.HazeGlow, 0.6f);
	m_FromSky.resize(s_FromSkyWidth);
	for (int column = 0; column < s_FromSkyWidth; column++)
	{
		const float up = SineOfColumn(column, s_FromSkyWidth);
		const vec3 toLight(std::sqrt(1 - up * up), up, 0);
		vec3 sum(0.0f);
		for (size_t row = 0; row + 1 < std::size(Edges); row++)
			for (int i = 0; i < Turns; i++) // Half of the way round: the other half mirrors it.
			{
				const float rise = (Edges[row] + Edges[row + 1]) * 0.5f, level = std::sqrt(1 - rise * rise);
				const float turn = s_Pi * (static_cast<float>(i) + 0.5f) / Turns;
				const vec3 direction(level * std::cos(turn), rise, level * std::sin(turn));
				sum += SkyIn(direction, toLight, 10, glow) * rise * (Edges[row + 1] - Edges[row]) * 2.0f * s_Pi /
					   static_cast<float>(Turns);
			}
		m_FromSky[static_cast<size_t>(column)] = ToLogarithm(sum);
	}
}

vec3 Air::FromSky(float up) const
{
	const float at = std::clamp(ColumnOfSine(up, s_FromSkyWidth), 0.0f, static_cast<float>(s_FromSkyWidth - 1));
	const size_t first = std::min(static_cast<size_t>(at), static_cast<size_t>(s_FromSkyWidth - 2));
	return glm::exp2(glm::mix(m_FromSky[first], m_FromSky[first + 1], at - static_cast<float>(first)));
}

} // namespace Engine
