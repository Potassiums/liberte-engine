// Bodies from lines, and lines from bodies.
#include "Editor/Modelling/FormParts.h"

#include <cmath>
#include <map>

namespace Engine::Editor::Modelling
{
namespace
{

using Corner = Maker::Corner;

// A line in straight pieces, with how far it bends at each point; corners that were meant as such count as sharp.
struct Trace
{
	std::vector<dvec3> At;
	std::vector<double> Bends; // Degrees; 360: a corner.
	bool IsClosed = false;
	size_t Pieces() const { return At.size() - !IsClosed; }
	dvec3 Way(size_t piece) const { return Direction(At[(piece + 1) % At.size()] - At[piece]); }
};
double Between(const dvec3& a, const dvec3& b)
{
	return std::atan2(glm::length(glm::cross(a, b)), glm::dot(a, b)) * 180 / Pi;
}
bool Follow(const Spline& s, double within, Trace& out)
{
	for (const SplineKnot& k : s.Knots)
		for (const dvec3& v : {k.At, k.In, k.Out})
			if (!std::isfinite(glm::length(v)))
				return false;
	out.IsClosed = s.IsClosed && s.Knots.size() > 1;
	std::vector<dvec3> kinks;
	const size_t n = s.Knots.size();
	for (size_t i = 0; i < n; i++)
	{
		const SplineKnot &k = s.Knots[i], &a = s.Knots[(i + n - 1) % n], &b = s.Knots[(i + 1) % n];
		const dvec3 in = glm::length(k.In) > Same ? -k.In : k.At - a.At - a.Out,
					on = glm::length(k.Out) > Same ? k.Out : b.At + b.In - k.At;
		if (Between(in, on) > 5)
			kinks.push_back(k.At);
	}
	for (const dvec3& p : LineOf(s, std::clamp(within, 1e-4, 10.)))
		if (out.At.empty() || glm::length(p - out.At.back()) > 1e-5)
			out.At.push_back(p);
	while (out.IsClosed && out.At.size() > 1 && glm::length(out.At.front() - out.At.back()) <= 1e-5)
		out.At.pop_back();
	out.IsClosed &= out.At.size() > 2;
	if (out.At.size() < 2)
		return false;
	out.Bends.resize(out.Pieces());
	for (size_t i = out.IsClosed ? 0 : 1; i < out.Pieces(); i++)
	{
		const bool kink = std::ranges::any_of(kinks, [&](const dvec3& k) { return glm::length(k - out.At[i]) < 1e-5; });
		out.Bends[i] = kink ? 360 : std::min(Between(out.Way((i + out.Pieces() - 1) % out.Pieces()), out.Way(i)), 89.);
	}
	return true;
}
constexpr double Sharp = 90; // Of a Trace's bends.

dvec3 Turned(const dvec3& v, const dvec3& from, const dvec3& to)
{ // By the shortest turn from one way to another.
	const dvec3 axis = glm::cross(from, to);
	const double c = glm::dot(from, to);
	if (c < -0.999999)
		return v;
	return v * c + glm::cross(axis, v) + axis * (glm::dot(axis, v) / (1 + c));
}

struct Plane
{
	dvec3 At{0.0}, Right{0.0}, Up{0.0}, Ahead{0.0};
}; // Right x up = ahead, as x, y and z are.
Plane PlaneOf(const std::vector<dvec3>& at, double& off)
{
	dvec3 n{0.0}, middle{0.0};
	for (size_t i = 0; i < at.size(); i++)
	{
		n = n + glm::cross(at[i] - at[0], at[(i + 1) % at.size()] - at[0]);
		middle = middle + at[i] * (1. / double(at.size()));
	}
	n = glm::length(n) > 1e-10 ? Direction(n) : dvec3{0, 1, 0};
	// It looks up; an upright one to where the world's axes go.
	if (std::abs(n.y) > 1e-6 ? n.y < 0 : std::abs(n.x) > std::abs(n.z) ? n.x < 0 : n.z < 0)
		n = -n;
	const dvec3 ahead = std::abs(n.y) > 0.9 ? Direction(dvec3{0, 0, 1} - n * n.z) : Direction(dvec3{0, 1, 0} - n * n.y);
	off = 0;
	for (const dvec3& p : at)
		off = std::max(off, std::abs(glm::dot(p - middle, n)));
	return {middle, glm::cross(n, ahead), n, ahead};
}

void FlatFill(
	std::vector<Trace>& lines, const FillOptions& how, const MakeOptions& making, EditMesh& out, std::string& remark)
{
	struct Ring
	{
		Trace Line;
		Plane Plane;
		std::vector<dvec2> Flat;
		double Area = 0;
		int Depth = 0;
		std::vector<size_t> In;
	};
	std::vector<Ring> rings;
	for (Trace& t : lines)
	{
		if (!t.IsClosed)
		{
			remark = "Only closed lines have an inside";
			continue;
		}
		Ring r{std::move(t)};
		double off = 0;
		r.Plane = PlaneOf(r.Line.At, off);
		if (off > 1e-3)
			remark = "A line is not flat: the plane nearest to it is filled";
		rings.push_back(std::move(r));
	}
	// Those on one plane are seen on the same one; a line in another is a hole, and one in that an island again.
	for (size_t i = 0; i < rings.size(); i++)
	{
		for (size_t k = 0; k < i; k++)
		{
			const Plane &a = rings[i].Plane, &b = rings[k].Plane;
			if (glm::dot(a.Up, b.Up) > 0.99999 && std::abs(glm::dot(a.At - b.At, b.Up)) < 1e-2)
			{
				rings[i].Plane = b;
				break;
			}
		}
		Ring& r = rings[i];
		for (const dvec3& p : r.Line.At)
			r.Flat.push_back({glm::dot(p - r.Plane.At, r.Plane.Right), glm::dot(p - r.Plane.At, r.Plane.Ahead)});
		r.Area = std::abs(AreaOf(r.Flat));
	}
	for (size_t i = 0; i < rings.size(); i++)
		for (size_t k = 0; k < rings.size(); k++)
			if (i != k && rings[i].Plane.At == rings[k].Plane.At && rings[k].Area > rings[i].Area &&
				Inside(rings[k].Flat, rings[i].Flat[0]))
				rings[i].In.push_back(k);
	for (const Ring& r : rings)
	{
		if (r.In.size() % 2)
			continue;
		Outline o{.Points = r.Flat};
		std::vector<std::vector<double>> bends{r.Line.Bends};
		for (const Ring& h : rings)
			if (h.In.size() == r.In.size() + 1 && std::ranges::find(h.In, size_t(&r - rings.data())) != h.In.end())
			{
				o.Holes.push_back(h.Flat);
				bends.push_back(h.Line.Bends);
			}
		if (const std::string wrong = WhatIsWrong(o); !wrong.empty())
		{
			remark = wrong;
			continue;
		}
		Maker maker(making, Space::World);
		uint32_t sides = 0;
		if (!Prism(maker, o, std::max(0., how.Thickness), Sharp, sides, bends))
		{
			remark = "A line is too narrow in one place to be filled";
			continue;
		}
		EditMesh body = maker.Finish();
		for (dvec3& p : body.Points)
			p = r.Plane.At + r.Plane.Right * p.x + r.Plane.Up * p.y + r.Plane.Ahead * p.z;
		Append(out, body);
	}
}

// Rings that stand square to the line, or between two pieces in the plane that halves the corner.
void Tube(const Trace& line, const FillOptions& how, const MakeOptions& making, EditMesh& out, std::string& remark)
{
	Maker m(making, Space::World);
	const size_t n = line.At.size(), pieces = line.Pieces();
	const int sides = std::clamp(how.Sides, 3, 128);
	std::vector<dvec3> across(
		pieces); // The way a ring's first point lies, for each piece: carried along without a twist.
	const dvec3 first = line.Way(0);
	across[0] = Direction(glm::cross(first, std::abs(first.y) > 0.9 ? dvec3{0, 0, 1} : dvec3{0, 1, 0}));
	for (size_t i = 1; i < pieces; i++)
		across[i] = Turned(across[i - 1], line.Way(i - 1), line.Way(i));
	std::vector<double> distance{0};
	for (size_t i = 0; i < pieces; i++)
		distance.push_back(distance.back() + glm::length(line.At[(i + 1) % n] - line.At[i]));
	double twist =
		0; // That a closed line's end has against its beginning: shared out over all of it, but for whole sides.
	int shift = 0;
	if (line.IsClosed)
	{
		const dvec3 end = Turned(across.back(), line.Way(pieces - 1), first);
		twist = std::atan2(glm::dot(glm::cross(end, across[0]), first), glm::dot(end, across[0]));
		shift = int(std::lround(twist / (2 * Pi / sides)));
		twist -= shift * 2 * Pi / sides;
	}
	const double start = sides == 4 ? Pi / 4 : 0;
	bool tight = false;
	const auto ring = [&](size_t i) { // At a point; the last one of a closed line is the first.
        const size_t before = i ? i - 1 : line.IsClosed ? pieces - 1 : 0, after = i < pieces ? i : line.IsClosed ? 0 : pieces - 1, piece = i ? before : 0;
        const dvec3 a = line.Way(before), b = line.Way(after), d = i ? a : b, sum = a + b, m_ = glm::length(sum) > 1e-6 ? Direction(sum) : d;
        const dvec3 u = across[piece], v = glm::cross(d, u);
        std::vector<uint32_t> points;
        for (int s = 0; s < sides; s++) {
            const double t = start + 2 * Pi * s / sides + twist * distance[i] / distance.back();
            const dvec3 o = (u * std::cos(t) + v * std::sin(t)) * how.Radius, p = o - d * (glm::dot(o, m_) / std::max(0.25, glm::dot(d, m_)));
            for (const size_t k : {before, after}) tight |= std::abs(glm::dot(p, line.Way(k))) > 0.501 * (distance[k + 1] - distance[k]) && glm::length(sum) < 1.999;
            points.push_back(m.Point(line.At[i % n] + p));
        }
        return points;
    };
	const Runs runs = RunsOf(line.Bends, line.IsClosed, Sharp, m);
	const bool round = sides > 6;
	std::map<std::pair<uint32_t, uint32_t>, uint32_t> numbers; // Of a side of a run.
	const auto smoothOf = [&](size_t piece, int s) -> uint32_t
	{
		if (!round && !runs.Smooth[piece])
			return 0;
		uint32_t& own = numbers[{runs.Smooth[piece] ? runs.Smooth[piece] : 1000000 + runs.Side[piece], round ? 0 : s}];
		return own ? own : own = m.Smooth();
	};
	const double chord = 2 * how.Radius * std::sin(Pi / sides);
	const auto cap = [&](const std::vector<uint32_t>& at, bool end, uint32_t side)
	{
		std::vector<dvec2> flat;
		for (int s = 0; s < sides; s++)
			flat.push_back(
				{how.Radius * std::cos(start + 2 * Pi * s / sides), how.Radius * std::sin(start + 2 * Pi * s / sides)});
		std::vector<std::array<uint32_t, 3>> all;
		Triangulate(std::array{flat}, all);
		std::vector<std::array<Corner, 3>> cover;
		for (const auto& t : all)
		{
			const auto corner = [&](uint32_t i)
			{ return Corner{at[i], {(end ? -flat[i].x : flat[i].x) + how.Radius, flat[i].y + how.Radius}}; };
			cover.push_back(end ? std::array{corner(t[0]), corner(t[1]), corner(t[2])}
								: std::array{corner(t[0]), corner(t[2]), corner(t[1])});
		}
		m.Triangles(cover, side);
	};
	std::vector<uint32_t> now, next = ring(0);
	const uint32_t around = round ? 1 : uint32_t(sides);
	if (!line.IsClosed)
		cap(next, false, runs.Sides * around);
	for (size_t i = 0; i < pieces; i++)
	{
		now = std::move(next);
		next = ring(line.IsClosed && i + 1 == pieces ? 0 : i + 1);
		for (int s = 0; s < sides; s++)
		{
			const auto wrap = [&](int k) { return size_t((k % sides + sides) % sides); };
			const int back = line.IsClosed && i + 1 == pieces ? shift : 0;
			const size_t a = wrap(s), b = wrap(s + 1), c = wrap(s - back), d = wrap(s + 1 - back);
			const double u = s * chord, w = u + chord;
			m.Quad({now[b], {-w, distance[i]}}, {next[d], {-w, distance[i + 1]}}, {next[c], {-u, distance[i + 1]}},
				{now[a], {-u, distance[i]}}, runs.Side[i] * around + (round ? 0 : uint32_t(s)), smoothOf(i, s));
		}
	}
	if (!line.IsClosed)
		cap(next, true, runs.Sides * around + 1);
	if (tight)
		remark = "The line bends more tightly than this radius allows";
	Append(out, m.Finish());
}

// A band that lies as level across as the line lets it; one side of it is seen, from above.
void Ribbon(const Trace& line, const FillOptions& how, const MakeOptions& making, EditMesh& out)
{
	Maker m(making, Space::World);
	const size_t n = line.At.size(), pieces = line.Pieces();
	bool steep = false;
	for (size_t i = 0; i < pieces; i++)
		steep |= std::abs(line.Way(i).y) > 0.97;
	std::vector<dvec3> aside(pieces); // To the right, seen from above.
	for (size_t i = 0; i < pieces; i++)
	{
		const dvec3 d = line.Way(i);
		aside[i] = steep && i ? Turned(aside[i - 1], line.Way(i - 1), d)
							  : Direction(glm::cross(std::abs(d.y) > 0.97 ? dvec3{0, 0, -1} : dvec3{0, 1, 0}, d));
	}
	const auto edge = [&](size_t i, double v)
	{
		const size_t before = i               ? i - 1
							  : line.IsClosed ? pieces - 1
											  : 0,
					 after = i < pieces      ? i
							 : line.IsClosed ? 0
											 : pieces - 1;
		const dvec3 a = aside[before], b = aside[after],
					side = (a + b) * (how.Radius / std::max(0.25, 1 + glm::dot(a, b)));
		const dvec3 p = line.At[i % n];
		return std::pair{Corner{m.Point(p - side), {0, v}}, Corner{m.Point(p + side), {2 * how.Radius, v}}};
	};
	const Runs runs = RunsOf(line.Bends, line.IsClosed, Sharp, m);
	double distance = 0;
	for (size_t i = 0; i < pieces; i++)
	{
		const double to = distance + glm::length(line.At[(i + 1) % n] - line.At[i]);
		const auto [l, r] = edge(i, distance);
		const auto [l2, r2] = edge(line.IsClosed && i + 1 == pieces ? 0 : i + 1, to);
		m.Strip(std::array{l, l2}, std::array{r, r2}, runs.Side[i], runs.Smooth[i]);
		distance = to;
	}
	Append(out, m.Finish());
}

} // namespace

Result<Made> Fill(std::span<const Spline> lines, const FillOptions& how, const MakeOptions& making)
{
	std::string remark;
	std::vector<Trace> all;
	for (const Spline& s : lines)
	{
		Trace t;
		if (Follow(s, how.Within, t))
			all.push_back(std::move(t));
		else
			remark = "A line has no length";
	}
	EditMesh out;
	if (lines.empty())
		remark = "There is no line";
	else if (how.Kind != FillKind::Flat && !(how.Radius > 1e-4 && how.Radius < 1e6))
		remark = "It has no width";
	else if (how.Kind == FillKind::Flat)
		FlatFill(all, how, making, out, remark);
	else
		for (const Trace& t : all)
			how.Kind == FillKind::Tube ? Tube(t, how, making, out, remark) : Ribbon(t, how, making, out);
	if (out.IsEmpty())
	{
		if (!remark.empty())
			remark[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(remark[0])));
		return Error{remark.empty() ? "nothing comes of these lines" : remark};
	}
	return Made{std::move(out), std::move(remark)};
}

std::vector<Spline> LinesOf(const EditMesh& mesh, const LineOptions& how, std::span<const uint32_t> groups)
{
	// Each edge with the faces beside it.
	struct Edge
	{
		uint32_t A = 0, B = 0;
		std::vector<uint32_t> Faces;
	};
	std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t>> edges;
	for (const EditTriangle& t : mesh.Triangles)
		for (size_t i = 0; i < 3; i++)
			edges[std::minmax(t.At[i], t.At[(i + 1) % 3])].push_back(t.Group);
	std::map<uint32_t, std::vector<uint32_t>> next; // Of each point, the others at the ends of its borders.
	for (const auto& [ends, faces] : edges)
	{
		const bool open = faces.size() == 1,
				   between = std::ranges::any_of(faces, [&](uint32_t g) { return g != faces[0]; });
		if (!(open && how.Open) && !(between && how.Between))
			continue;
		if (!groups.empty() &&
			std::ranges::none_of(faces, [&](uint32_t g) { return std::ranges::find(groups, g) != groups.end(); }))
			continue;
		next[ends.first].push_back(ends.second);
		next[ends.second].push_back(ends.first);
	}
	std::vector<Spline> out;
	const auto take = [&](uint32_t a, uint32_t b)
	{
		std::erase(next[a], b);
		std::erase(next[b], a);
	};
	std::map<uint32_t, size_t> ends; // How many borders met there.
	for (const auto& [p, others] : next)
		ends[p] = others.size();
	const auto go = [&](uint32_t from)
	{
		std::vector<uint32_t> line{from};
		while (!next[line.back()].empty())
		{
			const uint32_t now = line.back(), to = next[now].front();
			take(now, to);
			line.push_back(to);
			if (ends[to] != 2 || to == from)
				break;
		}
		Spline s;
		s.IsClosed = line.size() > 3 && line.back() == from && ends[from] == 2;
		if (s.IsClosed)
			line.pop_back();
		const size_t n = line.size();
		for (size_t i = 0; i < n; i++)
		{
			const bool end = !s.IsClosed && (!i || i + 1 == n);
			const dvec3 &a = mesh.Points[line[(i + n - 1) % n]], &p = mesh.Points[line[i]],
						&b = mesh.Points[line[(i + 1) % n]];
			const double angle = end ? 180 : Between(p - a, b - p);
			if (!end && !how.IsRound && angle < 0.01)
				continue; // It runs on straight.
			s.Knots.push_back({.At = p, .Corner = !how.IsRound || angle > how.Kink});
		}
		if (how.IsRound)
			Smooth(s);
		out.push_back(std::move(s));
	};
	for (const auto& [p, count] : ends)
		while (count != 2 && !next[p].empty())
			go(p);
	for (const auto& [p, count] : ends)
		if (!next[p].empty())
			go(p);
	return out;
}

} // namespace Engine::Editor::Modelling
