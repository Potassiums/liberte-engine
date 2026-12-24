// What is drawn on a plane: outlines and paths, covered with triangles and pulled up.
#include "Editor/Modelling/FormParts.h"

#include <cmath>
#include <format>
#include <map>

namespace Engine::Editor::Modelling
{
namespace
{

using Corner = Maker::Corner;
constexpr double Near = 1e-6; // Metres: what comes nearer touches.

double Away(const dvec2& p, const dvec2& a, const dvec2& b)
{ // From a piece of a line.
	const dvec2 d = b - a;
	const double l = glm::dot(d, d);
	return glm::length(p - a - d * (l > 0 ? std::clamp(glm::dot(p - a, d) / l, 0., 1.) : 0));
}
bool Crossing(const dvec2& a, const dvec2& b, const dvec2& c, const dvec2& d)
{
	const dvec2 u = b - a, v = d - c;
	return (Cross2(u, c - a) > 0) != (Cross2(u, d - a) > 0) && (Cross2(v, a - c) > 0) != (Cross2(v, b - c) > 0);
}
bool Touching(const dvec2& a, const dvec2& b, const dvec2& c, const dvec2& d, double within)
{
	if (std::max(a.x, b.x) + within < std::min(c.x, d.x) || std::max(c.x, d.x) + within < std::min(a.x, b.x) ||
		std::max(a.y, b.y) + within < std::min(c.y, d.y) || std::max(c.y, d.y) + within < std::min(a.y, b.y))
		return false;
	return Crossing(a, b, c, d) || Away(a, c, d) < within || Away(b, c, d) < within || Away(c, a, b) < within ||
		   Away(d, a, b) < within;
}

} // namespace

double AreaOf(std::span<const dvec2> ring)
{
	double a = 0;
	for (size_t i = 0; i < ring.size(); i++)
		a += Cross2(ring[i] - ring[0], ring[(i + 1) % ring.size()] - ring[0]) / 2;
	return a;
}
bool Inside(std::span<const dvec2> ring, const dvec2& p)
{
	bool in = false;
	for (size_t i = 0, k = ring.size() - 1; i < ring.size(); k = i++)
		if ((ring[i].y > p.y) != (ring[k].y > p.y) &&
			p.x < ring[i].x + (ring[k].x - ring[i].x) * (p.y - ring[i].y) / (ring[k].y - ring[i].y))
			in = !in;
	return in;
}
std::vector<double> BendsOf(std::span<const dvec2> ring)
{
	std::vector<double> out;
	for (size_t i = 0, n = ring.size(); i < n; i++)
		out.push_back(Bend(ring[i] - ring[(i + n - 1) % n], ring[(i + 1) % n] - ring[i]));
	return out;
}

// Ears are cut off one by one, the bluntest first; holes are joined to the outside by the shortest way that is free.
// Then edges are turned until no triangle is thinner than it has to be.
bool Triangulate(std::span<const std::vector<dvec2>> rings, std::vector<std::array<uint32_t, 3>>& out)
{
	out.clear();
	std::vector<dvec2> at;
	std::vector<std::vector<uint32_t>> loops;
	size_t wanted = 0;
	double area = 0;
	for (const auto& ring : rings)
	{
		std::vector<uint32_t> loop(ring.size());
		for (size_t i = 0; i < ring.size(); i++)
			loop[i] = uint32_t(at.size() + i);
		if ((AreaOf(ring) > 0) != loops.empty())
			std::reverse(loop.begin(), loop.end());
		area += std::abs(AreaOf(ring)) * (loops.empty() ? 1 : -1);
		wanted += ring.size() + (loops.empty() ? 0 : 2);
		at.insert(at.end(), ring.begin(), ring.end());
		loops.push_back(std::move(loop));
	}
	if (loops.empty() || loops[0].size() < 3)
		return false;
	wanted -= 2;

	std::vector<uint32_t> line = std::move(loops[0]);
	loops.erase(loops.begin());
	const auto opens = [&](const std::vector<uint32_t>& loop, size_t i, const dvec2& to) { // That way lies what is to be covered.
        const dvec2 &p = at[loop[i]], a = at[loop[(i + loop.size() - 1) % loop.size()]] - p, b = at[loop[(i + 1) % loop.size()]] - p, d = to - p;
        return Cross2(b, a) > 0 ? Cross2(b, d) > 0 && Cross2(d, a) > 0 : !(Cross2(a, d) >= 0 && Cross2(d, b) >= 0);
    };
	while (!loops.empty())
	{
		struct Way
		{
			double Length;
			uint32_t Loop, From, To;
		};
		std::vector<Way> ways;
		for (uint32_t h = 0; h < loops.size(); h++)
			for (uint32_t i = 0; i < loops[h].size(); i++)
				for (uint32_t k = 0; k < line.size(); k++)
					ways.push_back({glm::length(at[loops[h][i]] - at[line[k]]), h, i, k});
		std::sort(ways.begin(), ways.end(), [](const Way& a, const Way& b) { return a.Length < b.Length; });
		const auto isFree = [&](const Way& w)
		{
			const dvec2 &a = at[loops[w.Loop][w.From]], &b = at[line[w.To]];
			const auto clear = [&](const std::vector<uint32_t>& loop)
			{
				for (size_t i = 0; i < loop.size(); i++)
				{
					const dvec2 &c = at[loop[i]], &d = at[loop[(i + 1) % loop.size()]];
					if (c == a || c == b || d == a || d == b)
						continue;
					if (Touching(a, b, c, d, 1e-9))
						return false;
				}
				return true;
			};
			return opens(loops[w.Loop], w.From, b) && opens(line, w.To, a) && clear(line) &&
				   std::ranges::all_of(loops, clear);
		};
		const auto way = std::ranges::find_if(ways, isFree);
		if (way == ways.end())
			return false;
		std::vector<uint32_t> hole = loops[way->Loop];
		std::rotate(hole.begin(), hole.begin() + way->From, hole.end());
		hole.push_back(hole[0]);
		hole.push_back(line[way->To]);
		line.insert(line.begin() + way->To + 1, hole.begin(), hole.end());
		loops.erase(loops.begin() + way->Loop);
	}

	// The sine of the angle at a corner that can be cut off; 0: it can't.
	const size_t n = line.size();
	std::vector<size_t> before(n), after(n);
	std::vector<double> ear(n);
	for (size_t i = 0; i < n; i++)
	{
		before[i] = (i + n - 1) % n;
		after[i] = (i + 1) % n;
	}
	const auto measure = [&](size_t i)
	{
		const dvec2 &a = at[line[before[i]]], &b = at[line[i]], &c = at[line[after[i]]];
		const double sine = Cross2(b - a, c - b) / std::max(1e-300, glm::length(b - a) * glm::length(c - b)),
					 all = std::max({glm::length(b - a), glm::length(c - b), glm::length(a - c)});
		if (sine < 1e-9)
			return 0.;
		const dvec2 ab = Direction(b - a), bc = Direction(c - b), ca = Direction(a - c);
		for (size_t k = after[after[i]]; k != before[i]; k = after[k])
		{
			const dvec2& p = at[line[k]];
			if (p == a || p == b || p == c)
				continue;
			if (Cross2(ab, p - a) > -1e-10 * all && Cross2(bc, p - b) > -1e-10 * all &&
				Cross2(ca, p - c) > -1e-10 * all)
				return 0.;
		}
		return sine;
	};
	for (size_t i = 0; i < n; i++)
		ear[i] = measure(i);
	for (size_t left = n, i = 0; left > 2; left--)
	{
		size_t best = n;
		for (int again = 0; again < 2 && best == n; again++)
		{
			size_t k = i;
			for (size_t c = 0; c < left; c++, k = after[k])
			{
				if (again)
					ear[k] = measure(k); // Others that went may have freed it.
				if (ear[k] > 0 && (best == n || ear[k] > ear[best]))
					best = k;
			}
		}
		if (best == n)
			return false;
		out.push_back({line[before[best]], line[best], line[after[best]]});
		const size_t a = before[best], c = after[best];
		after[a] = c;
		before[c] = a;
		i = a;
		ear[a] = measure(a);
		ear[c] = measure(c);
	}
	double covered = 0;
	for (const auto& t : out)
		covered += Cross2(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]) / 2;
	if (out.size() != wanted || std::abs(covered - area) > 1e-9 * (1 + area))
		return false;

	for (int round = 0; round < 100; round++)
	{
		struct Edge
		{
			uint64_t Key;
			uint32_t Triangle, Corner;
		};
		std::vector<Edge> edges;
		for (uint32_t t = 0; t < out.size(); t++)
			for (uint32_t c = 0; c < 3; c++)
			{
				const uint32_t a = out[t][c], b = out[t][(c + 1) % 3];
				edges.push_back({uint64_t(std::min(a, b)) << 32 | std::max(a, b), t, c});
			}
		std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return a.Key < b.Key; });
		std::vector<char> done(out.size());
		bool any = false;
		for (size_t i = 0; i + 1 < edges.size(); i++)
		{
			if (edges[i].Key != edges[i + 1].Key)
				continue;
			const Edge &e = edges[i], &f = edges[i + 1];
			if (done[e.Triangle] || done[f.Triangle])
				continue;
			const uint32_t a = out[e.Triangle][e.Corner], b = out[e.Triangle][(e.Corner + 1) % 3],
						   c = out[e.Triangle][(e.Corner + 2) % 3], d = out[f.Triangle][(f.Corner + 2) % 3];
			const dvec2 ca = at[a] - at[c], cb = at[b] - at[c], da = at[a] - at[d], db = at[b] - at[d];
			if (Cross2(ca, cb) * glm::dot(da, db) + glm::dot(ca, cb) * Cross2(db, da) >
				-1e-9 * glm::length(ca) * glm::length(cb) * glm::length(da) * glm::length(db))
				continue; // The two angles across it are together no more than half a turn.
			out[e.Triangle] = {a, d, c};
			out[f.Triangle] = {d, b, c};
			done[e.Triangle] = done[f.Triangle] = 1;
			any = true;
		}
		if (!any)
			break;
	}
	return true;
}

std::vector<Outline> Unite(std::span<const std::vector<dvec2>> pieces)
{
	Maker spots({}, Space::Plan);
	const auto spot = [&](const dvec2& p) { return spots.Point({p.x, 0, p.y}); };
	const auto at = [&](uint32_t i) { return dvec2{spots.At(i).x, spots.At(i).z}; };
	// Every edge ends where another meets it.
	struct Edge
	{
		dvec2 A{0.0}, B{0.0};
		double Lo, Hi;
		std::vector<std::pair<double, uint32_t>> On;
	};
	std::vector<Edge> edges;
	for (const auto& piece : pieces)
		for (size_t i = 0; i < piece.size(); i++)
		{
			const dvec2 a = piece[i], b = piece[(i + 1) % piece.size()];
			// One after the other: by the order of their numbers it is decided where an outline begins.
			const uint32_t from = spot(a), to = spot(b);
			if (from != to)
				edges.push_back({a, b, std::min(a.x, b.x), std::max(a.x, b.x), {{0, from}, {glm::length(b - a), to}}});
		}
	std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return a.Lo < b.Lo; });
	const auto put = [&](Edge& e, const dvec2& p)
	{ e.On.push_back({glm::dot(p - e.A, Direction(e.B - e.A)), spot(p)}); };
	for (size_t i = 0; i < edges.size(); i++)
		for (size_t k = i + 1; k < edges.size() && edges[k].Lo <= edges[i].Hi + Near; k++)
		{
			Edge &e = edges[i], &f = edges[k];
			if (std::max(e.A.y, e.B.y) + Near < std::min(f.A.y, f.B.y) ||
				std::max(f.A.y, f.B.y) + Near < std::min(e.A.y, e.B.y))
				continue;
			bool met = false;
			for (const dvec2& p : {f.A, f.B})
				if (Away(p, e.A, e.B) < Same)
				{
					put(e, p);
					met = true;
				}
			for (const dvec2& p : {e.A, e.B})
				if (Away(p, f.A, f.B) < Same)
				{
					put(f, p);
					met = true;
				}
			if (met || !Crossing(e.A, e.B, f.A, f.B))
				continue;
			const dvec2 u = e.B - e.A, v = f.B - f.A, p = e.A + u * (Cross2(f.A - e.A, v) / Cross2(u, v));
			put(e, p);
			put(f, p);
		}
	// Pieces that lie on one another are one, with a number for how often it is gone along.
	std::map<std::pair<uint32_t, uint32_t>, int> all;
	for (Edge& e : edges)
	{
		std::sort(e.On.begin(), e.On.end());
		for (size_t i = 0; i + 1 < e.On.size(); i++)
		{
			const uint32_t a = e.On[i].second, b = e.On[i + 1].second;
			if (a != b)
				all[std::minmax(a, b)] += a < b ? 1 : -1;
		}
	}
	struct Way
	{
		dvec2 A{0.0}, B{0.0};
		uint32_t From, To;
		int Times;
	};
	std::vector<Way> ways;
	for (const auto& [ends, times] : all)
		if (times)
			ways.push_back({at(ends.first), at(ends.second), ends.first, ends.second, times});
	// What has something on one side only is the border: it is gone along with that at the left.
	std::unordered_map<uint32_t, std::vector<std::pair<uint32_t, bool>>> from; // And whether it was used.
	for (const Way& w : ways)
	{
		const dvec2 m = (w.A + w.B) * 0.5, d = w.B - w.A;
		const bool level = std::abs(d.y) < std::abs(d.x); // Then one looks up from it, else to the right.
		int beyond = 0;
		for (const Way& o : ways)
		{
			if (&o == &w)
				continue;
			const dvec2 a = level ? dvec2{o.A.y, -o.A.x} : o.A, b = level ? dvec2{o.B.y, -o.B.x} : o.B,
						p = level ? dvec2{m.y, -m.x} : m;
			if ((a.y > p.y) != (b.y > p.y) && a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y) > p.x)
				beyond += b.y > a.y ? o.Times : -o.Times;
		}
		const bool leftOf = level ? d.x > 0 : d.y < 0; // What one looks at from it lies at its left.
		const int there = beyond, here = beyond + (leftOf ? -w.Times : w.Times), l = leftOf ? there : here,
				  r = leftOf ? here : there;
		if ((l > 0) == (r > 0))
			continue;
		from[l > 0 ? w.From : w.To].push_back({l > 0 ? w.To : w.From, false});
	}
	std::vector<std::vector<uint32_t>> loops;
	for (const Way& w : ways)
		for (const uint32_t start : {w.From, w.To})
			for (auto& [first, used] : from[start])
			{
				if (used)
					continue;
				std::vector<uint32_t> loop{start};
				used = true;
				for (uint32_t was = start, now = first; now != start;)
				{
					loop.push_back(now);
					const dvec2 back = at(was) - at(now);
					std::pair<uint32_t, bool>* next = nullptr;
					double least = 1e9;
					for (auto& o : from[now])
					{ // The first one clockwise from where it came.
						if (o.second)
							continue;
						const dvec2 d = at(o.first) - at(now);
						double a = -std::atan2(Cross2(back, d), glm::dot(back, d));
						if (a <= 1e-12)
							a += 2 * Pi;
						if (a < least)
						{
							least = a;
							next = &o;
						}
					}
					if (!next)
						break;
					next->second = true;
					was = now;
					now = next->first;
				}
				loops.push_back(std::move(loop));
			}
	std::unordered_map<uint32_t, int> uses;
	for (const auto& loop : loops)
		for (const uint32_t p : loop)
			++uses[p];
	std::vector<Outline> out;
	std::vector<std::vector<dvec2>> holes;
	for (const auto& loop : loops)
	{
		std::vector<dvec2> ring;
		for (size_t i = 0; i < loop.size(); i++)
		{
			const dvec2 a = ring.empty() ? at(loop.back()) : ring.back(), p = at(loop[i]),
						b = at(loop[(i + 1) % loop.size()]);
			if (uses[loop[i]] > 1 || Away(p, a, b) > Same)
				ring.push_back(p);
		}
		const double area = ring.size() < 3 ? 0 : AreaOf(ring);
		if (area > Near * Near)
			out.push_back({.Points = std::move(ring)});
		else if (area < -Near * Near)
			holes.push_back(std::move(ring));
	}
	for (auto& hole : holes)
	{
		Outline* in = nullptr;
		const dvec2 p = (hole[0] + hole[1]) * 0.5;
		for (Outline& o : out)
			if (Inside(o.Points, p) && (!in || AreaOf(o.Points) < AreaOf(in->Points)))
				in = &o;
		if (in)
			in->Holes.push_back(std::move(hole));
	}
	return out;
}

std::string WhatIsWrong(const Outline& outline)
{
	std::vector<const std::vector<dvec2>*> rings{&outline.Points};
	for (const auto& h : outline.Holes)
		rings.push_back(&h);
	for (const auto* r : rings)
	{
		if (r->size() < 3)
			return r == rings[0] ? "It needs at least three points" : "A hole needs at least three points";
		for (size_t i = 0; i < r->size(); i++)
		{
			const dvec2 &p = (*r)[i], &q = (*r)[(i + 1) % r->size()];
			if (!std::isfinite(p.x) || !std::isfinite(p.y))
				return "A point is nowhere";
			if (glm::length(p - q) < Near)
				return "Two points lie on one another";
		}
	}
	for (size_t a = 0; a < rings.size(); a++)
		for (size_t b = a; b < rings.size(); b++)
			for (size_t i = 0; i < rings[a]->size(); i++)
				for (size_t k = a == b ? i + 1 : 0; k < rings[b]->size(); k++)
				{
					const auto &r = *rings[a], &s = *rings[b];
					const dvec2 &p = r[i], &q = r[(i + 1) % r.size()], &u = s[k], &v = s[(k + 1) % s.size()];
					if (a == b && (k == i + 1 || (k + 1) % s.size() == i))
					{ // Neighbours: only not back on themselves.
						const bool back = k == i + 1 ? Bend(q - p, v - u) > 179.999 : Bend(v - u, q - p) > 179.999;
						if (back)
							return "The line goes back on itself";
					}
					else if (Touching(p, q, u, v, Near))
						return a == b ? "The line crosses itself"
							   : a    ? "Two holes touch each other"
									  : "A hole crosses the outline";
				}
	if (std::abs(AreaOf(outline.Points)) < Near * Near)
		return "All of its points lie on one line";
	for (size_t h = 0; h < outline.Holes.size(); h++)
	{
		if (!Inside(outline.Points, outline.Holes[h][0]))
			return "A hole lies outside";
		for (size_t o = 0; o < outline.Holes.size(); o++)
			if (o != h && Inside(outline.Holes[o], outline.Holes[h][0]))
				return "A hole lies in another";
	}
	return {};
}

bool Prism(Maker& maker, const Outline& outline, double height, double sharp, uint32_t& sides,
	std::span<const std::vector<double>> bends)
{
	std::vector<std::vector<dvec2>> rings{outline.Points};
	rings.insert(rings.end(), outline.Holes.begin(), outline.Holes.end());
	std::vector<std::vector<double>> corners(bends.begin(), bends.end());
	for (size_t i = corners.size(); i < rings.size(); i++)
		corners.push_back(BendsOf(rings[i]));
	for (size_t i = 0; i < rings.size(); i++)
		if ((AreaOf(rings[i]) > 0) != (i == 0))
		{
			std::reverse(rings[i].begin(), rings[i].end());
			std::reverse(corners[i].begin(), corners[i].end());
		}
	std::vector<std::array<uint32_t, 3>> flat;
	if (!Triangulate(rings, flat))
		return false;
	std::vector<dvec2> all;
	dvec2 least{1e300, 1e300}, most{-1e300, -1e300};
	for (const auto& r : rings)
		for (const dvec2& p : r)
		{
			all.push_back(p);
			least = {std::min(least.x, p.x), std::min(least.y, p.y)};
			most = {std::max(most.x, p.x), std::max(most.y, p.y)};
		}
	const double low = std::min(0., height), high = std::max(0., height);
	const auto cover = [&](bool above)
	{
		std::vector<std::array<Corner, 3>> out;
		for (const auto& t : flat)
		{
			const auto corner = [&](uint32_t i)
			{
				return Corner{maker.Point({all[i].x, above ? high : low, all[i].y}),
					{above ? all[i].x - least.x : most.x - all[i].x, all[i].y - least.y}};
			};
			out.push_back(above ? std::array{corner(t[0]), corner(t[2]), corner(t[1])}
								: std::array{corner(t[0]), corner(t[1]), corner(t[2])});
		}
		maker.Triangles(out, sides++);
	};
	cover(true);
	if (height == 0)
		return true;
	cover(false);
	for (size_t r = 0; r < rings.size(); r++)
	{
		const auto& ring = rings[r];
		const Runs runs = RunsOf(corners[r], true, sharp, maker);
		double u = 0;
		for (size_t i = 0; i < ring.size(); i++)
		{
			const dvec2 &a = ring[i], &b = ring[(i + 1) % ring.size()];
			const double to = u + glm::length(b - a);
			maker.Quad({maker.Point({a.x, low, a.y}), {u, low}}, {maker.Point({a.x, high, a.y}), {u, high}},
				{maker.Point({b.x, high, b.y}), {to, high}}, {maker.Point({b.x, low, b.y}), {to, low}},
				sides + runs.Side[i], runs.Smooth[i]);
			u = to;
		}
		sides += runs.Sides;
	}
	return true;
}

namespace
{
void Stand(EditMesh& mesh, const MakeOptions& how, double height)
{
	if (how.Pivot != PivotKind::Base)
		Move(mesh, {0, how.Pivot == PivotKind::Top ? -std::max(height, 0.) : -height / 2, 0});
}
} // namespace

Result<Made> Extrude(const Outline& outline, double height, const MakeOptions& how)
{
	if (std::string wrong = WhatIsWrong(outline); !wrong.empty())
		return Error{std::move(wrong)};
	if (!std::isfinite(height))
		return Error{"the height is no number"};
	Maker maker(how, Space::Plan);
	uint32_t sides = 0;
	if (!Prism(maker, outline, std::abs(height) < Near ? 0 : height, outline.Round, sides))
		return Error{"this outline is too narrow in one place to be filled"};
	EditMesh out = maker.Finish();
	Stand(out, how, height);
	return Made{std::move(out), {}};
}

// --- paths ---

namespace
{

// The path with its corners rounded or cut, as far as the pieces beside them are long enough.
std::vector<dvec2> WithCorners(const std::vector<dvec2>& path, const PathOptions& look, bool closed)
{
	if (look.Corners == PathCorners::Sharp || look.Radius <= Near)
		return path;
	const size_t n = path.size();
	std::vector<dvec2> out;
	for (size_t i = 0; i < n; i++)
	{
		const dvec2& p = path[i];
		if (!closed && (!i || i + 1 == n))
		{
			out.push_back(p);
			continue;
		}
		const dvec2 a = path[(i + n - 1) % n] - p, b = path[(i + 1) % n] - p;
		const double turn = Bend(a * -1.0, b) * Pi / 180, tan = std::tan(turn / 2);
		const double room =
			std::min(glm::length(a) * (closed || i > 1 ? 0.5 : 1), glm::length(b) * (closed || i + 2 < n ? 0.5 : 1));
		const bool round = look.Corners == PathCorners::Round;
		const double back = std::min(round ? look.Radius * tan : look.Radius, room);
		if (turn < 1e-4 || turn > Pi - 1e-4 || back < Near)
		{
			out.push_back(p);
			continue;
		}
		const dvec2 from = p + Direction(a) * back, to = p + Direction(b) * back;
		const int steps = round ? std::max(1, int(std::ceil(turn / (Pi / 16) - 1e-9))) : 1;
		const double radius = back / tan, side = Cross2(a * -1.0, b) > 0 ? 1 : -1;
		const dvec2 middle = from + Left(Direction(a) * -1.0) * (side * radius), d = from - middle;
		for (int s = 0; s <= steps; s++)
		{
			const double t = side * turn * s / steps;
			out.push_back(!s           ? from
						  : s == steps ? to
									   : middle + dvec2{d.x * std::cos(t) - d.y * std::sin(t),
													  d.x * std::sin(t) + d.y * std::cos(t)});
		}
	}
	std::vector<dvec2> clean;
	for (const dvec2& p : out)
		if (clean.empty() || glm::length(p - clean.back()) > Near)
			clean.push_back(p);
	if (closed && clean.size() > 1 && glm::length(clean.front() - clean.back()) <= Near)
		clean.pop_back();
	return clean;
}

constexpr double Mitre = 4; // Times its width: a corner that would reach farther is cut off.

// A path that rises has a cross-section at each corner; it may pass over itself, but not through.
Result<Made> Ramp(const std::vector<dvec2>& path, const PathOptions& look, double lo, double hi, const MakeOptions& how)
{
	const size_t n = path.size();
	std::vector<double> distance{0}, bends{0};
	for (size_t i = 0; i + 1 < n; i++)
		distance.push_back(distance.back() + glm::length(path[i + 1] - path[i]));
	struct Cross
	{
		dvec2 L{0.0}, R{0.0};
		double Y;
	};
	std::vector<Cross> at;
	for (size_t i = 0; i < n; i++)
	{
		const dvec2 a = i ? Direction(path[i] - path[i - 1]) : Direction(path[1] - path[0]),
					b = i + 1 < n ? Direction(path[i + 1] - path[i]) : a;
		const double fold = 1 + glm::dot(a, b);
		if (2 / fold > Mitre * Mitre)
			return Error{std::format("corner {} is too sharp for a path that rises", i)};
		const dvec2 m = (Left(a) + Left(b)) * (1 / fold);
		at.push_back({path[i] + m * hi, path[i] + m * lo, look.Rise * distance[i] / distance.back()});
		if (i && i + 1 < n)
			bends.push_back(Bend(a, b));
	}
	for (size_t i = 0; i + 1 < n; i++)
	{
		const dvec2 d = Direction(path[i + 1] - path[i]);
		if (glm::dot(at[i + 1].L - at[i].L, d) < Near || glm::dot(at[i + 1].R - at[i].R, d) < Near)
			return Error{"the path bends too tightly for its width"};
	}
	for (size_t i = 0; i + 2 < n; i++)
		for (size_t k = i + 2; k + 1 < n; k++)
		{ // What of the one lies over or under the other.
			std::vector<dvec2> both{at[i].R, at[i + 1].R, at[i + 1].L, at[i].L};
			const std::array other{at[k].R, at[k + 1].R, at[k + 1].L, at[k].L};
			for (size_t e = 0; e < 4 && !both.empty(); e++)
			{
				const dvec2 a = other[e], d = other[(e + 1) % 4] - a;
				std::vector<dvec2> in;
				for (size_t c = 0; c < both.size(); c++)
				{
					const dvec2 &p = both[c], &q = both[(c + 1) % both.size()];
					const double s = Cross2(d, p - a), t = Cross2(d, q - a);
					if (s >= 0)
						in.push_back(p);
					if ((s >= 0) != (t >= 0))
						in.push_back(p + (q - p) * (s / (s - t)));
				}
				both = std::move(in);
			}
			if (both.size() < 3 || std::abs(AreaOf(both)) < Near)
				continue;
			const auto height = [&](size_t s, const dvec2& p)
			{
				const dvec2 d = path[s + 1] - path[s];
				return at[s].Y +
					   (at[s + 1].Y - at[s].Y) * std::clamp(glm::dot(p - path[s], d) / glm::dot(d, d), 0., 1.);
			};
			double least = 1e300, most = -1e300;
			for (const dvec2& p : both)
			{
				least = std::min(least, height(k, p) - height(i, p));
				most = std::max(most, height(k, p) - height(i, p));
			}
			if (least < look.Height && most > -look.Height)
				return Error{"the path runs into itself where it crosses: let it rise more, or make it lower"};
		}

	Maker m(how, Space::Plan);
	const bool round = look.Corners == PathCorners::Round;
	const uint32_t top = round ? m.Smooth() : 0, below = round ? m.Smooth() : 0;
	const Runs runs = RunsOf(bends, false, round ? 16 : 0, m);
	std::vector<uint32_t> other(runs.Sides + 1); // The smooth numbers of the right side.
	const double h = look.Height;
	for (size_t i = 0; i + 1 < n; i++)
	{
		const dvec2 d = path[i + 1] - path[i], way = Direction(d);
		const double slope = std::hypot(glm::length(d), at[i + 1].Y - at[i].Y) / glm::length(d);
		const auto corner = [&](const dvec2& p, double y, double up, int seen) { // Seen: 0 from above, 1 from below, 2 from the left, 3 from the right.
            const double along = distance[i] + glm::dot(p - path[i], way), aside = -glm::dot(p - path[i], Left(way));
            const dvec2 uv = seen == 0 ? dvec2{aside + hi, along * slope} : seen == 1 ? dvec2{-aside - lo, along * slope} : dvec2{seen == 2 ? -along : along, y + up};
            return Corner{m.Point({p.x, y + up, p.y}), uv};
        };
		const Cross &a = at[i], &b = at[i + 1];
		m.Strip(std::array{corner(a.L, a.Y, h, 0), corner(b.L, b.Y, h, 0)},
			std::array{corner(a.R, a.Y, h, 0), corner(b.R, b.Y, h, 0)}, 0, top);
		if (h == 0)
			continue;
		m.Strip(std::array{corner(a.R, a.Y, 0, 1), corner(b.R, b.Y, 0, 1)},
			std::array{corner(a.L, a.Y, 0, 1), corner(b.L, b.Y, 0, 1)}, 1, below);
		const uint32_t s = runs.Side[i];
		if (runs.Smooth[i] && !other[s])
			other[s] = m.Smooth();
		m.Quad(corner(b.L, b.Y, 0, 2), corner(b.L, b.Y, h, 2), corner(a.L, a.Y, h, 2), corner(a.L, a.Y, 0, 2),
			4 + 2 * s, runs.Smooth[i]);
		m.Quad(corner(a.R, a.Y, 0, 3), corner(a.R, a.Y, h, 3), corner(b.R, b.Y, h, 3), corner(b.R, b.Y, 0, 3),
			5 + 2 * s, other[s]);
	}
	if (h > 0)
		for (const bool end : {false, true})
		{
			const Cross& c = end ? at.back() : at.front();
			const dvec2 &l = end ? c.R : c.L, &r = end ? c.L : c.R;
			const double wide = hi - lo;
			m.Quad({m.Point({l.x, c.Y, l.y}), {0, c.Y}}, {m.Point({l.x, c.Y + h, l.y}), {0, c.Y + h}},
				{m.Point({r.x, c.Y + h, r.y}), {wide, c.Y + h}}, {m.Point({r.x, c.Y, r.y}), {wide, c.Y}}, 2 + end);
		}
	EditMesh out = m.Finish();
	Stand(out, how, h);
	return Made{std::move(out), {}};
}

} // namespace

Result<Made> ExtrudePath(std::span<const dvec2> path, const PathOptions& look, const MakeOptions& how)
{
	std::vector<dvec2> line;
	for (const dvec2& p : path)
	{
		if (!std::isfinite(p.x) || !std::isfinite(p.y))
			return Error{"a point is nowhere"};
		if (line.empty() || glm::length(p - line.back()) > Near)
			line.push_back(p);
	}
	bool closed = look.IsClosed;
	if (closed && line.size() > 1 && glm::length(line.front() - line.back()) <= Near)
		line.pop_back();
	if (line.size() < 2)
		return Error{"a path needs at least two points"};
	closed &= line.size() > 2;
	if (!(look.Width > Near) || !std::isfinite(look.Width))
		return Error{"the path has no width"};
	if (!(look.Height >= 0) || !std::isfinite(look.Height) || !std::isfinite(look.Rise) || !std::isfinite(look.Radius))
		return Error{"the height is no number of metres"};
	const double lo = look.Side == PathSide::Left    ? 0
					  : look.Side == PathSide::Right ? -look.Width
													 : -look.Width / 2,
				 hi = lo + look.Width; // To its left.
	line = WithCorners(line, look, closed);
	if (std::abs(look.Rise) > Near && !closed)
		return Ramp(line, look, lo, hi, how);

	// Every piece and every corner by itself, then all of it as one: so it may also cross itself.
	std::vector<std::vector<dvec2>> pieces;
	const size_t n = line.size(), count = n - !closed;
	for (size_t i = 0; i < count; i++)
	{
		const dvec2 &a = line[i], &b = line[(i + 1) % n], w = Direction(b - a), s = Left(w);
		pieces.push_back({a + s * lo, b + s * lo, b + s * hi, a + s * hi});
		if (!closed && i + 1 == count)
			break;
		const dvec2 after = Direction(line[(i + 2) % n] - b), t = Left(after);
		const double turn = Cross2(w, after), out = turn > 0 ? lo : hi, fold = 1 + glm::dot(w, after);
		if (std::abs(turn) < 1e-12 || out == 0)
			continue;
		std::vector<dvec2> joint{b, b + s * out};
		if (2 / fold <= Mitre * Mitre)
			joint.push_back(b + (s + t) * (out / fold));
		joint.push_back(b + t * out);
		if (AreaOf(joint) < 0)
			std::reverse(joint.begin(), joint.end());
		pieces.push_back(std::move(joint));
	}
	Maker maker(how, Space::Plan);
	uint32_t sides = 0;
	for (const Outline& o : Unite(pieces))
		if (!Prism(maker, o, look.Height, look.Corners == PathCorners::Round ? 16 : 0, sides))
			return Error{"this path is too narrow in one place to be filled"};
	EditMesh out = maker.Finish();
	if (out.IsEmpty())
		return Error{"nothing comes of this path"};
	Stand(out, how, look.Height);
	return Made{std::move(out), {}};
}

} // namespace Engine::Editor::Modelling
