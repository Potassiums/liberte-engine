#include "Editor/Modelling/MeshWork.h"

#include <algorithm>
#include <bit>
#include <climits>

// How it goes: a block without hollows is what lies behind all of its sides. For each point of the mesh it is said
// once, and with one tolerance, whether it is before, on or behind each side; an edge that goes through a side gets one
// point there, for all its triangles. From then on nothing is measured any more: what of the mesh lies in the block
// follows from these words alone, its border runs along the block's sides, and they are filled up to that border. So it
// comes out closed however flat, thin or long the things are that meet: there are no two answers that could contradict
// each other.
namespace Engine::Editor::Modelling
{
namespace
{
constexpr double Near = 1e-6; // Metres: what is no farther from a side lies on it.

double FarFrom(const dvec3& p, const dvec3& a, const dvec3& b, const dvec3& c)
{ // a point from a triangle.
	const dvec3 n = Direction(glm::cross(b - a, c - a));
	double least = 1e300;
	bool in = true;
	for (const auto& [q, r] : {std::pair(a, b), std::pair(b, c), std::pair(c, a)})
	{
		const dvec3 way = r - q;
		least = std::min(least,
			glm::length(q + way * std::clamp(glm::dot(p - q, way) / std::max(glm::dot(way, way), 1e-300), 0., 1.) - p));
		in = in && glm::dot(n, glm::cross(way, p - q)) > 0;
	}
	return in ? std::abs(glm::dot(n, p - a)) : least;
}

class Carver
{
public:
	Carver(EditMesh& mesh, const Block& block, Joining op)
		: m__(mesh),
		  m_Block(block),
		  m_Op(op),
		  m_Cut(256)
	{
		for (const auto& side : block.Sides)
		{
			dvec3 n{0.0};
			for (size_t i = 1; i + 1 < side.Round.size(); i++)
				n = n + glm::cross(block.Points[side.Round[i]] - block.Points[side.Round[0]],
							block.Points[side.Round[i + 1]] - block.Points[side.Round[0]]);
			m_Planes.push_back({Direction(n), block.Points[side.Round[0]]});
		}
	}
	bool Run(uint32_t group, Changed& changed)
	{
		Reach();
		std::vector<Arc> arcs;
		for (const Part& p : m_Parts)
			for (uint32_t i = 0; p.Gone && i < p.Count; i++)
				arcs.push_back({m_Rounds[p.First + i], m_Rounds[p.First + (i + 1) % p.Count]});
		Cancel(arcs);
		std::vector<EditTriangle> made;
		if (!Border(arcs) || !Sides(group, made))
			return false;
		const bool any =
			!made.empty() || std::any_of(m_Parts.begin(), m_Parts.end(), [](const Part& p) { return p.Gone; });
		if (any)
			Build(made, changed);
		return true;
	}

private:
	struct Plane
	{
		dvec3 Normal{0.0}, At{0.0};
	};
	struct Where
	{
		uint16_t Before = 0, On = 0;
	}; // a bit for each side; neither: behind it.
	struct Part
	{
		uint32_t Triangle, First, Count;
		bool Gone;
		uint32_t Side = ListEnd;
	}; // What of a triangle lies in the block, from rounds_; the side it lies on.
	struct Node
	{
		uint32_t Point;
		std::array<int, 8> More{};
		double Along = 0;
	}; // More: arcs that come in, less those that go out, on each side.
	struct Rim
	{
		uint32_t A, B;
		std::array<uint32_t, 2> Side;
		std::vector<uint32_t> Nodes;
		std::vector<int> Times;
		std::vector<std::array<int, 2>> Own;
	}; // An edge of the block; the first side goes round from a to b.
	struct Corner
	{
		uint32_t Point = ListEnd;
		uint16_t Sides = 0;
		std::array<int, 8> More{};
	};

	double Above(size_t side, const dvec3& p) const { return glm::dot(m_Planes[side].Normal, p - m_Planes[side].At); }
	static int Is(const Where& w, size_t side) { return w.Before >> side & 1 ? 1 : w.On >> side & 1 ? 0 : -1; }
	static void Put(Where& w, size_t side, int is)
	{
		w.Before |= uint16_t((is > 0) << side);
		w.On |= uint16_t((is == 0) << side);
	}

	// The point where an edge goes through a side. Between the two ends it lies to the other sides as something between
	// them does.
	uint32_t Through(uint32_t u, uint32_t v, size_t side)
	{
		if (u > v)
			std::swap(u, v);
		const uint32_t p = m_Cut.Put(u, v, uint32_t(m__.Points.size()));
		if (p < m__.Points.size())
			return p;
		const dvec3 a = m__.Points[u], b = m__.Points[v];
		const double x = Above(side, a), y = Above(side, b);
		m__.Points.push_back(a + (b - a) * (x != y ? std::clamp(x / (x - y), 0., 1.) : 0.5));
		Where w;
		for (size_t s = 0; s < m_Planes.size(); s++)
		{
			const int first = Is(m_Where[u], s), second = Is(m_Where[v], s);
			const double far = Above(s, m__.Points[p]);
			Put(w, s,
				s == side ? 0
						  : std::clamp(far > Near    ? 1
									   : far < -Near ? -1
													 : 0,
								std::min(first, second), std::max(first, second)));
		}
		m_Where.push_back(w);
		return p;
	}

	void Reach()
	{ // What of each triangle lies in the block.
		m_Where.resize(m__.Points.size());
		for (size_t i = 0; i < m_Where.size(); i++)
			for (size_t s = 0; s < m_Planes.size(); s++)
				if (const double far = Above(s, m__.Points[i]); far >= -Near)
					Put(m_Where[i], s, far > Near);
		std::vector<uint32_t> round, next;
		for (uint32_t t = 0; t < m__.Triangles.size(); t++)
		{
			const auto& at = m__.Triangles[t].At;
			if (m_Where[at[0]].Before & m_Where[at[1]].Before & m_Where[at[2]].Before)
				continue;
			round.assign(at.begin(), at.end());
			for (size_t s = 0; s < m_Planes.size() && !round.empty(); s++)
			{
				next.clear();
				for (size_t i = 0; i < round.size(); i++)
				{
					const uint32_t u = round[i], v = round[(i + 1) % round.size()];
					if (Is(m_Where[u], s) <= 0)
						next.push_back(u);
					if (Is(m_Where[u], s) * Is(m_Where[v], s) < 0)
						next.push_back(Through(u, v, s));
				}
				next.erase(std::unique(next.begin(), next.end()), next.end());
				while (next.size() > 1 && next.front() == next.back())
					next.pop_back();
				round.swap(next);
			}
			if (round.empty())
				continue;
			Part p{t, uint32_t(m_Rounds.size()), uint32_t(round.size()), round.size() > 2};
			uint32_t on = ~0u;
			for (const uint32_t c : round)
				on &= m_Where[c].On;
			if (p.Gone && on)
			{ // It lies on a side: that one of both stays that looks out of what comes of them.
				const dvec3 n = CrossOf(m__, m__.Triangles[t]);
				double most = 0;
				for (size_t s = 0; s < m_Planes.size(); s++)
					if (const double by = glm::dot(n, m_Planes[s].Normal); on >> s & 1 && std::abs(by) > std::abs(most))
					{
						most = by;
						p.Side = uint32_t(s);
					}
				p.Gone = (most > 0) == (m_Op == Joining::Subtract);
			}
			m_Parts.push_back(p);
			m_Rounds.insert(m_Rounds.end(), round.begin(), round.end());
		}
		// A body's faces that lie on one side one over the other have less than the tolerance between them: there they
		// go together.
		for (uint32_t s = 0; s < m_Planes.size(); s++)
		{
			std::vector<uint32_t> away, stay;
			for (uint32_t i = 0; i < m_Parts.size(); i++)
				if (m_Parts[i].Side == s)
					(m_Parts[i].Gone ? away : stay).push_back(i);
			for (const uint32_t i : stay)
				m_Parts[i].Gone =
					std::any_of(away.begin(), away.end(), [&](uint32_t j) { return Over(m_Parts[i], m_Parts[j]); });
		}
	}
	bool Over(const Part& p, const Part& q) const
	{ // Seen square to the side both lie on.
		for (const auto& [one, other] : {std::pair(&p, &q), std::pair(&q, &p)})
			for (uint32_t i = 0; i < one->Count; i++)
			{
				const dvec3 a = m__.Points[m_Rounds[one->First + i]],
							way = glm::cross(
								m_Planes[p.Side].Normal, m__.Points[m_Rounds[one->First + (i + 1) % one->Count]] - a);
				const auto reach = [&](const Part& of)
				{
					double lo = 1e300, hi = -1e300;
					for (uint32_t k = 0; k < of.Count; k++)
					{
						lo = std::min(lo, glm::dot(way, m__.Points[m_Rounds[of.First + k]] - a));
						hi = std::max(hi, glm::dot(way, m__.Points[m_Rounds[of.First + k]] - a));
					}
					return std::pair(lo, hi);
				};
				const auto [lo, hi] = reach(*one);
				const auto [lo2, hi2] = reach(*other);
				if (std::min(hi, hi2) - std::max(lo, lo2) <= Near * glm::length(way))
					return false;
			}
		return true;
	}

	// Gives each arc of the border to a side it lies on, and hangs up on the block's edges what comes to them.
	bool Border(const std::vector<Arc>& arcs)
	{
		m_Arcs.resize(m_Planes.size());
		m_RimOf.resize(m_Planes.size());
		m_Corners.resize(m_Block.Points.size());
		for (uint32_t s = 0; s < m_Planes.size(); s++)
		{
			const auto& round = m_Block.Sides[s].Round;
			for (size_t i = 0; i < round.size(); i++)
			{
				const uint32_t a = round[i], b = round[(i + 1) % round.size()];
				m_Corners[a].Sides |= uint16_t(1 << s);
				const auto known =
					std::find_if(m_Rims.begin(), m_Rims.end(), [&](const Rim& r) { return r.A == b && r.B == a; });
				m_RimOf[s].push_back(uint32_t(known - m_Rims.begin()));
				if (known == m_Rims.end())
					m_Rims.push_back({a, b, {s, s}, {}, {}, {}});
				else
					known->Side[1] = s;
			}
		}
		std::vector<uint32_t> ids;
		for (const uint32_t p : m_Rounds) // Also what only touches.
			if (std::popcount(m_Where[p].On) > 1)
				ids.push_back(p);
		std::sort(ids.begin(), ids.end());
		ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
		for (const uint32_t p : ids)
			m_Nodes.push_back({p});
		std::vector<std::array<uint32_t, 3>>
			flat; // The arcs of what lies on a side go there: where the block is thin they lie on two.
		for (const Part& p : m_Parts)
			for (uint32_t i = 0; p.Gone && p.Side != ListEnd && i < p.Count; i++)
				flat.push_back({m_Rounds[p.First + i], m_Rounds[p.First + (i + 1) % p.Count], p.Side});
		std::sort(flat.begin(), flat.end());
		for (const Arc& a : arcs)
		{
			const uint32_t on = m_Where[a.From].On & m_Where[a.To].On;
			if (!on)
				return false;
			uint32_t s = ListEnd;
			for (auto own = std::lower_bound(flat.begin(), flat.end(), std::array{a.From, a.To, 0u});
				s == ListEnd && own != flat.end() && (*own)[0] == a.From && (*own)[1] == a.To; own++)
				std::swap(s, (*own)[2]);
			if (s == ListEnd)
				s = uint32_t(std::countr_zero(on));
			m_Arcs[s].push_back(a);
			for (const auto& [p, by] : {std::pair(a.From, -1), std::pair(a.To, 1)})
				if (const auto n = std::lower_bound(ids.begin(), ids.end(), p); n != ids.end() && *n == p)
					m_Nodes[size_t(n - ids.begin())].More[s] += by;
		}
		std::vector<uint32_t> cornerOf(m_Nodes.size(), ListEnd);
		std::vector<double> least(m_Corners.size(), 2 * Near);
		for (uint32_t i = 0; i < m_Nodes.size(); i++)
		{
			Node& n = m_Nodes[i];
			const dvec3& p = m__.Points[n.Point];
			const uint32_t on = m_Where[n.Point].On;
			const auto rim = std::find_if(
				m_Rims.begin(), m_Rims.end(), [&](const Rim& r) { return on == (1u << r.Side[0] | 1u << r.Side[1]); });
			if (rim != m_Rims.end())
			{
				n.Along = glm::dot(p - m_Block.Points[rim->A], m_Block.Points[rim->B] - m_Block.Points[rim->A]);
				rim->Nodes.push_back(i);
				continue;
			}
			double most = 1e300;
			for (uint32_t c = 0; c < m_Corners.size(); c++)
				if (const double far = glm::length(p - m_Block.Points[c]);
					(m_Corners[c].Sides & on) == on && far < most)
				{
					most = far;
					cornerOf[i] = c;
				}
			if (cornerOf[i] == ListEnd)
				return false; // On two sides that touch nowhere: the block is thinner than the tolerance.
			Corner& c = m_Corners[cornerOf[i]];
			if (most < least[cornerOf[i]])
			{
				least[cornerOf[i]] = most;
				c.Point = n.Point;
			}
			for (size_t s = 0; s < 8; s++)
				c.More[s] += n.More[s];
		}
		for (uint32_t c = 0; c < m_Corners.size(); c++)
			if (m_Corners[c].Point == ListEnd)
			{
				m_Corners[c].Point = uint32_t(m__.Points.size());
				m__.Points.push_back(m_Block.Points[c]);
				m_Where.push_back({0, m_Corners[c].Sides});
			}
		for (uint32_t i = 0; i < m_Nodes.size(); i++) // What belongs to a corner but is not there gets a line to it.
			for (uint32_t s = 0; cornerOf[i] != ListEnd && s < m_Planes.size(); s++)
				for (int k = m_Nodes[i].More[s]; k; k += k > 0 ? -1 : 1)
				{
					const uint32_t p = m_Nodes[i].Point, c = m_Corners[cornerOf[i]].Point;
					m_Arcs[s].push_back(k > 0 ? Arc{p, c} : Arc{c, p});
				}
		for (Rim& r : m_Rims)
		{
			std::sort(r.Nodes.begin(), r.Nodes.end(), [&](uint32_t a, uint32_t b)
				{ return m_Nodes[a].Along != m_Nodes[b].Along ? m_Nodes[a].Along < m_Nodes[b].Along : a < b; });
			r.Own.resize(r.Nodes.size() + 1);
			const auto place = [&](uint32_t p) { // 0: a, then its nodes, then b.
                const auto n = std::lower_bound(ids.begin(), ids.end(), p);
                const size_t i = size_t(n - ids.begin());
                if (n == ids.end() || *n != p) return -1;
                if (cornerOf[i] != ListEnd) return cornerOf[i] == r.A ? 0 : cornerOf[i] == r.B ? int(r.Nodes.size()) + 1 : -1;
                const auto at = std::find(r.Nodes.begin(), r.Nodes.end(), uint32_t(i));
                return at == r.Nodes.end() ? -1 : int(at - r.Nodes.begin()) + 1;
            };
			for (size_t k = 0; k < 2; k++) // Arcs that run along the edge themselves.
				for (const Arc& a : m_Arcs[r.Side[k]])
				{
					const int from = place(a.From), to = from < 0 ? -1 : place(a.To);
					for (int i = std::min(from, to); to >= 0 && i < std::max(from, to); i++)
						r.Own[size_t(i)][k] += (from < to) == (k == 0) ? 1 : -1;
				}
		}
		return true;
	}

	dvec3 PlaceOn(const Rim& r, size_t i) const
	{
		return m__.Points[i == 0               ? m_Corners[r.A].Point
						  : i > r.Nodes.size() ? m_Corners[r.B].Point
											   : m_Nodes[r.Nodes[i - 1]].Point];
	}

	// How often each piece of the block's edges is wanted as the border of its sides (1 or 0; to subtract, -1 or 0). It
	// changes by what comes in and goes out at the nodes; so all of them hang together, and one number for all is still
	// to be found.
	int Wanted()
	{
		for (Rim& r : m_Rims)
			r.Times.assign(r.Nodes.size() + 1, INT_MIN);
		const auto run = [&](Rim& r, int first)
		{
			for (size_t i = 0; i <= r.Nodes.size(); i++)
			{
				r.Times[i] = first;
				first += i < r.Nodes.size() ? m_Nodes[r.Nodes[i]].More[r.Side[0]] : 0;
			}
		};
		run(m_Rims[0], 0);
		std::vector<uint32_t> list{m_Rims[0].Side[0], m_Rims[0].Side[1]};
		for (size_t n = 0; n < list.size(); n++)
		{
			const uint32_t s = list[n];
			const auto& round = m_Block.Sides[s].Round;
			size_t i = 0;
			while (m_Rims[m_RimOf[s][i]].Times[0] == INT_MIN)
				++i;
			for (size_t k = 0; k < round.size(); k++)
			{
				const size_t here = (i + k) % round.size(), next = (here + 1) % round.size();
				const Rim& r = m_Rims[m_RimOf[s][here]];
				Rim& other = m_Rims[m_RimOf[s][next]];
				if (other.Times[0] != INT_MIN)
					continue;
				const int first = (r.Side[0] == s ? r.Times.back() : r.Times.front()) + m_Corners[round[next]].More[s];
				run(other, first);
				if (other.Side[0] != s)
					run(other, 2 * first - other.Times.back());
				list.push_back(other.Side[0] == s ? other.Side[1] : other.Side[0]);
			}
		}
		// Does the mesh lie round the edges? Asked at the place on them that is the farthest from it.
		const int full = m_Op == Joining::Subtract ? -1 : 1;
		double farthest = 4 * Near;
		int by = 0;
		dvec3 at{0.0};
		for (const Rim& r : m_Rims)
			for (size_t i = 0; i < r.Times.size(); i++)
			{
				const dvec3 a = PlaceOn(r, i), b = PlaceOn(r, i + 1), p = (a + b) * 0.5;
				if (r.Own[i] != std::array<int, 2>{} || glm::length(b - a) < 2 * farthest)
					continue;
				double far = 1e300;
				for (size_t k = 0; k < m_Parts.size() && far > farthest; k++)
				{
					const auto& c = m__.Triangles[m_Parts[k].Triangle].At;
					far = std::min(far, FarFrom(p, m__.Points[c[0]], m__.Points[c[1]], m__.Points[c[2]]));
				}
				if (far > farthest)
				{
					farthest = far;
					at = p;
					by = -r.Times[i];
				}
			}
		if (farthest > 4 * Near)
			return Holds(m__, at) == (m_Op == Joining::Subtract) ? by + full : by;
		// All of them lie in its faces: then most of their length has to come out right, wanted or not wanted.
		double most = -1;
		const auto right = [&](int times) { return times == 0 || times == full; };
		for (int add = -4; add <= 4; add++)
		{
			double sum = 0;
			for (const Rim& r : m_Rims)
				for (size_t i = 0; i < r.Times.size(); i++)
					if (right(r.Times[i] + add + r.Own[i][0]) && right(r.Times[i] + add + r.Own[i][1]))
						sum += glm::length(PlaceOn(r, i + 1) - PlaceOn(r, i));
			if (sum > most || (sum == most && std::abs(add) < std::abs(by)))
			{
				most = sum;
				by = add;
			}
		}
		return by;
	}

	bool Sides(uint32_t group, std::vector<EditTriangle>& made)
	{
		const int by = Wanted();
		for (uint32_t s = 0; s < m_Planes.size(); s++)
		{
			std::vector<Arc>& arcs = m_Arcs[s];
			for (const uint32_t at : m_RimOf[s])
			{
				const Rim& r = m_Rims[at];
				const auto point = [&](size_t i)
				{
					return i == 0               ? m_Corners[r.A].Point
						   : i > r.Nodes.size() ? m_Corners[r.B].Point
												: m_Nodes[r.Nodes[i - 1]].Point;
				};
				for (size_t i = 0; i < r.Times.size(); i++)
					for (int k = r.Times[i] + by; k; k += k > 0 ? -1 : 1)
						arcs.push_back(
							(k > 0) == (r.Side[0] == s) ? Arc{point(i), point(i + 1)} : Arc{point(i + 1), point(i)});
			}
			std::vector<std::array<uint32_t, 3>> three;
			const dvec3 n = m_Planes[s].Normal;
			const int axis = Steepest(n);
			Fill(
				std::move(arcs), [&](uint32_t p)
				{ return Onto(m__.Points[p] - m_Planes[s].At, axis, (n[axis] > 0) == (m_Op != Joining::Subtract)); },
				Near, three);
			for (const auto& t : three)
				made.push_back({t, {}, group + m_Block.Sides[s].Group, 0, m_Block.Material});
		}
		return true;
	}

	void Build(const std::vector<EditTriangle>& made, Changed& changed)
	{
		std::vector<uint8_t> used(m__.Points.size());
		for (const Part& p : m_Parts)
			for (uint32_t i = 0; i < p.Count; i++)
				if (const uint32_t c = m_Rounds[p.First + i]; p.Gone || std::popcount(m_Where[c].On) > 1)
					used[c] = 1;
		std::vector<EditTriangle> fresh;
		std::vector<uint8_t> gone(m__.Triangles.size());
		const auto split = [&](auto&& self, std::vector<uint32_t>& round, uint32_t a, uint32_t b) -> void { // The points on an edge.
            const uint32_t* p = m_Cut.Find(std::min(a, b), std::max(a, b));
            if (!p) return;
            const uint32_t at = *p;
            self(self, round, a, at);
            if (used[at]) round.push_back(at);
            self(self, round, at, b);
        };
		for (const Part& p : m_Parts)
		{
			const EditTriangle from = m__.Triangles[p.Triangle];
			std::vector<uint32_t> round;
			for (size_t k = 0; k < 3; k++)
			{
				round.push_back(from.At[k]);
				split(split, round, from.At[k], from.At[(k + 1) % 3]);
			}
			if (!p.Gone && round.size() == 3)
				continue;
			gone[p.Triangle] = 1;
			changed.Points.insert(changed.Points.end(), from.At.begin(), from.At.end());
			std::vector<Arc> arcs;
			for (size_t i = 0; i < round.size(); i++)
				arcs.push_back({round[i], round[(i + 1) % round.size()]});
			for (uint32_t i = 0; p.Gone && i < p.Count; i++)
				arcs.push_back({m_Rounds[p.First + (i + 1) % p.Count], m_Rounds[p.First + i]});
			const dvec3 n = CrossOf(m__, from), at = m__.Points[from.At[0]];
			const int axis = Steepest(n);
			const auto place = [&](uint32_t c) { return Onto(m__.Points[c] - at, axis, n[axis] > 0); };
			std::vector<std::array<uint32_t, 3>> three;
			Fill(std::move(arcs), place, Near, three);
			const dvec2 a = place(from.At[0]), b = place(from.At[1]), c = place(from.At[2]);
			const double whole = Turn(a, b, c);
			for (const auto& t : three)
			{
				EditTriangle part = from;
				part.At = t;
				for (size_t k = 0; k < 3; k++)
				{
					if (const auto own = std::find(from.At.begin(), from.At.end(), t[k]); own != from.At.end())
					{
						part.Uv[k] = from.Uv[size_t(own - from.At.begin())];
						continue;
					}
					const dvec2 q = place(t[k]);
					const double x = Turn(b, c, q) / whole, y = Turn(c, a, q) / whole, z = 1 - x - y;
					part.Uv[k] = {float(x * from.Uv[0].x + y * from.Uv[1].x + z * from.Uv[2].x),
						float(x * from.Uv[0].y + y * from.Uv[1].y + z * from.Uv[2].y)};
				}
				fresh.push_back(part);
			}
		}
		// What stayed keeps its order; what is new (now, or before in the same change) stands behind it.
		size_t n = 0, old = changed.Any ? changed.From : m__.Triangles.size();
		for (size_t i = 0; i < m__.Triangles.size(); i++)
		{
			if (i == old)
				changed.From = n;
			if (!gone[i])
				m__.Triangles[n++] = m__.Triangles[i];
		}
		if (old == m__.Triangles.size())
			changed.From = n;
		m__.Triangles.resize(n);
		for (const std::vector<EditTriangle>* more : {&std::as_const(fresh), &made})
			for (const EditTriangle& t : *more)
			{
				m__.Triangles.push_back(t);
				changed.Points.insert(changed.Points.end(), t.At.begin(), t.At.end());
			}
		std::sort(changed.Points.begin(), changed.Points.end());
		changed.Points.erase(std::unique(changed.Points.begin(), changed.Points.end()), changed.Points.end());
		changed.Any = true;
	}

	EditMesh& m__;
	const Block& m_Block;
	Joining m_Op;
	std::vector<Plane> m_Planes;
	std::vector<Where> m_Where; // For each point.
	Pairs m_Cut;                // The point on an edge, or on a part of one.
	std::vector<Part> m_Parts;
	std::vector<uint32_t> m_Rounds;
	std::vector<std::vector<Arc>> m_Arcs;       // The border on each side.
	std::vector<std::vector<uint32_t>> m_RimOf; // The edge that begins at each corner of a side.
	std::vector<Rim> m_Rims;
	std::vector<Node> m_Nodes;
	std::vector<Corner> m_Corners;
};
} // namespace

bool Carve(EditMesh& mesh, const Block& block, Joining op, uint32_t group, Changed& changed)
{
	return Carver(mesh, block, op).Run(group, changed);
}

} // namespace Engine::Editor::Modelling
