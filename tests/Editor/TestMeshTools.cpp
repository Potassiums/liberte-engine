// What this compares with is worked out in another way: filled cells, intervals along lines, crossings counted. Nothing
// of what is tested helps in that. Every run has a number, from which all that is chance in it follows.
#include "Editor/Modelling/Forms.h"
#include "Editor/Modelling/GridPlace.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;
using namespace Engine::Editor::Modelling;

TEST_SUITE_BEGIN("Modelling");

namespace
{

bool Combine(const EditMesh& a, const EditMesh& b, Joining op, EditMesh& out, std::string* error)
{
	Result<EditMesh> made = Modelling::Combine(a, b, op);
	*error = made ? "" : made.GetError().Message;
	if (made)
		out = std::move(*made);
	return made.IsOk();
}
bool Push(EditMesh& mesh, const Grid& grid, const Patch& p, const PushOptions& how, std::string* error)
{
	const Result<bool> done = Modelling::Push(mesh, grid, p, how);
	*error = done ? "" : done.GetError().Message;
	return done && *done;
}

#ifdef NDEBUG
constexpr bool IsFast = true;
#else
constexpr bool IsFast = false; // Without the compiler's help this takes twenty times as long, so less is tried.
#endif
constexpr double Pi = 3.14159265358979323846;

// --- another way of seeing a mesh ---
double Volume(const EditMesh& m)
{
	double v = 0; // Over a plane through the first point, upright.
	for (const EditTriangle& t : m.Triangles)
	{
		const dvec3 &a = m.Points[t.At[0]], &b = m.Points[t.At[1]], &c = m.Points[t.At[2]], &o = m.Points[0];
		v +=
			((b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z)) / 2 * ((a.y - o.y) + (b.y - o.y) + (c.y - o.y)) / 3;
	}
	return v;
}
double Area(const EditMesh& m)
{
	double sum = 0;
	for (const EditTriangle& t : m.Triangles)
	{
		const double a = glm::length(m.Points[t.At[0]] - m.Points[t.At[1]]),
					 b = glm::length(m.Points[t.At[1]] - m.Points[t.At[2]]),
					 c = glm::length(m.Points[t.At[2]] - m.Points[t.At[0]]), s = (a + b + c) / 2;
		sum += std::sqrt(std::max(0., s * (s - a) * (s - b) * (s - c)));
	}
	return sum;
}
std::string Damage(const EditMesh& m, double thin = 1e-6)
{ // "": closed, and nothing in it that should not be.
	std::map<std::pair<uint32_t, uint32_t>, int> edges;
	std::set<std::array<uint32_t, 3>> seen;
	std::vector<uint8_t> used(m.Points.size());
	for (const EditTriangle& t : m.Triangles)
	{
		for (size_t k = 0; k < 3; k++)
		{
			const uint32_t a = t.At[k], b = t.At[(k + 1) % 3];
			if (a >= m.Points.size() || a == b)
				return "a corner that is not one";
			used[a] = 1;
			edges[{std::min(a, b), std::max(a, b)}] += a < b ? 1 : -1;
			if (!std::isfinite(t.Uv[k].x + t.Uv[k].y) || !std::isfinite(m.Points[a].x + m.Points[a].y + m.Points[a].z))
				return "not a number";
		}
		auto at = t.At;
		std::sort(at.begin(), at.end());
		if (!seen.insert(at).second)
			return "a doubled face";
		double longest = 0;
		for (size_t k = 0; k < 3; k++)
			longest = std::max(longest, glm::length(m.Points[t.At[k]] - m.Points[t.At[(k + 1) % 3]]));
		const dvec3 u = m.Points[t.At[1]] - m.Points[t.At[0]], v = m.Points[t.At[2]] - m.Points[t.At[0]];
		if (glm::length(glm::cross(u, v)) < thin * longest)
			return std::format("a sliver, {:.2g} thick", glm::length(glm::cross(u, v)) / longest);
	}
	for (const auto& [e, n] : edges)
		if (n)
			return "it is open";
	if (std::find(used.begin(), used.end(), uint8_t(0)) != used.end())
		return "a point of no triangle";
	if (!IsClosed(m))
		return "closed() says no";
	return WhatIsWrong(m);
}
dvec3 CrossOfPoints(const EditMesh& m, const EditTriangle& t)
{
	return glm::cross(m.Points[t.At[1]] - m.Points[t.At[0]], m.Points[t.At[2]] - m.Points[t.At[0]]);
}
// Where a line that runs along `way` from `from` goes through it: how far, and whether in (+1) or out (-1).
// flattest: the sine of the smallest angle it does so at.
std::vector<std::pair<double, int>> Crossings(
	const EditMesh& m, const dvec3& from, const dvec3& way, double* flattest = nullptr)
{
	std::vector<std::pair<double, int>> out;
	for (const EditTriangle& t : m.Triangles)
	{
		const dvec3 a = m.Points[t.At[0]] - from, b = m.Points[t.At[1]] - from, c = m.Points[t.At[2]] - from;
		const double x = glm::dot(way, glm::cross(b, c)), y = glm::dot(way, glm::cross(c, a)),
					 z = glm::dot(way, glm::cross(a, b));
		if (!((x > 0 && y > 0 && z > 0) || (x < 0 && y < 0 && z < 0)))
			continue;
		if (flattest)
			*flattest = std::min(*flattest, std::abs(glm::dot(Direction(glm::cross(b - a, c - a)), Direction(way))));
		out.push_back(
			{(x * glm::dot(a, way) + y * glm::dot(b, way) + z * glm::dot(c, way)) / (x + y + z) / glm::dot(way, way),
				x > 0 ? -1 : 1});
	}
	std::sort(out.begin(), out.end());
	return out;
}
int Around(const EditMesh& m, const dvec3& p)
{ // How often it goes round this point.
	int n = 0;
	for (const auto& [far, in] : Crossings(m, p, {0.4129, 0.7713, 0.4843}))
		if (far > 0)
			n -= in;
	return n;
}

using Random = std::mt19937_64;
int Whole(Random& r, int from, int to)
{
	return from + int(r() % uint64_t(to - from + 1));
}
// Every third push has its cells counted in smaller ones, as the tool does with a choice that was made with those.
bool Pushed(EditMesh& m, Grid g, Patch p, PushOptions how, int nth, std::string* error)
{
	const int by = g.IsDoubling && nth % 3 == 2 ? std::min(1 + nth % 2, g.Power) : 0;
	if (by)
	{
		how.Step = g.Cell();
		g.Power -= by;
		p.Plane <<= by;
	}
	for (auto* ends : {&p.Lo, &p.Hi})
		for (int64_t& e : *ends)
			e <<= by;
	return Push(m, g, p, how, error);
}
double Real(Random& r, double from, double to)
{
	return from + (to - from) * double(r() >> 11) / 9007199254740992.;
}
std::array<double, 4> Turning(Random& r)
{
	std::array<double, 4> q;
	double l = 0;
	for (double& x : q)
	{
		x = Real(r, -1, 1);
		l += x * x;
	}
	for (double& x : q)
		x /= std::sqrt(l);
	return q;
}
Grid SomeGrid(Random& r, int i)
{
	Grid g;
	if (i % 4 == 1)
		g.Turn = {0, std::sin(0.3), 0, std::cos(0.3)};
	if (i % 4 == 2)
		g.Turn = Turning(r);
	if (i % 4 == 3)
	{
		const double a = Real(r, 0, Pi);
		g.Turn = {0, std::sin(a), 0, std::cos(a)};
	}
	const double far = i % 3 == 0 ? 0 : i % 3 == 1 ? 40 : 1500;
	g.At = {Real(r, -far, far), Real(r, -far, far) / 10, Real(r, -far, far)};
	if (i % 5 == 4)
		g.IsDoubling = false;
	return g;
}

// Runs a check many times, several at once; it says "" or what is wrong.
void Each(int count, const std::function<std::string(int)>& check)
{
	if (!IsFast)
		count = std::max(std::min(count, 24), count / 8);
	std::atomic<int> next = 0;
	std::mutex adding;
	std::map<int, std::string> wrong;
	{
		std::vector<std::jthread> threads;
		for (int t = 0; t < 6; t++)
			threads.emplace_back(
				[&]
				{
					for (int i; (i = next++) < count;)
						if (std::string what = check(i); !what.empty())
						{
							const std::scoped_lock lock(adding);
							wrong[i] = std::move(what);
						}
				});
	}
	CHECK(wrong.empty());
	size_t said = 0;
	for (const auto& [run, what] : wrong)
		if (said++ < 6)
			MESSAGE("run ", run, ": ", what);
}

// --- cells ---
struct Cells
{
	static constexpr int N = 26; // To each side, of the smallest cells that are used; the outermost stay empty.
	std::vector<uint8_t> Full = std::vector<uint8_t>(N * N * N);
	std::vector<uint8_t> Paint = std::vector<uint8_t>(6 * N * N * N); // Of the cell's six sides: 0 where none is seen.
	bool At(int x, int y, int z) const
	{
		return x >= 0 && y >= 0 && z >= 0 && x < N && y < N && z < N && Full[size_t((x * N + y) * N + z)];
	}
	uint8_t& Of(int x, int y, int z) { return Full[size_t((x * N + y) * N + z)]; }
	void See(uint8_t material)
	{ // Sides that were seen before keep theirs.
		for (int x = 0; x < N; x++)
			for (int y = 0; y < N; y++)
				for (int z = 0; z < N; z++)
					for (int side = 0; side < 6; side++)
					{
						const int by = side % 2 ? 1 : -1;
						uint8_t& p = Paint[size_t(((x * N + y) * N + z) * 6 + side)];
						if (!At(x, y, z) || At(x + (side / 2 == 0 ? by : 0), y + (side / 2 == 1 ? by : 0),
												z + (side / 2 == 2 ? by : 0)))
							p = 0;
						else if (!p)
							p = material;
					}
	}
	size_t Count() const { return size_t(std::count(Full.begin(), Full.end(), uint8_t(1))); }
	size_t Faces() const
	{
		size_t n = 0;
		for (int x = -1; x < N; x++)
			for (int y = -1; y < N; y++)
				for (int z = -1; z < N; z++)
					n += size_t(At(x, y, z) != At(x + 1, y, z)) + size_t(At(x, y, z) != At(x, y + 1, z)) +
						 size_t(At(x, y, z) != At(x, y, z + 1));
		return n;
	}
	size_t Corners() const
	{ // Grid points where neither a flat face nor a straight edge simply goes on.
		size_t n = 0;
		for (int x = 0; x <= N; x++)
			for (int y = 0; y <= N; y++)
				for (int z = 0; z <= N; z++)
				{
					int bits = 0;
					for (int i = 0; i < 8; i++)
						bits |= int(At(x - 1 + (i & 1), y - 1 + (i >> 1 & 1), z - 1 + (i >> 2))) << i;
					n += (bits & 0x55) != (bits >> 1 & 0x55) && (bits & 0x33) != (bits >> 2 & 0x33) &&
						 (bits & 0x0f) != (bits >> 4);
				}
		return n;
	}
};
// The grid as it would be read again from a matrix of floats: a hair beside where it was.
Grid Shaken(Random& r, Grid g)
{
	for (int k = 0; k < 3; k++)
		g.At[k] += Real(r, -3e-5, 3e-5);
	for (double& q : g.Turn)
		q += Real(r, -6e-8, 6e-8);
	return g;
}
std::string GridRun(int seed, int damaged = 0, bool rough = false)
{
	Random r(uint64_t(seed) * 7919 + 5);
	Grid g = SomeGrid(r, seed);
	const int least = Whole(r, 1, 4); // The power of the smallest.
	std::vector<int> sizes;           // In the smallest.
	for (int p = least; p < least + 3; p++)
	{
		Grid a = g, b = g;
		a.Power = least;
		b.Power = p;
		if (const double s = b.Cell() / a.Cell(); std::abs(s - std::round(s)) < 1e-9)
			sizes.push_back(int(std::round(s))); // Not 5 of 2.
		else
			sizes.push_back(0);
	}
	g.Power = least;
	const double small = g.Cell();
	const Grid grid = g;
	const double loose = rough ? 1e-4 / small : 1e-6; // In cells.
	Cells cells;
	EditMesh m;
	const int steps = IsFast && seed % 200 == 7 ? 1500 : Whole(r, 20, IsFast ? 120 : 50);
	const bool keep = seed % 6 != 5;
	const int colours = seed % 4 == 1 ? 3 : 1;
	for (int step = 0; step < steps; step++)
	{
		const int which = Whole(r, 0, 2), size = sizes[size_t(which)];
		if (!size)
			continue;
		if (rough)
			g = Shaken(r, grid);
		g.Power = least + which;
		const int most = Cells::N / size;
		Patch p;
		p.Axis = Whole(r, 0, 2);
		p.Positive = r() % 2;
		for (size_t k = 0; k < 2; k++)
		{
			p.Lo[k] = Whole(r, 0, most - 1);
			p.Hi[k] = std::min<int64_t>(p.Lo[k] + Whole(r, 1, 8 / size + 1), most);
		}
		p.Plane = Whole(r, 0, most);
		PushOptions how;
		how.Steps = Whole(r, 1, 6 / size + 1) * (r() % 5 < 2 ? -1 : 1);
		how.KeepSides = keep;
		how.Material = uint16_t(Whole(r, 1, colours));
		if (step && r() % 4)
		{ // Where there is a surface already.
			const auto lies = [&](int64_t plane)
			{
				std::array<int, 3> c;
				c[size_t(p.Axis)] = int(plane) * size;
				c[size_t(p.Axis + 1) % 3] = int(p.Lo[0]) * size;
				c[size_t(p.Axis + 2) % 3] = int(p.Lo[1]) * size;
				auto d = c;
				--d[size_t(p.Axis)];
				return cells.At(c[0], c[1], c[2]) != cells.At(d[0], d[1], d[2]);
			};
			for (int k = 0; k <= most && !lies(p.Plane); k++)
				p.Plane = (p.Plane + 1) % (most + 1);
		}
		const int64_t end = p.Plane + (p.Positive ? how.Steps : -how.Steps);
		std::array<int, 3> lo, hi;
		lo[size_t(p.Axis)] = int(std::clamp<int64_t>(std::min(p.Plane, end), 0, most)) * size;
		hi[size_t(p.Axis)] = int(std::clamp<int64_t>(std::max(p.Plane, end), 0, most)) * size;
		how.Steps = (how.Steps > 0 ? 1 : -1) * (hi[size_t(p.Axis)] - lo[size_t(p.Axis)]) / size;
		if (p.Positive == (how.Steps < 0))
			p.Plane = hi[size_t(p.Axis)] / size;
		else
			p.Plane = lo[size_t(p.Axis)] / size;
		if (how.Steps == 0)
			continue;
		for (size_t k = 0; k < 2; k++)
		{
			lo[(size_t(p.Axis) + 1 + k) % 3] = int(p.Lo[k]) * size;
			hi[(size_t(p.Axis) + 1 + k) % 3] = int(p.Hi[k]) * size;
		}
		const Cells before = cells;
		for (int x = lo[0]; x < hi[0]; x++)
			for (int y = lo[1]; y < hi[1]; y++)
				for (int z = lo[2]; z < hi[2]; z++)
					cells.Of(x, y, z) = how.Steps > 0;
		cells.See(uint8_t(how.Material));
		std::string error;
		const bool did = Pushed(m, g, p, how, step, &error);
		const auto said = [&](const std::string& what)
		{
			return std::format("step {} (axis {}{}, plane {}, {}..{} x {}..{}, size {}, {} steps): {}", step, p.Axis,
				p.Positive ? '+' : '-', p.Plane, p.Lo[0], p.Hi[0], p.Lo[1], p.Hi[1], size, how.Steps, what);
		};
		if (!error.empty())
			return said(error);
		if (did == (before.Full == cells.Full))
			return said(did ? "it said that something had changed" : "it said that nothing had changed");
		if (damaged == 1)
			cells.Of(3, 3, 3) ^= 1;
		if (damaged == 2 && !m.IsEmpty())
			m.Triangles.pop_back();
		if (damaged == 3 && !m.IsEmpty())
			m.Points[0].x += small / 10;
		if (damaged == 4 && !m.IsEmpty())
			std::swap(m.Triangles[0].At[0], m.Triangles[0].At[1]);
		if (damaged == 5 && !m.IsEmpty())
			m.Triangles.push_back(m.Triangles[0]);
		if (damaged == 6 && !m.IsEmpty())
			m.Triangles[m.Triangles.size() / 2].Uv[1].x += 0.02f;
		if (damaged == 7 && !m.IsEmpty())
			for (EditTriangle& t : m.Triangles)
				std::swap(t.At[1], t.At[2]);
		if (const std::string w = Damage(m); !w.empty())
			return said(w);
		const double v = double(cells.Count()) * small * small * small, a = double(cells.Faces()) * small * small;
		if (std::abs(Volume(m) - v) > (rough ? loose * small * a : 1e-6 * (v + 1e-3)))
			return said(std::format("volume {} instead of {}", Volume(m), v));
		if (std::abs(Area(m) - a) > loose * 8 * (a + 1e-3))
			return said(std::format("area {} instead of {}", Area(m), a));
		for (int i = 0; i < 12; i++)
		{
			const int x = Whole(r, 0, Cells::N - 1), y = Whole(r, 0, Cells::N - 1), z = Whole(r, 0, Cells::N - 1);
			if (Around(m, grid.ToWorld({x + 0.5, y + 0.5, z + 0.5})) != int(cells.At(x, y, z)))
				return said(std::format("the middle of cell {} {} {} is on the wrong side", x, y, z));
		}
		for (const EditTriangle& t : m.Triangles)
			for (size_t k = 0; k < 3; k++)
			{
				const auto &s = t.Uv[k], &e = t.Uv[(k + 1) % 3];
				if (std::abs(std::hypot(double(s.x) - e.x, double(s.y) - e.y) -
							 glm::length(m.Points[t.At[k]] - m.Points[t.At[(k + 1) % 3]])) > 2e-3)
					return said("the picture is pulled out of shape");
			}
		if (damaged == 8 && !m.IsEmpty())
			m.Triangles[m.Triangles.size() / 2].Material ^= 1;
		for (const EditTriangle& t : m.Triangles)
		{
			const double a0 = Real(r, 0.1, 0.4), a1 = Real(r, 0.1, 0.4);
			const dvec3 c = grid.ToCells(
							m.Points[t.At[0]] * a0 + m.Points[t.At[1]] * a1 + m.Points[t.At[2]] * (1 - a0 - a1)),
						n = grid.ToCells(grid.At + CrossOfPoints(m, t));
			const int axis = std::abs(n.x) > std::abs(n.y) && std::abs(n.x) > std::abs(n.z) ? 0
							 : std::abs(n.y) > std::abs(n.z)                                ? 1
																							: 2;
			std::array<int, 3> in;
			for (int k = 0; k < 3; k++)
				in[size_t(k)] = int(std::floor(k == axis ? c[k] + (n[k] > 0 ? -0.5 : 0.5) : c[k]));
			if (!cells.At(in[0], in[1], in[2]) ||
				cells.Paint[size_t(((in[0] * Cells::N + in[1]) * Cells::N + in[2]) * 6 + axis * 2 + (n[axis] > 0))] !=
					t.Material)
				return said("a face has another material");
		}
		if (m.Points.size() < cells.Corners())
			return said("fewer points than corners");
	}
	return {};
}

// --- corners ---
using Spans = std::vector<std::pair<double, double>>; // Pieces of a line, in order, apart from each other.
Spans Together(Spans a, const Spans& b)
{
	a.insert(a.end(), b.begin(), b.end());
	std::sort(a.begin(), a.end());
	Spans out;
	for (const auto& s : a)
		if (!out.empty() && s.first <= out.back().second)
			out.back().second = std::max(out.back().second, s.second);
		else
			out.push_back(s);
	return out;
}
Spans Without(const Spans& a, const Spans& b)
{
	Spans out;
	for (auto s : a)
	{
		for (const auto& c : b)
		{
			if (c.second <= s.first || c.first >= s.second)
				continue;
			if (c.first > s.first)
				out.push_back({s.first, c.first});
			s.first = std::min(c.second, s.second);
		}
		if (s.second > s.first)
			out.push_back(s);
	}
	return out;
}
double LengthOf(const Spans& a)
{
	double sum = 0;
	for (const auto& s : a)
		sum += s.second - s.first;
	return sum;
}
struct Wedge
{ // What a push takes or gives, in cells: over each half of the patch what lies between it and the plane through its.
  // Three corners.
	Patch P;
	std::array<int64_t, 4> High;
	bool Crosswise;
	Grid Grid;
	// Flattest: the sine of the smallest angle at which the line meets one of its faces.
	Spans On(const dvec3& worldFrom, const dvec3& worldWay, double& flattest) const
	{
		const dvec3 from = Grid.ToCells(worldFrom), way = Grid.ToCells(worldFrom + worldWay) - from;
		const int a = P.Axis, u = (a + 1) % 3, v = (a + 2) % 3;
		const double sign = P.Positive ? 1 : -1,
					 whole = std::any_of(High.begin(), High.end(), [](int64_t h) { return h < 0; }) ? -1 : 1;
		const double x[4] = {double(P.Lo[0]), double(P.Hi[0]), double(P.Hi[0]), double(P.Lo[0])},
					 y[4] = {double(P.Lo[1]), double(P.Lo[1]), double(P.Hi[1]), double(P.Hi[1])};
		Spans out;
		for (int half = 0; half < 2; half++)
		{
			const int c[3] = {Crosswise ? 1 : 0, Crosswise ? (half ? 3 : 2) : (half ? 2 : 1),
				Crosswise ? (half ? 0 : 3) : (half ? 3 : 2)};
			double lo = -1e9, hi = 1e9, flatLo = 1, flatHi = 1;
			const auto cut = [&](double at, double by, double steep) { // At + by * t >= 0; steep: how much it grows in a cell, straight on.
                if (std::abs(by) < 1e-12) { if (at < 0) hi = lo; return; }
                const double t = -at / by, flat = std::abs(by) / (steep * glm::length(way));
                if (by > 0 && t > lo) { lo = t; flatLo = flat; }
                if (by < 0 && t < hi) { hi = t; flatHi = flat; }
            };
			const double fu = from[u], fv = from[v], wu = way[u], wv = way[v];
			const double fh = (from[a] - double(P.Plane)) * sign * whole, wh = way[a] * sign * whole;
			cut(fh, wh, 1);
			for (int k = 0; k < 3; k++)
			{
				const int i = c[k], j = c[(k + 1) % 3];
				cut((x[j] - x[i]) * (fv - y[i]) - (y[j] - y[i]) * (fu - x[i]), (x[j] - x[i]) * wv - (y[j] - y[i]) * wu,
					std::hypot(x[j] - x[i], y[j] - y[i]));
			}
			const double hx[3] = {double(High[size_t(c[0])]) * whole, double(High[size_t(c[1])]) * whole,
				double(High[size_t(c[2])]) * whole};
			const double x1 = x[c[1]] - x[c[0]], y1 = y[c[1]] - y[c[0]], x2 = x[c[2]] - x[c[0]], y2 = y[c[2]] - y[c[0]],
						 d = x1 * y2 - x2 * y1;
			const double du = ((hx[1] - hx[0]) * y2 - (hx[2] - hx[0]) * y1) / d,
						 dv = ((hx[2] - hx[0]) * x1 - (hx[1] - hx[0]) * x2) / d;
			cut(hx[0] + du * (fu - x[c[0]]) + dv * (fv - y[c[0]]) - fh, du * wu + dv * wv - wh,
				std::sqrt(1 + du * du + dv * dv));
			if (hi > lo)
			{
				out = Together(out, {{lo, hi}});
				flattest = std::min({flattest, flatLo, flatHi});
			}
		}
		return out;
	}
};
// Along a line: what goes through the body, and what the pushes say should (`first`: the body they began with).
std::string AlongLine(const EditMesh& m, const std::vector<std::pair<Wedge, bool>>& done, const dvec3& at,
	const dvec3& way, double fine, const EditMesh* first = nullptr)
{
	Spans should, is;
	double flattest = 1, beside = 0;
	int in = 0;
	bool skin = false;
	const auto pieces = [&](const EditMesh& of, const dvec3& at, Spans& out)
	{
		double from = 0;
		int last = 0;
		in = 0;
		skin = false;
		for (const auto& [far, enters] : Crossings(of, at, way, &flattest))
		{
			if (in < 0 || in > 1)
				beside += far - from;
			skin = skin || (last == -enters && far - from < 1e-9);
			if (in == 0 && enters > 0)
				out.push_back({far, far});
			if (in > 0)
				out.back().second = far;
			in += enters;
			from = far;
			last = enters;
		}
	};
	if (first)
		pieces(*first, at, should);
	const bool grazed = in != 0;
	for (const auto& [wedge, added] : done)
		should = added ? Together(should, wedge.On(at, way, flattest)) : Without(should, wedge.On(at, way, flattest));
	pieces(m, at, is);
	if (grazed || in != 0)
		return {}; // It went through an edge: that says nothing.
	const double size = glm::length(way), most = fine * (1 + 1 / flattest);
	if (beside * size > most)
		return "a line comes in or goes out twice";
	if ((LengthOf(Without(should, is)) + LengthOf(Without(is, should))) * size > most)
		return std::format("a line goes through {:.6f} m of it, and should through {:.6f}", LengthOf(is) * size,
			LengthOf(should) * size);
	const dvec3 u = Direction(glm::cross(way, std::abs(way.x) < 0.9 * size ? dvec3{1, 0, 0} : dvec3{0, 1, 0})),
				v = Direction(glm::cross(way, u));
	for (const dvec3& by :
		{u, v, u * -1.0, v * -1.0}) // At the end of a low ramp there is as little in it, but not all round.
		if (Spans none; skin)
			pieces(m, at + by * 5e-4, none);
	return skin ? "a skin with nothing in it" : "";
}
std::string SayPush(const Grid& g, const Wedge& w)
{
	const Patch& p = w.P;
	return std::format("base {} power {}{}, axis {}{}, plane {}, {}..{} x {}..{}, corners {} {} {} {}{}", g.Base,
		g.Power, g.IsDoubling ? "" : " by the other row", p.Axis, p.Positive ? '+' : '-', p.Plane, p.Lo[0], p.Hi[0],
		p.Lo[1], p.Hi[1], w.High[0], w.High[1], w.High[2], w.High[3], w.Crosswise ? " crosswise" : "");
}
std::string CornerRun(int seed, int damaged = 0, bool mixed = false, bool rough = false)
{
	Random r(uint64_t(seed) * 104729 + 11);
	Grid g = SomeGrid(r, seed);
	g.IsDoubling = true;
	const int least = Whole(r, 1, 5);
	g.Power = least;
	const Grid grid = g;
	std::vector<std::pair<Wedge, bool>> done; // True: added.
	EditMesh m;
	const int steps = Whole(r, 1, 30);
	for (int step = 0; step < steps; step++)
	{
		const int which = Whole(r, 0, 2);
		if (mixed && r() % 3 == 0)
		{ // The grid is taken from the body's place, and turned another way there.
			g.Turn = r() % 2 ? Turning(r) : grid.Turn;
			g.At = grid.ToWorld({double(Whole(r, 0, 8)), double(Whole(r, 0, 8)), double(Whole(r, 0, 8))});
		}
		g.Power = least + which;
		const int most = 16 >> which;
		Patch p;
		p.Axis = Whole(r, 0, 2);
		p.Positive = r() % 2;
		p.Plane = Whole(r, 0, most);
		for (size_t k = 0; k < 2; k++)
		{
			p.Lo[k] = Whole(r, 0, most - 1);
			p.Hi[k] = std::min<int64_t>(p.Lo[k] + Whole(r, 1, 8), most);
		}
		PushOptions how;
		how.ByCorners = r() % 4 != 0;
		how.Crosswise = r() % 2;
		how.Steps = Whole(r, 1, 4);
		const int sign = r() % 3 ? 1 : -1;
		for (int64_t& h : how.Corners)
			h = sign * (r() % 3 ? Whole(r, 0, 5) : 0);
		how.Steps *= sign;
		const Wedge w{
			p, how.ByCorners ? how.Corners : std::array{how.Steps, how.Steps, how.Steps, how.Steps}, how.Crosswise, g};
		std::string error;
		const double before = m.IsEmpty() ? 0 : Volume(m);
		const bool did = Pushed(m, rough ? Shaken(r, g) : g, p, how, step, &error);
		const auto said = [&](const std::string& what)
		{
			return std::format("step {} (axis {}{}, plane {}, {}..{} x {}..{}, size {}, corners {} {} {} {}{}): {}",
				step, p.Axis, p.Positive ? '+' : '-', p.Plane, p.Lo[0], p.Hi[0], p.Lo[1], p.Hi[1], 1 << which,
				w.High[0], w.High[1], w.High[2], w.High[3], w.Crosswise ? " crosswise" : "", what);
		};
		if (!error.empty())
			return said(error);
		if (done.empty() && did)
		{ // By hand: over each half its area times the middle of its three heights.
			const int c[2][3] = {{w.Crosswise ? 1 : 0, w.Crosswise ? 2 : 1, w.Crosswise ? 3 : 2},
				{w.Crosswise ? 1 : 0, w.Crosswise ? 3 : 2, w.Crosswise ? 0 : 3}};
			double v = 0;
			for (const auto& t : c)
				v += double((p.Hi[0] - p.Lo[0]) * (p.Hi[1] - p.Lo[1])) / 2 *
					 double(w.High[size_t(t[0])] + w.High[size_t(t[1])] + w.High[size_t(t[2])]) / 3 *
					 std::pow(g.Cell(), 3);
			if (std::abs(Volume(m) - before - v) > (rough ? 1e-4 : 1e-6) * v)
				return said(std::format("volume {} instead of {}", Volume(m), v));
		}
		if (sign > 0 || !done.empty())
			done.push_back({w, sign > 0});
		if (damaged == 1 && step == steps / 2 && !done.empty())
			done.back().first.High[0] += 1;
		if (damaged == 2 && !done.empty())
			done.back().first.Crosswise ^= true;
		if (const std::string d = Damage(m); !d.empty())
			return said(d);
		for (int i = 0; i < 25; i++)
		{
			const dvec3 at = grid.ToWorld({Real(r, 0, 16), Real(r, 0, 16), Real(r, 0, 16)}),
						way = Direction({Real(r, -1, 1), Real(r, -1, 1), Real(r, -1, 1)}) * grid.Cell();
			if (const std::string s = AlongLine(m, done, at, way, rough ? 3e-4 : mixed ? 1e-4 : 1e-5); !s.empty())
				return said(s);
		}
	}
	return {};
}

// --- low ramps, hundreds of cells long: they meet what is there at next to no angle ---
struct Step
{
	int Power, Axis;
	bool Positive;
	int64_t Plane, Lo0, Hi0, Lo1, Hi1;
	std::array<int64_t, 4> High;
	bool Crosswise;
};
const std::vector<std::vector<Step>> Known{
	// Each was refused once.
	{{0, 1, true, -148, 320, 321, 1055, 1545, {2, 2, 2, 0}, true},
		{3, 0, true, 132, -142, 238, 1, 413, {0, 2, 0, 0}, false},
		{2, 2, true, 80, 264, 501, -37, 290, {8, 8, 8, 8}, false}},
	{{0, 2, true, 0, 4, 357, -2419, -1983, {0, 0, 0, 2}, false},
		{2, 0, false, 89, -496, -89, 0, 393, {5, 5, 5, 5}, false},
		{1, 1, false, -992, 0, 2, 3, 406, {-210, -210, -210, -210}, false}},
	{{0, 0, true, 870, 0, 455, 2, 357, {1, 0, 1, 2}, false}, {1, 0, true, 436, -264, 237, 1, 418, {0, 1, 1, 1}, false},
		{1, 1, false, 0, 178, 180, 28, 533, {-1, -2, 0, 0}, true},
		{3, 0, true, 109, -2, 390, -272, 190, {98, 98, 98, 98}, false}},
	{{2, 2, false, -646, 0, 3, -155, 78, {0, 1, 0, 1}, false},
		{1, 2, false, -1292, 4, 481, -1, 1, {44, 44, 44, 44}, false},
		{1, 2, false, -1292, -365, 71, -85, 185, {0, 0, 2, 2}, false}},
	{{3, 0, false, 0, 0, 1, -3, -2, {0, 0, 0, 2}, false}, {0, 2, true, -17, -10, 456, 2, 426, {1, 0, 1, 0}, false},
		{2, 1, true, 0, -4, 362, -48, 285, {2, 2, 2, 2}, false}},
	{{3, 2, false, 0, 0, 3, -189, 59, {0, 2, 0, 0}, true},
		{0, 0, false, 24, -1513, -1511, -244, 267, {2, 0, 1, 0}, true},
		{1, 0, true, 12, -772, -396, -118, 165, {2, 2, 2, 2}, false}},
	{{3, 2, true, 0, 0, 285, 0, 493, {0, 2, 1, 0}, false},
		{3, 0, true, 1, 30, 504, -13, 378, {-193, -193, -193, -193}, false},
		{0, 1, true, 240, 0, 382, 8, 9, {5, 5, 5, 5}, false}},
	{{2, 0, true, 0, -332, 15, -246, 250, {1, 0, 2, 0}, false},
		{1, 0, true, 0, -664, -192, -492, -489, {229, 229, 229, 229}, false},
		{0, 2, true, -984, 1, 304, -384, -39, {0, 1, 0, 0}, false},
		{3, 1, true, -48, -173, 94, -33, 374, {-2, -2, -2, -2}, false}},
};
// Does it, and looks whether what came out is sound and lies where it should.
std::string Pushed(Random& r, EditMesh& m, std::vector<std::pair<Wedge, bool>>& done, const Grid& g, const Patch& p,
	const PushOptions& how, const EditMesh* first = nullptr)
{
	const Wedge w{
		p, how.ByCorners ? how.Corners : std::array{how.Steps, how.Steps, how.Steps, how.Steps}, how.Crosswise, g};
	const bool out = std::any_of(w.High.begin(), w.High.end(), [](int64_t h) { return h > 0; });
	const auto said = [&](const std::string& what) { return std::format("{}: {}", SayPush(g, w), what); };
	std::string error;
	if (out || !m.IsEmpty())
		done.push_back({w, out});
	Push(m, g, p, how, &error);
	if (!error.empty())
		return said(error);
	if (const std::string d = Damage(m); !d.empty())
		return said(d);
	const EditMesh last = Cubes(g, p, how);
	Random l(r()); // How many lines are drawn changes nothing in what is pushed next.
	for (const EditMesh* of : {&std::as_const(m), &last})
		for (int i = 0; i < 12 && !of->IsEmpty(); i++)
		{ // Lines through places close to their faces.
			const EditTriangle& t = of->Triangles[l() % of->Triangles.size()];
			double x = Real(l, 0, 1), y = Real(l, 0, 1);
			if (x + y > 1)
			{
				x = 1 - x;
				y = 1 - y;
			}
			const dvec3 at = of->Points[t.At[0]] * (1 - x - y) + of->Points[t.At[1]] * x + of->Points[t.At[2]] * y;
			if (const std::string s =
					AlongLine(m, done, at, Direction({Real(l, -1, 1), Real(l, -1, 1), Real(l, -1, 1)}), 1e-4, first);
				!s.empty())
				return said(s);
		}
	return {};
}
std::string KnownRun(int which)
{
	Random r(uint64_t(which) + 1);
	EditMesh m;
	std::vector<std::pair<Wedge, bool>> done;
	for (const Step& s : Known[size_t(which) % Known.size()])
	{
		Grid g;
		g.Power = s.Power;
		if (which >= int(Known.size()))
		{
			g = SomeGrid(r, which);
			g.Power = s.Power;
			g.IsDoubling = true;
		}
		if (const std::string w = Pushed(r, m, done, g, {s.Axis, s.Positive, s.Plane, {s.Lo0, s.Lo1}, {s.Hi0, s.Hi1}},
				{.ByCorners = true, .Corners = s.High, .Crosswise = s.Crosswise});
			!w.empty())
			return w;
	}
	return {};
}
std::string RampRun(int seed)
{
	Random r(uint64_t(seed) * 7919 + 1234);
	static constexpr double Bases[] = {0.001, 0.0033, 0.01, 0.0254, 0.03125, 0.1, 1};
	Grid g = SomeGrid(r, seed);
	g.IsDoubling = true;
	const bool any = seed % 3 == 2; // Cells of any size, from a millimetre to four metres.
	EditMesh m;
	std::vector<std::pair<Wedge, bool>> done;
	const int steps = Whole(r, 2, 25);
	for (int step = 0; step < steps; step++)
	{
		g.Power = Whole(r, 0, any ? Grid::Powers - 1 : 3);
		if (any)
		{
			g.Base = Bases[r() % 7];
			g.IsDoubling = r() % 4 != 0;
			while (g.Cell() > 4)
				--g.Power;
		}
		const dvec3 c = g.ToCells(m.IsEmpty() ? g.At : m.Points[r() % m.Points.size()]);
		Patch p;
		p.Axis = Whole(r, 0, 2);
		p.Positive = r() % 2;
		p.Plane = std::llround(c[p.Axis]);
		for (size_t k = 0; k < 2; k++)
		{
			const int most = r() % 2 ? 512 : 3;
			p.Lo[k] = std::llround(c[(p.Axis + 1 + int(k)) % 3]) - (r() % 2 ? 0 : Whole(r, 0, most));
			p.Hi[k] = p.Lo[k] + Whole(r, most == 512 ? 200 : 1, most);
		}
		PushOptions how;
		const int sign = r() % 5 < 2 ? -1 : 1;
		how.Steps = sign * Whole(r, 1, r() % 3 ? 8 : 300);
		how.ByCorners = r() % 2;
		how.Crosswise = r() % 2;
		for (int64_t& h : how.Corners)
			h = r() % 3 ? sign * Whole(r, 0, 2) : 0;
		if (const std::string w = Pushed(r, m, done, g, p, how); !w.empty())
			return std::format("step {} of {}", step, w);
		if (m.IsEmpty())
			done.clear();
	}
	return {};
}

// --- any two bodies ---
EditMesh Lathe(const std::vector<dvec2>& outline, int slices, bool smooth)
{ // x: from the axis, y: up; from the bottom to the top, both ends on the axis.
	EditMesh m;
	const uint32_t n = uint32_t(outline.size()) - 2, s = uint32_t(slices);
	for (uint32_t i = 1; i <= n; i++)
		for (uint32_t k = 0; k < s; k++)
			m.Points.push_back(
				{outline[i].x * std::cos(2 * Pi * k / s), outline[i].y, outline[i].x * std::sin(2 * Pi * k / s)});
	const uint32_t low = n * s, high = low + 1;
	m.Points.push_back({0, outline.front().y, 0});
	m.Points.push_back({0, outline.back().y, 0});
	const auto add = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t group)
	{ m.Triangles.push_back({{a, b, c}, {}, group, smooth ? 1u : 0u, 0}); };
	for (uint32_t k = 0; k < s; k++)
	{
		const uint32_t j = (k + 1) % s;
		add(low, k, j, 0);
		add(high, (n - 1) * s + j, (n - 1) * s + k, n);
		for (uint32_t i = 0; i + 1 < n; i++)
		{
			add(i * s + k, (i + 1) * s + k, (i + 1) * s + j, i + 1);
			add(i * s + k, (i + 1) * s + j, i * s + j, i + 1);
		}
	}
	return m;
}
EditMesh Ring(double big, double small, int around, int across)
{
	EditMesh m;
	const uint32_t a = uint32_t(around), c = uint32_t(across);
	for (uint32_t i = 0; i < a; i++)
		for (uint32_t k = 0; k < c; k++)
		{
			const double u = 2 * Pi * i / a, v = 2 * Pi * k / c;
			m.Points.push_back({(big + small * std::cos(v)) * std::cos(u), small * std::sin(v),
				(big + small * std::cos(v)) * std::sin(u)});
		}
	for (uint32_t i = 0; i < a; i++)
		for (uint32_t k = 0; k < c; k++)
		{
			const uint32_t p = i * c + k, q = (i + 1) % a * c + k, r = (i + 1) % a * c + (k + 1) % c,
						   t = i * c + (k + 1) % c;
			m.Triangles.push_back({{p, r, q}, {}, 0, 1, 0});
			m.Triangles.push_back({{p, t, r}, {}, 0, 1, 0});
		}
	return m;
}
EditMesh Block(const dvec3& size)
{
	EditMesh m;
	for (int i = 0; i < 8; i++)
		m.Points.push_back({i & 1 ? size.x : 0, i & 2 ? size.y : 0, i & 4 ? size.z : 0});
	static constexpr uint32_t Sides[6][4] = {
		{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
	for (uint32_t i = 0; i < 6; i++)
	{
		m.Triangles.push_back({{Sides[i][0], Sides[i][1], Sides[i][2]}, {}, i, 0, 0});
		m.Triangles.push_back({{Sides[i][0], Sides[i][2], Sides[i][3]}, {}, i, 0, 0});
	}
	return m;
}
EditMesh BodyOf(int kind, int fine)
{
	std::vector<dvec2> o;
	switch (kind)
	{
	case 0:
		return Block({1, 1, 1});
	case 1: // Ball.
		for (int i = 0; i <= fine; i++)
			o.push_back({0.7 * std::sin(Pi * i / fine), -0.7 * std::cos(Pi * i / fine)});
		return Lathe(o, fine * 2, true);
	case 2:
		return Ring(0.6, 0.25, fine * 2, fine);
	case 3:
		return Lathe({{0, -0.8}, {0.4, -0.8}, {0.4, 0.8}, {0, 0.8}}, fine * 2, false); // Cylinder.
	case 4:
		return Lathe({{0, -0.5}, {0.6, -0.5}, {0, 0.7}}, fine * 2, false); // Cone.
	case 5:
		return Block({1.5, 0.1, 1}); // Plate.
	default:
		return Lathe(
			{{0, -0.5}, {0.7, -0.5}, {0.7, 0.2}, {0.3, 0.2}, {0.3, -0.2}, {0, -0.2}}, fine * 2, false); // Bowl.
	}
}
void Place(EditMesh& m, const std::array<double, 4>& turn, const dvec3& at)
{
	Grid g;
	g.Turn = turn;
	g.At = at;
	g.Base = 1;
	g.Power = 0;
	for (dvec3& p : m.Points)
		p = g.ToWorld(p);
}
// CubeGrid on round and slanting things, on the body's own grid or on one that stands anyhow to it.
std::string FormRun(int seed)
{
	Random r(uint64_t(seed) * 104729 + 3);
	EditMesh m = BodyOf(Whole(r, 0, 6), Whole(r, 3, 14));
	Grid g = SomeGrid(r, seed);
	g.IsDoubling = true;
	Place(m, g.Turn, g.At);
	if (r() % 2)
		g.Turn = Turning(r);
	const EditMesh first = m;
	std::vector<std::pair<Wedge, bool>> done;
	const int steps = Whole(r, 1, 10);
	for (int step = 0; step < steps && !m.IsEmpty(); step++)
	{
		g.Power = Whole(r, 0, 5);
		const EditTriangle& t = m.Triangles[r() % m.Triangles.size()];
		const dvec3 n = Direction(CrossOfPoints(m, t));
		Patch p = CellAt(g, (m.Points[t.At[0]] + m.Points[t.At[1]] + m.Points[t.At[2]]) * (1 / 3.), n, n * -1.0,
			Facing::OutByFace, 0.01);
		for (int64_t& h : p.Hi)
			h += Whole(r, 0, 3);
		if (const std::string w = Pushed(r, m, done, g, p, {.Steps = Whole(r, 1, 4) * (r() % 2 ? 1 : -1)}, &first);
			!w.empty())
			return std::format("step {} of {}", step, w);
	}
	return {};
}
std::string BodyRun(int seed)
{
	Random r(uint64_t(seed) * 15485863 + 3);
	const int first = Whole(r, 0, 6), second = Whole(r, 0, 6), fineA = Whole(r, 3, 14), fineB = Whole(r, 3, 14);
	EditMesh a = BodyOf(first, fineA), b = BodyOf(second, seed % 5 == 0 ? fineA : fineB);
	const dvec3 far{Real(r, -1, 1) * (seed % 3 ? 0 : 900), 0, seed % 3 ? 0 : Real(r, -900, 900)};
	const auto turnA = seed % 2 ? Turning(r) : std::array<double, 4>{0, 0, 0, 1};
	dvec3 by{Real(r, -0.9, 0.9), Real(r, -0.9, 0.9), Real(r, -0.9, 0.9)};
	std::string how = "anyhow";
	bool nearly = false;
	if (seed % 5 == 0)
	{ // Touching: turned alike, moved by what makes faces, edges and corners meet.
		static constexpr double Steps[] = {0, 0.1, 0.2, 0.25, 0.4, 0.5, 0.7, 0.8, 1, 1.4};
		for (int k = 0; k < 3; k++)
			by[k] = r() % 2 ? 0 : Steps[r() % 10] * (r() % 2 ? 1 : -1);
		how = "touching";
		if (r() % 4 == 0)
		{
			b = a;
			by = {};
			how = "the same";
		}
		Grid g;
		g.Turn = turnA;
		g.Base = 1;
		g.Power = 0;
		by = g.ToWorld(by);
		if (seed % 10 == 0 && how == "touching")
		{ // Or nearly so.
			nearly = true;
			const double little = std::pow(10, Real(r, -8, -2));
			by = by + dvec3{Real(r, -1, 1), Real(r, -1, 1), Real(r, -1, 1)} * little;
			how = std::format("nearly touching ({:.2g})", little);
		}
		Place(b, turnA, far + by);
	}
	else
		Place(b, seed % 5 == 1 ? turnA : Turning(r), far + by);
	Place(a, turnA, far);
	const auto said = [&](const std::string& what)
	{
		return std::format(
			"body {} and {}, {}, moved {:.3f} {:.3f} {:.3f}: {}", first, second, how, by.x, by.y, by.z, what);
	};
	EditMesh out[3];
	std::string error;
	for (int op = 0; op < 3; op++)
	{
		if (!Combine(a, b, Joining(op), out[op], &error))
			return said(std::format("operation {}: {}", op, error));
		if (const std::string d = Damage(out[op], nearly ? 1e-8 : 1e-6); !d.empty())
			return said(std::format("operation {}: {}", op, d));
	}
	const double va = Volume(a), vb = Volume(b), unite = Volume(out[0]), minus = Volume(out[1]),
				 both = out[2].IsEmpty() ? 0 : Volume(out[2]);
	if (const double most = seed % 3 == 0 ? 3e-4
							: nearly      ? 1e-4
										  : 1e-5;
		std::abs(va + vb - unite - both) > most || std::abs(va - both - minus) > most)
		return said(std::format("volumes {} {} -> {} {} {}", va, vb, unite, minus, both));
	for (int i = 0; i < 40; i++)
	{ // Along lines: what each says there.
		const dvec3 at = far + dvec3{Real(r, -1, 1), Real(r, -1, 1), Real(r, -1, 1)},
					way = Direction({Real(r, -1, 1), Real(r, -1, 1), Real(r, -1, 1)});
		const auto spans = [&](const EditMesh& m)
		{
			Spans s;
			int in = 0;
			for (const auto& [f, enters] : Crossings(m, at, way))
			{
				if (in == 0)
					s.push_back({f, f});
				in += enters;
				s.back().second = f;
			}
			return s;
		};
		const Spans sa = spans(a), sb = spans(b),
					should[3] = {Together(sa, sb), Without(sa, sb), Without(sa, Without(sa, sb))};
		for (int op = 0; op < 3; op++)
		{
			const Spans is = spans(out[op]);
			if (const double apart = LengthOf(Without(should[op], is)) + LengthOf(Without(is, should[op]));
				apart > 1e-3)
				return said(std::format("operation {}: a line goes through {:.5f} of it, and should through {:.5f}", op,
					LengthOf(is), LengthOf(should[op])));
		}
	}
	if (how == "the same" && (out[1].Triangles.size() || std::abs(unite - va) > 1e-6))
		return said("a body and itself are not itself");
	std::set<uint32_t> groups;
	for (const EditTriangle& t : out[0].Triangles)
		groups.insert(t.Group);
	if (!out[0].IsEmpty() && *groups.rbegin() >= a.FreeGroup() + b.FreeGroup())
		return said("groups of nobody");
	return {};
}
// Blocks that stand far out in the level, each with a place of its own in floats: what touches does so only to a tenth
// of a millimetre.
std::string FarRun(int seed)
{
	Random r(uint64_t(seed) * 86028121 + 1);
	Grid g = SomeGrid(r, seed);
	g.Base = 0.1;
	g.Power = 0;
	g.IsDoubling = true;
	const double c = g.Cell();
	const dvec3 x = g.Axis(0), y = g.Axis(1), z = g.Axis(2);
	Cells cells;
	EditMesh m;
	const int blocks = Whole(r, 2, 8);
	for (int step = 0; step < blocks; step++)
	{
		std::array<int, 3> lo, size;
		for (size_t k = 0; k < 3; k++)
		{
			size[k] = Whole(r, 2, 12);
			lo[k] = Whole(r, 1, Cells::N - 1 - size[k]);
		}
		const dvec3 at = g.ToWorld({double(lo[0]), double(lo[1]), double(lo[2])});
		EditMesh b = Block(dvec3{double(size[0]), double(size[1]), double(size[2])} * c);
		const dmat4 by(glm::dvec4(x, 0), glm::dvec4(y, 0), glm::dvec4(z, 0), glm::dvec4(at, 1));
		Move(b, by);
		const bool add = step == 0 || r() % 3;
		for (int i = lo[0]; i < lo[0] + size[0]; i++)
			for (int j = lo[1]; j < lo[1] + size[1]; j++)
				for (int k = lo[2]; k < lo[2] + size[2]; k++)
					cells.Of(i, j, k) = add;
		std::string error;
		const auto said = [&](const std::string& what)
		{ return std::format("block {}, {:.0f} m out: {}", step, glm::length(g.At), what); };
		if (!Combine(m, b, add ? Joining::Unite : Joining::Subtract, m, &error))
			return said(error);
		if (const std::string d = Damage(m); !d.empty())
			return said(d);
		const double a = double(cells.Faces()) * c * c, v = double(cells.Count()) * c * c * c;
		if (std::abs(Volume(m) - v) > 3e-4 * (a + 1e-3))
			return said(std::format("volume {} instead of {}", Volume(m), v));
		if (std::abs(Area(m) - a) > 1e-2 * (a + 1e-3))
			return said(std::format("area {} instead of {}", Area(m), a));
		for (int i = 0; i < 40; i++)
		{
			const int p[3] = {Whole(r, 0, Cells::N - 1), Whole(r, 0, Cells::N - 1), Whole(r, 0, Cells::N - 1)};
			if (Around(m, g.ToWorld({p[0] + 0.5, p[1] + 0.5, p[2] + 0.5})) != int(cells.At(p[0], p[1], p[2])))
				return said("a cell is on the wrong side");
		}
	}
	return {};
}
// What nobody should hand over, and somebody will: it may be refused, then nothing has changed; or what comes out is
// sound.
std::string OddRun(int seed)
{
	Random r(uint64_t(seed) * 49979687 + 9);
	const int kind = seed % 10;
	const auto at = [&](EditMesh m, const dvec3& by)
	{
		for (dvec3& p : m.Points)
			p = p + by;
		return m;
	};
	EditMesh a = BodyOf(Whole(r, 0, 6), Whole(r, 3, 8)), b = BodyOf(Whole(r, 0, 6), Whole(r, 3, 8));
	double va = -1; // Where it is sure what it holds.
	switch (kind)
	{
	case 0:
		Append(a, at(Block({1, 1, 1}), {Real(r, -0.8, 0.8), Real(r, -0.8, 0.8), 0.3}));
		break; // Overlaps itself.
	case 1:
	{
		EditMesh inner = at(Block({1, 1, 1}), {1, 1, 1});
		Flip(inner);
		a = Block({3, 3, 3});
		Append(a, inner);
		a = at(a, {-1, -1, -1});
		va = 26;
		break;
	} // a hollow.
	case 2:
		a = Block({1, 1, 1});
		Append(a, at(Block({1, 1, 1}), {1.5, 0, 0}));
		va = 2;
		break;
	case 3:
		Flip(a);
		break;
	case 4:
		a = Block({1, 1, 1});
		Append(a, at(Block({1, 1, 1}), {1, 0, r() % 2 ? 0 : 0.5}));
		va = 2;
		break; // Two that touch: a wall inside.
	case 5:
		a = {};
		a.Points = {{0, 0, 0}, {1, 0, 0}, {0, 0.7, 1}};
		a.Triangles = {{{0, 1, 2}, {}, 0, 0, 0}, {{0, 2, 1}, {}, 1, 0, 0}};
		break; // No volume.
	case 6:
	{
		const double by = std::pow(10, Real(r, -7, 6));
		for (dvec3& p : a.Points)
			p = p * by;
		if (r() % 2)
			for (dvec3& p : b.Points)
				p = p * by;
		break;
	}
	case 7:
		a.Points[r() % a.Points.size()][Whole(r, 0, 2)] = r() % 2 ? std::nan("") : HUGE_VAL;
		break;
	case 8:
		a.Triangles[r() % a.Triangles.size()].At[r() % 3] = uint32_t(r());
		break;
	default:
		if (r() % 2)
			a.Triangles.pop_back();
		else
			for (dvec3& p : a.Points)
				p = p + dvec3{Real(r, -1, 1), Real(r, -1, 1), Real(r, -1, 1)} * 0.3;
		break; // a crumpled one.
	}
	if (kind != 1 && kind != 2)
		Place(b, Turning(r), {Real(r, -0.5, 0.5), Real(r, -0.5, 0.5), Real(r, -0.5, 0.5)});
	else
		b = at(b, {Real(r, -0.5, 1), Real(r, -0.5, 1), Real(r, -0.5, 1)});
	double held[3] = {};
	for (int op = 0; op < 3; op++)
	{
		const auto said = [&](const std::string& what)
		{ return std::format("kind {}, operation {}: {}", kind, op, what); };
		EditMesh out = Block({7, 7, 7});
		std::string error;
		const auto start = std::chrono::steady_clock::now();
		const bool did = Combine(a, b, Joining(op), out, &error);
		if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() > 2)
			return said("it takes too long");
		if (did ? !error.empty() : error.empty())
			return said(did ? "done, and an error" : "refused without a word");
		if (!did)
		{
			if (out.Points.size() != 8 || std::abs(Volume(out) - 343) > 1e-9)
				return said("refused, and the mesh has changed");
			if (kind == 1 || kind == 2 || kind == 4)
				return said(error);
			continue;
		}
		if (kind == 7 || kind == 8)
			return said("done with what is no body");
		if (!IsClosed(out))
			return said("an open body came out");
		for (const dvec3& p : out.Points)
			if (!std::isfinite(glm::dot(p, p)))
				return said("no number came out");
		if (kind == 1 || kind == 2)
			if (const std::string d = Damage(out); !d.empty())
				return said(d);
		held[op] = out.IsEmpty() ? 0 : Volume(out);
	}
	if (va > 0 && (std::abs(held[0] + held[2] - va - Volume(b)) > 1e-4 || std::abs(held[1] + held[2] - va) > 1e-4))
		return std::format("kind {}: volumes {} {} -> {} {} {}", kind, va, Volume(b), held[0], held[1], held[2]);
	// The tidying and pushing of it must come to an end too.
	EditMesh c = a, d = a;
	Tidy(c);
	Grid g;
	g.Power = 3;
	for (int i = 0; i < 6; i++)
	{
		Patch p;
		p.Axis = i % 3;
		p.Positive = r() % 2;
		p.Plane = Whole(r, -3, 3);
		p.Lo = {Whole(r, -4, 1), Whole(r, -4, 1)};
		p.Hi = {p.Lo[0] + 3, p.Lo[1] + 2};
		PushOptions how;
		how.Steps = r() % 2 ? 2 : -2;
		std::string error;
		const size_t before = d.Triangles.size();
		if (const bool did = Push(d, g, p, how, &error);
			(kind == 7 || kind == 8) && (did || error.empty() || d.Triangles.size() != before))
			return std::format("kind {}: pushed what is no body", kind);
	}
	g.At.x = std::nan("");
	EditMesh none;
	std::string error;
	if (Push(none, g, {}, {}, &error) || error.empty() || !none.IsEmpty())
		return "pushed on a grid that is nowhere";
	for (const EditMesh* m : {&c, &d})
		for (const EditTriangle& t : m->Triangles)
			for (const uint32_t p : t.At)
				if (kind != 7 && kind != 8 &&
					(p >= m->Points.size() || !std::isfinite(glm::dot(m->Points[p], m->Points[p]))))
					return std::format("kind {}: tidying or pushing leaves no numbers", kind);
	return {};
}
// Many bodies one after the other into one.
std::string HeapRun(int seed)
{
	Random r(uint64_t(seed) * 32452843 + 7);
	EditMesh m = Block({3, 1, 3});
	for (int step = 0; step < 14; step++)
	{
		EditMesh b = BodyOf(Whole(r, 0, 6), Whole(r, 3, 10));
		Place(b, Turning(r), {Real(r, 0, 3), Real(r, 0, 1.5), Real(r, 0, 3)});
		const Joining op = r() % 2 ? Joining::Unite : Joining::Subtract;
		std::string error;
		EditMesh both;
		const double before = Volume(m), with = Volume(b);
		if (!Combine(m, b, Joining::Intersect, both, &error))
			return std::format("step {}: {}", step, error);
		if (!Combine(m, b, op, m, &error))
			return std::format("step {}: {}", step, error);
		if (const std::string d = Damage(m, 1e-7); !d.empty())
			return std::format("step {}: {}", step, d);
		const double should = op == Joining::Unite ? before + with - (both.IsEmpty() ? 0 : Volume(both))
												   : before - (both.IsEmpty() ? 0 : Volume(both));
		if (std::abs(Volume(m) - should) > 1e-5 * (step + 1))
			return std::format("step {}: volume {} instead of {}", step, Volume(m), should);
	}
	return {};
}

// --- six bodies with a spot of 3 to 85 mm3 beside an edge that lies on the wrong side: it must not grow ---
struct SeedPush
{
	dvec3 At{0.0};
	std::array<double, 4> Turn;
	Step Push;
};
struct Seed
{
	dvec3 Spot{0.0};
	double Most; // m3 within 2 cm of it, as when it was written down.
	std::vector<SeedPush> Pushes;
	Form Kind = Form::Count; // What they began with, where there was something.
	std::vector<double> Values{};
	MakeOptions How{};
	std::array<float, 12> Place{};
};
const std::vector<Seed> Seeds{
	{{24.717214, 0.114233, 160.615810}, 1.4e-8,
		{{{25.243477, -0.48714274, 159.99355}, {-0.27594171, -0.26089912, -0.14896652, 0.91301522},
			{3, 2, true, 0, -1, 0, -1, 0, {4, 4, 4, 4}, false}}},
		Form::Box, {1, 1, 1.5, 1, 1, 23}, {FaceKind::Shape, PivotKind::Top},
		{0.535200477f, -0.0836169496f, 0.3648341f, 0.632143557f, 1.22071159f, -0.647558272f, -0.273026735f,
			0.402830094f, 0.492847204f, 26.078928f, 0.530219376f, 159.138168f}},
	{{-117.525526, -1.702986, -157.668542}, 5.5e-8,
		{{{-117.74235, -1.7922113, -157.29429}, {0.42043859, 0.49635137, -0.53042796, 0.54361097},
			{2, 2, true, 0, 0, 4, -1, 2, {-1, -1, -1, -1}, false}}},
		Form::Sphere, {1.5, 1, 1, 17, 4}, {FaceKind::Quads, PivotKind::Top},
		{-0.0554370172f, -0.159322381f, -0.985668898f, 0.994063437f, 0.0837551281f, -0.0694472343f, 0.0936193168f,
			-0.983667374f, 0.153733417f, -116.708595f, -0.806300402f, -157.249054f}},
	{{-30.602666, -3.048511, 22.248451}, 8.6e-8,
		{{{-30.695534, -3.0475111, 22.186429}, {0, 0.47139674, 0, 0.88192126},
			{4, 0, false, 0, -1, 2, 0, 4, {3, 3, 3, 3}, false}}},
		Form::Arrow, {2, 2, 0.6, 1.2, 16}, {FaceKind::Quads, PivotKind::Top},
		{1, 0, 0, 0, 1, 0, 0, 0, 1, -32.0285873f, -1.09751105f, 23.6548138f}},
	{{4.428650, 12.175564, 3.597437}, 7.2e-8,
		{{{6.99618, 2.75529, -0.973105}, {-0.0808845, -0.541515, -0.0524462, 0.835146},
			 {6, 1, true, 4, 4, 5, 2, 3, {1, 0, 0, 0}, false}},
			{{2.90169, 12.5242, 4.55084}, {-0.0824866, -0.567392, -0.0498887, 0.817786},
				{6, 2, false, 0, -1, 0, 0, 1, {1, 1, 1, 1}, false}}}},
	{{80.419446, 4.729804, -186.414654}, 5.7e-8,
		{{{80.629, 4.66732, -186.259}, {0, 0, 0, 1}, {3, 1, false, 0, -3, -1, -1, 0, {1, 0, 0, 0}, false}},
			{{80.629, 4.66732, -186.259}, {0, 0, 0, 1}, {0, 2, true, 4, -432, 18, -135, 195, {2, 0, 2, 0}, true}},
			{{80.629, 4.66732, -186.259}, {0, 0, 0, 1}, {1, 0, true, -4, 0, 1, -4, 466, {6, 6, 6, 6}, false}},
			{{80.629, 4.66732, -186.259}, {0, 0, 0, 1}, {2, 2, true, -2, -5, -2, 0, 283, {2, 0, 1, 0}, true}}}},
	{{23.886495, 12.847633, -12.239050}, 3.4e-9,
		{{{58.4645, -2.87212, 13.3213}, {0, 0.894825, 0, -0.446418},
			 {3, 1, false, 62, -233, 172, -49, 295, {257, 257, 257, 257}, false}},
			{{58.4645, -2.87212, 13.3213}, {0, 0.894825, 0, -0.446418},
				{0, 2, true, 1376, 12, 14, 280, 721, {-4, -4, -4, -4}, false}},
			{{58.4645, -2.87212, 13.3213}, {0, 0.894825, 0, -0.446418},
				{0, 2, false, 1376, 12, 13, 492, 908, {8, 8, 8, 8}, false}},
			{{58.4645, -2.87212, 13.3213}, {0, 0.894825, 0, -0.446418},
				{1, 2, true, 688, -15, 344, 248, 251, {2, 2, 1, 0}, false}}}},
};
std::string SeedRun(int which)
{
	const Seed& s = Seeds[size_t(which)];
	EditMesh m;
	if (s.Kind != Form::Count)
	{
		m = Make(s.Kind, s.Values, s.How);
		const auto& f = s.Place;
		for (dvec3& p : m.Points)
			p = dvec3{f[0], f[1], f[2]} * p.x + dvec3{f[3], f[4], f[5]} * p.y + dvec3{f[6], f[7], f[8]} * p.z +
				dvec3{f[9], f[10], f[11]};
	}
	const EditMesh first = m;
	std::vector<std::pair<Wedge, bool>> done;
	for (const auto& [at, turn, d] : s.Pushes)
	{
		const Grid g{.At = at, .Turn = turn, .Power = d.Power};
		const Patch p{d.Axis, d.Positive, d.Plane, {d.Lo0, d.Lo1}, {d.Hi0, d.Hi1}};
		std::string error;
		Push(m, g, p, {.ByCorners = true, .Corners = d.High, .Crosswise = d.Crosswise}, &error);
		if (!error.empty())
			return error;
		done.push_back(
			{{p, d.High, d.Crosswise, g}, std::any_of(d.High.begin(), d.High.end(), [](int64_t h) { return h > 0; })});
	}
	if (const std::string d = Damage(m, 1e-7); !d.empty())
		return d;
	// Along many lines side by side: where the body is, and where it should be.
	constexpr int Lines = IsFast ? 400 : 100;
	constexpr double Half = 0.02;
	const dvec3 way = Direction({0.4129, 0.7713, 0.4843}), u = Direction(glm::cross(way, {1, 0, 0})),
				v = glm::cross(way, u);
	double off = 0, flattest = 1;
	for (int i = 0; i < Lines * Lines; i++)
	{
		const dvec3 from = s.Spot + u * ((i % Lines + 0.5) / Lines * 2 - 1) * Half +
						   v * ((i / Lines + 0.5) / Lines * 2 - 1) * Half - way * Half;
		bool grazed = false;
		const auto through = [&](const EditMesh& of)
		{
			Spans out;
			int in = 0;
			for (const auto& [far, enters] : Crossings(of, from, way))
			{
				if (in == 0 && enters > 0)
					out.push_back({far, far});
				if (in > 0)
					out.back().second = far;
				in += enters;
			}
			grazed = grazed || in != 0;
			return out;
		};
		Spans should = through(first);
		const Spans is = through(m), here{{0, 2 * Half}};
		for (const auto& [wedge, added] : done)
			should = added ? Together(should, wedge.On(from, way, flattest))
						   : Without(should, wedge.On(from, way, flattest));
		const Spans amiss = Together(Without(should, is), Without(is, should));
		if (!grazed)
			off += 2 * Half - LengthOf(Without(here, amiss));
	}
	off *= std::pow(2 * Half / Lines, 2);
	return off > s.Most ? std::format("{:.3g} mm3 lie on the wrong side, and were {:.3g}", off * 1e9, s.Most * 1e9)
						: "";
}

// --- lines ---
std::string LineRun(int seed)
{
	Random r(uint64_t(seed) * 49979687 + 1);
	Spline s;
	s.IsClosed = r() % 2;
	const int n = Whole(r, 2, 9);
	const auto any = [&](double most)
	{ return dvec3{Real(r, -most, most), Real(r, -most, most), Real(r, -most, most)}; };
	for (int i = 0; i < n; i++)
		s.Knots.push_back({any(20), any(4), any(4), r() % 4 == 0});
	if (PiecesOf(s) != size_t(n - !s.IsClosed))
		return "so many pieces are not there";
	const auto at = [&](size_t i, double t) // By halving.
	{
		const SplineKnot &a = s.Knots[i], &b = s.Knots[(i + 1) % s.Knots.size()];
		dvec3 p[4] = {a.At, a.At + a.Out, b.At + b.In, b.At};
		for (int k = 3; k > 0; k--)
			for (int j = 0; j < k; j++)
				p[j] = p[j] * (1 - t) + p[j + 1] * t;
		return p[0];
	};
	for (const double within : {0.3, 0.01})
	{
		const std::vector<dvec3> line = LineOf(s, within);
		for (size_t i = 0; i < PiecesOf(s); i++)
			for (int k = 0; k <= 100; k++)
			{
				const dvec3 p = at(i, k / 100.);
				if (glm::length(p - Along(s, double(i) + std::min(k / 100., 0.999999999))) > 1e-6)
					return "along() goes somewhere else";
				double near = 1e300;
				for (size_t j = 0; j + !s.IsClosed < line.size(); j++)
				{
					const dvec3 a = line[j], way = line[(j + 1) % line.size()] - a;
					near = std::min(near,
						glm::length(
							a + way * std::clamp(glm::dot(p - a, way) / std::max(glm::dot(way, way), 1e-30), 0., 1.) -
							p));
				}
				if (near > within)
					return std::format("lineOf leaves the line by {:.4f} and may by {}", near, within);
			}
		if (within < 0.02 && line.size() > size_t(n) * 600)
			return std::format("lineOf makes {} points", line.size());
	}
	Spline back;
	// Round lines through round points; corners stay as they are.
	Spline o;
	o.IsClosed = r() % 2;
	double a = 0;
	const double rough = Real(r, 0, 0.5);
	while (a < (o.IsClosed ? 2 * Pi - 0.6 : 4.5))
	{
		o.Knots.push_back({{3 * std::cos(a), 1, 3 * std::sin(a)}, {}, {}, false});
		a += Real(r, 0.6 - rough * 0.5, 0.6 + rough * 0.5);
	}
	Smooth(o);
	for (const dvec3& p : LineOf(o, 0.0005))
		if (std::abs(std::hypot(p.x, p.z) - 3) > 0.01 || std::abs(p.y - 1) > 1e-9)
			return std::format("a circle has a dent of {:.4f}", std::hypot(p.x, p.z) - 3);
	const Spline was = s;
	Smooth(s);
	for (size_t i = 0; i < s.Knots.size(); i++)
	{
		const SplineKnot &k = s.Knots[i], &w = was.Knots[i];
		if (k.Corner && !(k == w))
			return "smooth changes a corner";
		if (k.Corner)
			continue;
		if (!(k.At == w.At) || !std::isfinite(glm::length(k.In) + glm::length(k.Out)))
			return "smooth moves a knot";
		if (glm::length(k.In) > 0 && glm::length(k.Out) > 0 && glm::dot(Direction(k.In), Direction(k.Out)) > -1 + 1e-9)
			return "smooth leaves a kink";
	}
	// How far the line bows out beside the straight way from point to point: a third of it at most, however sharp the
	// turns.
	for (SplineKnot& k : s.Knots)
		k.Corner = false;
	Smooth(s);
	double bow = 0;
	for (size_t i = 0; i < PiecesOf(s); i++)
	{
		const dvec3 from = s.Knots[i].At, chord = s.Knots[(i + 1) % s.Knots.size()].At - from;
		for (int k = 0; k <= 100; k++)
		{
			const dvec3 p = at(i, k / 100.) - from;
			bow =
				std::max(bow, glm::length(p - chord * std::clamp(glm::dot(p, chord) / glm::dot(chord, chord), 0., 1.)) /
								  glm::length(chord));
		}
	}
	if (bow > 1 / 3.)
		return std::format("smooth bows out by {:.2f} of the way between two points", bow);
	// Where it runs gently, as the rail of a camera does: the tangent of the circle through three neighbours, and the
	// handles of its arcs.
	Spline e;
	dvec3 to{0, 0, 1};
	for (dvec3 q{0.0}; e.Knots.size() < 6; q = q + to * Real(r, 4, 6), to = Direction(to + any(0.35)))
		e.Knots.push_back({q, {}, {}, false});
	Smooth(e);
	for (size_t i = 1; i < 5; i++)
	{
		const dvec3 b = e.Knots[i].At, last = e.Knots[i - 1].At - b, next = e.Knots[i + 1].At - b,
					up = glm::cross(next, last);
		const dvec3 middle =
						(glm::cross(up, last) * glm::dot(next, next) - glm::cross(up, next) * glm::dot(last, last)) *
						(0.5 / glm::dot(up, up)),
					way = Direction(glm::cross(middle, up)); // From b.
		for (const auto& [handle, chord] : {std::pair{e.Knots[i].Out, next}, std::pair{e.Knots[i].In, last}})
		{
			const double half = std::asin(glm::length(chord) / 2 / glm::length(middle));
			const dvec3 should =
				way * ((glm::dot(chord, way) < 0 ? -1 : 1) * 4 / 3. * std::tan(half / 2) * glm::length(middle));
			if (glm::length(handle - should) > 1e-6)
				return std::format("a gentle line runs {:.6f} m beside its circle", glm::length(handle - should));
		}
	}
	return {};
}
// --- tidy and what is asked of a mesh ---
std::string TidyRun(int seed)
{
	Random r(uint64_t(seed) * 86028121 + 9);
	Grid g = SomeGrid(r, seed);
	g.IsDoubling = true;
	g.Power = 4;
	EditMesh m;
	for (int i = 0; i < 12; i++)
	{
		Patch p;
		p.Axis = Whole(r, 0, 2);
		p.Plane = Whole(r, 0, 5);
		for (size_t k = 0; k < 2; k++)
		{
			p.Lo[k] = Whole(r, 0, 6);
			p.Hi[k] = p.Lo[k] + Whole(r, 1, 5);
		}
		PushOptions how;
		how.Steps = r() % 4 ? Whole(r, 1, 4) : -1;
		CHECK(Modelling::Push(m, g, p, how));
	}
	const double v = Volume(m), a = Area(m);
	const size_t points = m.Points.size(), triangles = m.Triangles.size();
	// To crumbs: triangles cut at any place of an edge or inside, each side for itself; every triangle with points of
	// its own that are a little off.
	EditMesh crumbs = m;
	for (int i = 0; i < 300; i++)
	{
		const size_t t = size_t(r() % crumbs.Triangles.size()), k = size_t(r() % 3);
		const EditTriangle from = crumbs.Triangles[t];
		const auto mix = [&](double x, double y, double z, dvec3& p, vec2& uv)
		{
			p = crumbs.Points[from.At[0]] * x + crumbs.Points[from.At[1]] * y + crumbs.Points[from.At[2]] * z;
			uv = {float(from.Uv[0].x * x + from.Uv[1].x * y + from.Uv[2].x * z),
				float(from.Uv[0].y * x + from.Uv[1].y * y + from.Uv[2].y * z)};
		};
		dvec3 p{0.0};
		vec2 uv;
		const double f = Real(r, 0.2, 0.8);
		const bool inside = r() % 2;
		double w[3] = {inside ? 0.3 : 0, inside ? 0.3 : 0, inside ? 0.4 : 0};
		if (!inside)
		{
			w[k] = f;
			w[(k + 1) % 3] = 1 - f;
		}
		mix(w[0], w[1], w[2], p, uv);
		if (glm::length(CrossOfPoints(crumbs, from)) < 1e-3)
			continue;
		const uint32_t n = uint32_t(crumbs.Points.size());
		crumbs.Points.push_back(p);
		for (size_t j = 0; j < 3; j++)
		{
			if (!inside && j == k)
				continue;
			EditTriangle part = from;
			part.At = {from.At[j], from.At[(j + 1) % 3], n};
			part.Uv = {from.Uv[j], from.Uv[(j + 1) % 3], uv};
			if (j == (inside ? 0 : (k + 1) % 3))
				crumbs.Triangles[t] = part;
			else
				crumbs.Triangles.push_back(part);
		}
	}
	EditMesh apart;
	for (EditTriangle t : crumbs.Triangles)
	{
		for (uint32_t& p : t.At)
		{
			apart.Points.push_back(crumbs.Points[p] + dvec3{Real(r, -1, 1), Real(r, -1, 1), Real(r, -1, 1)} * 1e-6);
			p = uint32_t(apart.Points.size() - 1);
		}
		apart.Triangles.push_back(t);
	}
	const EditMesh was = apart;
	Tidy(apart);
	if (const std::string d = Damage(apart); !d.empty())
		return d;
	if (std::abs(Volume(apart) - v) > 1e-4 * v || std::abs(Area(apart) - a) > 1e-4 * a)
		return "the shape has changed";
	if (apart.Points.size() > points || apart.Triangles.size() > triangles)
		return std::format("{} points and {} triangles of what was {} and {}", apart.Points.size(),
			apart.Triangles.size(), points, triangles);
	// Borders() against each pair of triangles, findHit() against each triangle.
	std::set<std::pair<uint32_t, uint32_t>> lines, should;
	for (const auto& e : Borders(m))
		lines.insert(std::minmax(e[0], e[1]));
	for (size_t i = 0; i < m.Triangles.size(); i++)
		for (size_t k = 0; k < 3; k++)
		{
			const uint32_t p = m.Triangles[i].At[k], q = m.Triangles[i].At[(k + 1) % 3];
			size_t same = 0, others = 0;
			for (size_t j = 0; j < m.Triangles.size(); j++)
				for (size_t l = 0; l < 3; l++)
					if (j != i &&
						std::minmax(m.Triangles[j].At[l], m.Triangles[j].At[(l + 1) % 3]) == std::minmax(p, q))
						++(m.Triangles[j].Group == m.Triangles[i].Group ? same : others);
			if (same != 1 || others)
				should.insert(std::minmax(p, q));
		}
	if (lines != should)
		return std::format("borders() gives {} edges instead of {}", lines.size(), should.size());
	for (int i = 0; i < 50; i++)
	{
		const dvec3 from = g.ToWorld({Real(r, -4, 12), Real(r, -4, 12), Real(r, -4, 12)}),
					way = dvec3{Real(r, -1, 1), Real(r, -1, 1), Real(r, -1, 1)} * Real(r, 0.1, 9);
		for (const bool cull : {true, false})
		{
			const auto all = Crossings(m, from, way);
			const auto first = std::find_if(
				all.begin(), all.end(), [&](const auto& c) { return c.first > 0 && (!cull || c.second > 0); });
			const auto h = FindHit(m, from, way, cull);
			if (h.has_value() != (first != all.end()) ||
				(h && (std::abs(h->Distance - first->first) > 1e-7 ||
						  glm::length(h->At - from - way * h->Distance) > 1e-7 ||
						  glm::length(h->Normal - Direction(CrossOfPoints(m, m.Triangles[h->Triangle]))) > 1e-9)))
				return "findHit() finds something else";
		}
	}
	return {};
}

// --- the picture on cubes ---
// It lies as if all of it had been painted from the grid's first origin, so that its lines meet the cubes' edges and go
// on round corners, wherever that is and though the origin goes to other corners of the cells in between.
std::string PictureRun(int seed, bool damaged = false)
{
	Random r(uint64_t(seed) * 15485863 + 3);
	Grid g = SomeGrid(r, seed), first = g;
	g.IsDoubling = true;
	g.Power = Whole(r, 3, 6); // 25 cm to 2 m.
	EditMesh m;
	for (int step = 0; step < 12; step++)
	{
		Patch p;
		p.Axis = Whole(r, 0, 2);
		p.Positive = r() % 2;
		p.Plane = Whole(r, -3, 3);
		for (size_t k = 0; k < 2; k++)
		{
			p.Lo[k] = Whole(r, -3, 2);
			p.Hi[k] = p.Lo[k] + Whole(r, 1, 3);
		}
		if (m.IsEmpty())
			first = g;
		std::string error;
		Push(m, g, p, {.Steps = r() % 4 ? Whole(r, 1, 3) : -1, .KeepSides = seed % 3 != 0}, &error);
		if (!error.empty())
			return error;
		EditMesh own = m;
		for (dvec3& at : own.Points)
			at = first.ToCells(at) * first.Cell() + dvec3{damaged ? 0.1 : 0, 0, 0};
		MapUv(own, 1);
		for (size_t i = 0; i < m.Triangles.size(); i++)
			for (size_t k = 0; k < 3; k++)
				if (const auto &a = m.Triangles[i].Uv[k], &b = own.Triangles[i].Uv[k];
					std::hypot(double(a.x) - b.x, double(a.y) - b.y) > 2e-3)
					return std::format("step {}: the picture lies at {} {} instead of {} {}", step, a.x, a.y, b.x, b.y);
		g.At = g.ToWorld({double(Whole(r, -2, 2)), double(Whole(r, -2, 2)), double(Whole(r, -2, 2))});
	}
	return {};
}

// --- cells ---
std::string CellRun(int seed)
{
	Random r(uint64_t(seed) * 122949823 + 13);
	Grid g = SomeGrid(r, seed);
	g.Power = Whole(r, 0, Grid::Powers - 1);
	static constexpr double Rows[] = {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000};
	if (std::abs(g.Cell() - (g.IsDoubling ? 3.125 * std::pow(2, g.Power) : Rows[g.Power]) / 100) > 1e-12)
		return "the size of a cell";
	// Against the engine's own turning.
	const dvec3 c{Real(r, -40, 40), Real(r, -40, 40), Real(r, -40, 40)};
	const quat turn(float(g.Turn[3]), float(g.Turn[0]), float(g.Turn[1]), float(g.Turn[2]));
	if (glm::length(g.ToWorld(c) - g.At - dvec3(turn * vec3(c)) * g.Cell()) > 1e-4 * g.Cell())
		return "a grid is turned another way than a matrix would";
	const double most = 1500 / g.Cell();
	const dvec3 cells{
		std::floor(Real(r, -most, most)), std::floor(Real(r, -most, most)), std::floor(Real(r, -most, most))};
	if (glm::length(g.ToCells(g.ToWorld(cells)) - cells) > 1e-9 * most)
		return "there and back";
	// A point of a surface that lies near a plane, seen by somebody; and what is meant when it lies between two.
	const int axis = Whole(r, 0, 2);
	const bool front = r() % 2, seen = r() % 4 != 0;
	const double beside = r() % 3 == 0 ? Real(r, 0.1, 0.9) : Real(r, -0.009, 0.009);
	dvec3 at = cells, normal{Real(r, -0.5, 0.5), Real(r, -0.5, 0.5), Real(r, -0.5, 0.5)}, way;
	for (int k = 0; k < 3; k++)
		at[k] += k == axis ? beside : Real(r, 0.05, 0.95);
	normal[axis] = front ? 1 : -1;
	for (int k = 0; k < 3; k++)
		way[k] = Real(r, -0.5, 0.5);
	way[axis] = front == seen ? -1 : 1;
	for (const Facing facing : {Facing::OutByFace, Facing::InByFace, Facing::OutByView, Facing::InByView})
	{
		const bool view = facing >= Facing::OutByView, in = facing == Facing::InByFace || facing == Facing::InByView,
				   positive = view ? way[axis] < 0 : front;
		const dvec3 o = g.ToWorld({});
		const Patch p =
			CellAt(g, g.ToWorld(at), Direction(g.ToWorld(normal) - o), Direction(g.ToWorld(way) - o), facing, 0.01);
		if (p.Axis != axis || p.Positive != positive)
			return "cellAt looks somewhere else";
		const int64_t base = int64_t(cells[axis]), plane = beside < 0.05 ? base : positive == in ? base + 1 : base;
		if (p.Plane != plane)
			return std::format("cellAt says plane {} instead of {}", p.Plane, plane);
		for (int k = 0; k < 2; k++)
			if (p.Lo[size_t(k)] != int64_t(cells[(axis + 1 + k) % 3]) || p.Hi[size_t(k)] != p.Lo[size_t(k)] + 1)
				return "cellAt says another cell";
		// From somewhere through the middle of a cell of that plane.
		const int64_t du = Whole(r, -30, 30), dv = Whole(r, -30, 30);
		dvec3 aim{0.0};
		aim[axis] = double(p.Plane);
		aim[(axis + 1) % 3] = double(p.Lo[0] + du) + 0.5;
		aim[(axis + 2) % 3] = double(p.Lo[1] + dv) + 0.5;
		const dvec3 eye = aim - way * 20.0;
		const auto on = CellOn(g, p, g.ToWorld(eye), (g.ToWorld(way) - o) * 0.3);
		if (!on || on->Plane != p.Plane || on->Positive != p.Positive ||
			on->Lo != std::array{p.Lo[0] + du, p.Lo[1] + dv} ||
			on->Hi != std::array{p.Lo[0] + du + 1, p.Lo[1] + dv + 1})
			return "cellOn says another cell";
		if (CellOn(g, p, g.ToWorld(eye), (g.ToWorld(way) - o) * -1.0))
			return "cellOn finds a cell behind";
		dvec3 flat = way;
		flat[axis] = 0;
		if (CellOn(g, p, g.ToWorld(eye), g.ToWorld(flat) - o))
			return "cellOn finds a cell beside";
		const Patch s = Spanned(p, *on);
		if (s != Spanned(*on, p) || s.Hi[0] - s.Lo[0] != std::abs(du) + 1 || s.Hi[1] - s.Lo[1] != std::abs(dv) + 1)
			return "spanned() is something else";
		if (Slid(Slid(p, 5), -5) != p || Flipped(Flipped(p)) != p || Flipped(p).Plane != p.Plane)
			return "slid() or flipped()";
		if (glm::length(CornersOf(g, Slid(p, 3))[2] - CornersOf(g, p)[2] - NormalOf(g, p) * (3 * g.Cell())) > 1e-9)
			return "it slides the wrong way";
		const auto corners = CornersOf(g, s);
		const dvec3 n = glm::cross(corners[1] - corners[0], corners[3] - corners[0]);
		if (std::abs(glm::length(n) - double((s.Hi[0] - s.Lo[0]) * (s.Hi[1] - s.Lo[1])) * g.Cell() * g.Cell()) >
				1e-6 * glm::length(n) ||
			glm::dot(n, NormalOf(g, s)) * (s.Positive ? 1 : -1) < 0)
			return "cornersOf() goes another way round";
		// Another size covers it, and no more than that takes.
		Grid other = g;
		other.Power = Whole(r, 0, Grid::Powers - 1);
		if (r() % 4 == 0)
			other.Turn = Turning(r);
		const Patch there = OnGrid(s, g, other);
		if (there.Lo[0] >= there.Hi[0] || there.Lo[1] >= there.Hi[1])
			return "onGrid() has no cell";
		if (glm::dot(NormalOf(other, there), NormalOf(g, s)) < 0.57)
			return "onGrid() looks somewhere else";
		for (const dvec3& corner : corners)
		{
			const dvec3 k = other.ToCells(corner);
			for (int j = 0; j < 2; j++)
				if (const double x = k[(there.Axis + 1 + j) % 3];
					x < double(there.Lo[size_t(j)]) - 1e-5 || x > double(there.Hi[size_t(j)]) + 1e-5)
					return "onGrid() does not cover it";
			if (other.Turn == g.Turn && std::abs(k[there.Axis] - double(there.Plane)) > 0.5 + 1e-5)
				return "onGrid() lies on another plane";
		}
		for (int j = 0; j < 2; j++)
		{ // Nothing over.
			double lo = 1e300, hi = -1e300;
			for (const dvec3& corner : corners)
			{
				lo = std::min(lo, other.ToCells(corner)[(there.Axis + 1 + j) % 3]);
				hi = std::max(hi, other.ToCells(corner)[(there.Axis + 1 + j) % 3]);
			}
			if (double(there.Lo[size_t(j)]) < lo - 1 || double(there.Hi[size_t(j)]) > hi + 1)
				return "onGrid() covers more than it has to";
		}
		if (OnGrid(s, g, g) != s)
			return "onGrid() of the same grid";
	}
	return {};
}

} // namespace

TEST_CASE("Cubes that are pushed and pulled on a grid fill the cells they should")
{
	Each(400, [](int i) { return GridRun(i); });
	Each(200, [](int i) { return GridRun(i, 0, true); });
}
TEST_CASE("Corners that are pushed and pulled make the ramps they should")
{
	Each(600, [](int i) { return CornerRun(i); });
	Each(600, [](int i) { return CornerRun(i, 0, true); });
	Each(300, [](int i) { return CornerRun(i, 0, i % 2 == 1, true); });
}
TEST_CASE("Ramps in ramps keep what they hold")
{
	Each(24, KnownRun);
	Each(4000, RampRun);
}
TEST_CASE("A grid is put on surfaces and on meshes, and cells stay where they are on another")
{
	Each(400,
		[](int i) -> std::string
		{
			Random r{static_cast<uint32_t>(i)};
			const auto some = [&] { return Whole(r, -1000, 1000) / 1000.0; };
			const auto any = [&]
			{
				const double x = some(), y = some();
				return dvec3(x, y, some());
			};
			Grid grid{.At = any() * 20.0, .Power = Whole(r, 2, 7), .IsDoubling = i % 3 != 0};
			if (i % 2)
				grid.Turn = Turning(r);
			const std::array<double, 4> turn = TurnOf(grid.Axis(0), grid.Axis(1));
			Grid same = grid;
			same.Turn = turn;
			for (int axis = 0; axis < 3; axis++)
				if (glm::length(same.Axis(axis) - grid.Axis(axis)) > 1e-5)
					return "TurnOf() turns another way";

			// On a surface.
			const dvec3 at = any() * 30.0, normal = i % 5 ? Direction(any()) : grid.Axis(i % 3) * (i % 2 ? 1.0 : -1.0);
			const Grid seated = Seated(grid, at, normal);
			double most = 0;
			for (int axis = 0; axis < 3; axis++)
				most = std::max(most, std::abs(glm::dot(seated.Axis(axis), normal)));
			if (most < 1 - 1e-9)
				return "Seated() does not stand square to the surface";
			if (std::abs(glm::dot(seated.At - at, normal)) > 1e-4 ||
				glm::length(seated.At - at) > grid.Cell() * 0.87 + 1e-4)
				return "Seated() begins somewhere else";
			if (std::abs(normal.y) < 0.7 && std::abs(normal.y) > 0 && i % 2 == 0)
			{
				double level = 1; // On a wall one of its axes stays level.
				for (int axis = 0; axis < 3; axis++)
					level = std::min(level, std::abs(seated.Axis(axis).y));
				if (level > 1e-5)
					return "Seated() leans on a wall";
			}
			const Grid fitted = Fitted(grid, at, grid.Axis(1));
			const double plane = fitted.ToCells(at).y;
			if (std::abs(plane - std::round(plane)) * grid.Cell() > 1e-3)
				return "Fitted() has no plane there";

			// Cells on finer and coarser grids stay in their place.
			const Patch cells{.Axis = i % 3,
				.Positive = i % 2 == 0,
				.Plane = Whole(r, -9, 9),
				.Lo = {Whole(r, -9, 0), Whole(r, -9, 0)},
				.Hi = {Whole(r, 1, 9), Whole(r, 1, 9)}};
			const std::optional<CellChoice> choice = ChoiceOn(grid, cells, cells, grid);
			if (!choice || choice->Cells != cells)
				return "ChoiceOn() of the same grid is something else";
			for (const int by : {-2, -1, 1, 2})
			{
				const Grid other = Sized(grid, by);
				const std::optional<CellChoice> there = ChoiceOn(other, cells, cells, grid);
				if (!there && grid.IsDoubling)
					return "ChoiceOn() finds no cells";
				if (!there)
					continue;
				const auto before = CornersOf(grid, cells), after = CornersOf(there->On(other), there->Cells);
				for (size_t k = 0; k < 4; k++)
					if (glm::length(before[k] - after[k]) > 1e-3)
						return "ChoiceOn() takes the cells elsewhere";
			}
			const CellChoice slid = Slid(*choice, grid, 3 * grid.Cell());
			const dvec3 from = CornersOf(grid, cells)[0], to = CornersOf(slid.On(grid), slid.Cells)[0];
			if (glm::length(to - from - NormalOf(grid, cells) * (3 * grid.Cell())) > 1e-3)
				return "Slid() goes another way";
			const Grid other = WithSizes(grid, !grid.IsDoubling);
			if (other.Cell() > grid.Cell() * 2 || other.Cell() < grid.Cell() / 2)
				return "WithSizes() has quite another cell";

			// A box that was built of its cells gives it back, wherever it was taken.
			EditMesh box = Cubes(grid, cells, {.Steps = 2});
			const Grid found =
				GridOf(box, dmat4(1.0), {.Base = grid.Base, .Power = grid.Power, .IsDoubling = grid.IsDoubling});
			if (i % 2 == 0)
				for (const dvec3& corner : box.Points)
				{
					const dvec3 there = found.ToCells(corner);
					if (glm::length(there - glm::round(there)) > 1e-3)
						return "GridOf() does not begin at the box";
				}
			return {};
		});
}
TEST_CASE("CubeGrid works on round and slanting bodies")
{
	Each(4000, FormRun);
}
TEST_CASE("Bodies are united with each other, subtracted and intersected")
{
	Each(1500, BodyRun);
	Each(60, HeapRun);
}
TEST_CASE("What nobody should hand over is refused or comes out sound")
{
	Each(1000, OddRun);
}
TEST_CASE("Far from the origin bodies stay whole")
{
	Each(600, FarRun);
}
TEST_CASE("What once went wrong stays right")
{
	Each(int(Seeds.size()), SeedRun);
}
TEST_CASE("Splines go through their knots and roundly")
{
	Each(300, LineRun);
}
TEST_CASE("Tidying changes neither shape nor picture")
{
	Each(200, TidyRun);
}
TEST_CASE("The picture lies as if a box stood round the cubes")
{
	Each(600, [](int i) { return PictureRun(i); });
}
TEST_CASE("Cells are found under the pointer")
{
	Each(4000, CellRun);
}

TEST_CASE("These checks notice what is wrong")
{
	const auto isNoticed = [](const std::function<std::string(int)>& run)
	{
		for (int seed = 0; seed < 12; seed++)
			if (!run(seed).empty())
				return true;
		return false;
	};
	for (int kind = 1; kind <= 8; kind++)
	{
		INFO("damage ", kind);
		CHECK(isNoticed([&](int seed) { return GridRun(seed, kind); }));
	}
	CHECK(isNoticed([](int seed) { return CornerRun(seed, 1); }));
	CHECK(isNoticed([](int seed) { return CornerRun(seed, 2); }));
	CHECK(isNoticed([](int seed) { return PictureRun(seed, true); }));
	EditMesh skin; // A square with a front and a back.
	skin.Points = {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}};
	for (const auto& at :
		{std::array{0u, 1u, 2u}, std::array{0u, 2u, 3u}, std::array{0u, 3u, 1u}, std::array{1u, 3u, 2u}})
		skin.Triangles.push_back({at, {}, 0, 0, 0});
	CHECK_FALSE(AlongLine(skin, {}, {0.3, 0, 0.4}, {0.1, 0.9, 0.2}, 1e-4).empty());
}

TEST_SUITE_END();
