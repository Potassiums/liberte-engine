#pragma once
#include "Editor/Modelling/MeshWork.h"

#include <algorithm>

namespace Engine::Editor::Modelling
{

// One triangle that is cut: its points on the plane, and the triangles between them, none thinner than they have to be.
class Plate
{
public:
	std::vector<uint32_t> Ids; // The first three: its corners.
	std::vector<std::array<uint32_t, 3>> Parts;
	void Add(uint32_t id, const dvec2& at)
	{
		Ids.push_back(id);
		m_At.push_back(at);
	}
	void Begin() { Put(Parts.size(), {0, 1, 2}); }
	// The points on an edge from a to b, in order; the middle one first, so that no fan grows from one end.
	void Edge(uint32_t a, uint32_t b, uint32_t from, uint32_t to)
	{
		if (from == to)
			return;
		const uint32_t p = from + (to - from) / 2;
		size_t k = 0;
		const size_t i = With(a, b, k), n = Parts.size();
		const uint32_t third = Parts[i][(k + 2) % 3];
		Put(i, {a, p, third});
		Put(n, {p, b, third});
		Better(p, i);
		Better(p, n);
		Edge(a, p, from, p);
		Edge(p, b, p + 1, to);
	}
	bool Inner(uint32_t p)
	{
		// From the last one towards the point; should that go round in a ring, all are looked at.
		size_t best = m_Last < Parts.size() ? m_Last : 0, side = 0;
		double most = Depth(best, p, side);
		for (size_t steps = Parts.size(), k = 0; steps && most < 0; steps--)
		{
			const size_t next = With(Parts[best][(side + 1) % 3], Parts[best][side], k);
			if (next == Parts.size())
				break;
			most = Depth(best = next, p, side);
		}
		if (most < 0) // Just beyond the line of an edge need not be near the edge: the deepest is the one.
			for (size_t i = 0, at = 0; i < Parts.size(); i++)
				if (const double d = Depth(i, p, at); d > most)
				{
					most = d;
					best = i;
					side = at;
				}
		if (most < -Near)
			return false;
		m_Last = best;
		const auto [a, b, c] = std::array{Parts[best][side], Parts[best][(side + 1) % 3], Parts[best][(side + 2) % 3]};
		const size_t n = Parts.size();
		if (most > Near)
		{
			Put(best, {a, b, p});
			Put(n, {b, c, p});
			Put(n + 1, {c, a, p});
			Better(p, best);
			Better(p, n);
			Better(p, n + 1);
			return true;
		}
		size_t k = 0;
		const size_t other = With(b, a, k);
		if (other == n)
			return false;
		const uint32_t d = Parts[other][(k + 2) % 3];
		Put(best, {a, p, c});
		Put(other, {b, p, d});
		Put(n, {p, b, c});
		Put(n + 1, {p, a, d});
		Better(p, best);
		Better(p, other);
		Better(p, n);
		Better(p, n + 1);
		return true;
	}
	// A line that has to be there: what is across it is taken out, and both sides are covered anew.
	bool Line(uint32_t p, uint32_t q)
	{
		size_t k = 0;
		m_Kept.Put(std::min(p, q), std::max(p, q), 1);
		if (With(p, q, k) < Parts.size() || With(q, p, k) < Parts.size())
			return true;
		size_t i = 0;
		uint32_t x = ListEnd, y = ListEnd;
		for (; i < Parts.size(); i++)
		{
			const auto& t = Parts[i];
			for (k = 0; k < 3 && t[k] != p; k++)
			{
			}
			if (k < 3 && Off(p, q, x = t[(k + 1) % 3]) < 0 && Off(p, q, y = t[(k + 2) % 3]) > 0 && Off(x, y, q) < 0)
				break;
		}
		if (i == Parts.size())
			return false;
		std::vector<size_t> strip{i};
		std::vector<uint32_t> left{y}, right{q, p, x};
		for (;;)
		{
			if (std::abs(Off(p, q, x)) < Near || std::abs(Off(p, q, y)) < Near)
				return false; // a point on the line that nobody knows of.
			if (m_Kept.Find(std::min(x, y), std::max(x, y)))
				return false; // Two lines across each other.
			i = With(y, x, k);
			if (i == Parts.size() || strip.size() > Parts.size())
				return false;
			strip.push_back(i);
			const uint32_t z = Parts[i][(k + 2) % 3];
			if (z == q)
				break;
			if (Off(p, q, z) > 0)
				left.push_back(y = z);
			else
				right.push_back(x = z);
		}
		left.push_back(q);
		left.push_back(p);
		std::reverse(left.begin(), left.end()); // p, q, and back.
		std::vector<std::array<uint32_t, 3>> made;
		for (const auto* round : {&left, &right})
		{
			std::vector<dvec2> at;
			for (const uint32_t c : *round)
				at.push_back(m_At[c]);
			std::vector<std::array<uint32_t, 3>> three;
			if (!Cover(at, three))
				return false;
			for (const auto& t : three)
				made.push_back({(*round)[t[0]], (*round)[t[1]], (*round)[t[2]]});
		}
		for (size_t j = 0; j < made.size(); j++)
			Put(strip[j], made[j]);
		return true;
	}

	size_t With(uint32_t a, uint32_t b, size_t& side)
	{ // The part with this edge, that way round; none: parts.size().
		if (const uint32_t* i = m_Sides.Find(a, b))
			for (side = 0; side < 3; side++)
				if (Parts[*i][side] == a && Parts[*i][(side + 1) % 3] == b)
					return *i;
		return Parts.size();
	}

private:
	static constexpr double Near = 1e-8;
	void Put(size_t i, const std::array<uint32_t, 3>& t)
	{
		if (i == Parts.size())
			Parts.push_back(t);
		else
			Parts[i] = t;
		for (size_t k = 0; k < 3; k++)
			m_Sides.Put(t[k], t[(k + 1) % 3], 0) = uint32_t(i);
	}
	double Depth(size_t i, uint32_t p, size_t& side) const
	{ // How far inside a part, and from which edge.
		double least = 1e300;
		for (size_t k = 0; k < 3; k++)
			if (const double d = Off(Parts[i][k], Parts[i][(k + 1) % 3], p); d < least)
			{
				least = d;
				side = k;
			}
		return least;
	}
	// The edge opposite a new point is turned towards it where that makes both less thin, and so on behind it.
	void Better(uint32_t p, size_t i)
	{
		size_t k = 0, j = 0;
		while (Parts[i][k] != p)
			++k;
		const uint32_t a = Parts[i][(k + 1) % 3], b = Parts[i][(k + 2) % 3];
		const size_t other = With(b, a, j);
		if (other == Parts.size())
			return;
		const uint32_t d = Parts[other][(j + 2) % 3];
		const auto slope = [&](uint32_t c) { // The cotangent of the angle opposite the edge.
            const double x = m_At[a].x - m_At[c].x, y = m_At[a].y - m_At[c].y, u = m_At[b].x - m_At[c].x, v = m_At[b].y - m_At[c].y;
            return (x * u + y * v) / std::max(std::abs(x * v - y * u), 1e-300);
        };
		if (!(slope(p) + slope(d) < -1e-6) || Off(p, d, a) > -Near || Off(p, d, b) < Near)
			return;
		Put(i, {p, a, d});
		Put(other, {p, d, b});
		Better(p, i);
		Better(p, other);
	}
	double Off(uint32_t a, uint32_t b, uint32_t p) const
	{
		return Turn(m_At[a], m_At[b], m_At[p]) / Apart(m_At[a], m_At[b]);
	} // Metres to the left of a line.
	std::vector<dvec2> m_At;
	Pairs m_Sides, m_Kept;
	size_t m_Last = 0;
};

} // namespace Engine::Editor::Modelling
