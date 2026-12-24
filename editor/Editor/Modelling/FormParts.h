#pragma once
// What the files behind Forms.h share: a mesh in the making, outlines that go round an axis, and what is flat.
#include "Editor/Modelling/Forms.h"

#include <algorithm>
#include <numbers>
#include <unordered_map>

namespace Engine::Editor::Modelling
{

inline constexpr double Pi = std::numbers::pi, Same = 1e-7; // Metres: nearer than that it is one point.

// Everything here is written as if x, y and z went to the right, up and ahead, and is turned into the engine's space,
// where ahead is -z, at the end. So "seen from outside" and "clockwise" are meant that way.
enum class Space : uint8_t
{
	Plan,  // The points are such places: their z is turned round.
	World, // They are places of the engine already: only the picture on them has to be turned round.
};

// A mesh in the making: each place is one point, whoever asks for it.
class Maker
{
public:
	Maker(const MakeOptions& how, Space space)
		: m_How(how),
		  m_Space(space)
	{
	}
	struct Corner
	{
		uint32_t At = 0;
		dvec2 Uv{0.0};
	}; // uv in metres.
	uint32_t Point(const dvec3& p);
	const dvec3& At(uint32_t point) const { return m_Mesh.Points[point]; }
	// A piece of a side between two lines that go up, as it is seen from outside; one of them may be a single point.
	void Strip(std::span<const Corner> left, std::span<const Corner> right, uint32_t side, uint32_t smooth = 0);
	void Quad(const Corner& a, const Corner& b, const Corner& c, const Corner& d, uint32_t side,
		uint32_t smooth = 0); // Clockwise from outside, from the lower left.
	// Something flat, clockwise from outside.
	void Triangles(std::span<const std::array<Corner, 3>> all, uint32_t side);
	uint32_t Smooth() { return ++m_Smooth; } // a number that nobody has.
	// Where edges lie on one line through `at` along `axis`: they end at every point that is there.
	void SplitAlong(const dvec3& at, const dvec3& axis);
	// y 0 is brought to where it stands. floor: it is the height 0, wherever the lowest point is.
	EditMesh Finish(std::optional<PivotKind> stand = {}, bool floor = false);

private:
	struct Cell
	{
		int64_t X, Y, Z;
		bool operator==(const Cell&) const = default;
	};
	struct CellHash
	{
		size_t operator()(const Cell& c) const
		{
			return size_t(uint64_t(c.X) * 73856093ull ^ uint64_t(c.Y) * 19349663ull ^ uint64_t(c.Z) * 83492791ull);
		}
	};
	uint32_t Group(uint32_t side)
	{
		return m_How.Faces == FaceKind::Shape ? 0 : m_How.Faces == FaceKind::Sides ? side : m_Quads++;
	}
	void Triangle(const Corner& a, const Corner& b, const Corner& c, uint32_t group, uint32_t smooth);
	MakeOptions m_How;
	Space m_Space;
	EditMesh m_Mesh;
	std::unordered_multimap<Cell, uint32_t, CellHash> m_Cells;
	uint32_t m_Quads = 0, m_Smooth = 0;
};

// Which pieces of a line belong together: one side ends at each corner sharper than `sharp` degrees.
// bends: at the beginning of each piece, in degrees; a closed line's first is the corner at its beginning.
struct Runs
{
	std::vector<uint32_t> Side, Smooth;
	uint32_t Sides = 0;
}; // Smooth 0: it runs straight.
Runs RunsOf(std::span<const double> bends, bool closed, double sharp, Maker& maker);

// An outline beside an axis: x is how far from it, y how high. What it encloses lies at its left.
struct Profile
{
	std::vector<dvec2> At;
	std::vector<uint32_t> Side, Smooth; // Of each piece.
	bool IsClosed = false;
	size_t Pieces() const { return At.size() - !IsClosed; }
};
struct Sweep
{
	int Steps = 16;
	double Angle = 2 * Pi, Start = 0, Rise = 0; // All of it; the rise too.
	dvec3 At{0.0}, Axis{0, 1, 0}, Out{1, 0, 0}; // Out: where the angle 0 lies.
	bool Whole() const { return Rise == 0 && std::abs(std::abs(Angle) - 2 * Pi) < 1e-9; }
	dvec3 Place(const dvec2& p, int step) const;
};
void Spin(Maker& maker, const Profile& profile, const Sweep& sweep);

// --- flat ---
inline double Cross2(const dvec2& a, const dvec2& b)
{
	return a.x * b.y - a.y * b.x;
}
inline dvec2 Direction(const dvec2& a)
{
	const double l = glm::length(a);
	return l > 0 ? a * (1 / l) : dvec2{};
}
inline dvec2 Left(const dvec2& a)
{
	return {-a.y, a.x};
}
inline double Bend(const dvec2& a, const dvec2& b)
{
	return std::abs(std::atan2(Cross2(a, b), glm::dot(a, b))) * 180 / Pi;
} // Degrees between two ways.
double AreaOf(std::span<const dvec2> ring); // > 0: it goes round against the clock.
bool Inside(std::span<const dvec2> ring, const dvec2& p);
// Covers what is inside the first ring and outside the others; numbers count through all of them. Against the clock.
bool Triangulate(std::span<const std::vector<dvec2>> rings, std::vector<std::array<uint32_t, 3>>& out);
// What any of these cover, as outlines that cross nothing. Each piece goes against the clock.
std::vector<Outline> Unite(std::span<const std::vector<dvec2>> pieces);
// How far it turns at each corner, in degrees.
std::vector<double> BendsOf(std::span<const dvec2> ring);
// An outline pulled up from y 0 to height, x and y as x and z; 0: only the surface, which looks up. bends: of each
// ring, its corners that count as more or less than they are; those above `sharp` are edges. sides: how many there are
// already.
bool Prism(Maker& maker, const Outline& outline, double height, double sharp, uint32_t& sides,
	std::span<const std::vector<double>> bends = {});

} // namespace Engine::Editor::Modelling
