#include "Editor/Modelling/Plate.h"

#include <climits>
#include <numeric>

namespace Engine::Editor::Modelling
{
namespace
{
using Round = std::vector<uint32_t>;

double AreaOf(const Round& r, std::span<const dvec2> at)
{
	double sum = 0;
	for (size_t i = 1; i + 1 < r.size(); i++)
		sum += Turn(at[r[0]], at[r[i]], at[r[i + 1]]);
	return sum / 2;
}
bool Within(const Round& r, std::span<const dvec2> at, const dvec2& p)
{
	bool in = false;
	for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
		if (const dvec2 &a = at[r[i]], &b = at[r[j]];
			(a.y > p.y) != (b.y > p.y) && p.x < a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y))
			in = !in;
	return in;
}

// Points that touch become one, and an arc that comes by a point goes through it. What that changes is said by
// triangles without a thickness, so that nothing is torn: tidying takes them away again, and with them those points of
// the mesh become one.
void Settle(std::vector<Arc>& arcs, std::span<const dvec2> at, double near, std::vector<std::array<uint32_t, 3>>& thin)
{
	const uint32_t n = uint32_t(at.size());
	std::vector<uint32_t> byX(n), to(n);
	std::iota(byX.begin(), byX.end(), 0u);
	std::sort(byX.begin(), byX.end(), [&](uint32_t a, uint32_t b) { return at[a].x < at[b].x; });
	for (uint32_t i = 0; i < n; i++)
	{
		to[byX[i]] = byX[i];
		for (uint32_t j = i; j-- && at[byX[i]].x - at[byX[j]].x <= near;)
			if (to[byX[j]] == byX[j] && Apart(at[byX[i]], at[byX[j]]) <= near)
			{
				to[byX[i]] = byX[j];
				break;
			}
	}
	const auto add = [&](uint32_t a, uint32_t b, uint32_t c)
	{
		if (a != b && b != c && c != a)
			thin.push_back({a, b, c});
	};
	std::vector<Arc> list, out;
	for (const Arc& a : arcs)
	{
		const uint32_t from = to[a.From], end = to[a.To];
		add(a.From, a.To, end);
		add(a.From, end, from);
		if (from != end)
			list.push_back({from, end});
	}
	Cancel(list);
	while (!list.empty())
	{
		const Arc a = list.back();
		list.pop_back();
		const dvec2 &p = at[a.From], &q = at[a.To];
		const double far = Apart(p, q);
		double least = near;
		uint32_t best = ListEnd;
		for (auto i = std::lower_bound(
				 byX.begin(), byX.end(), std::min(p.x, q.x) - near, [&](uint32_t c, double x) { return at[c].x < x; });
			i != byX.end() && at[*i].x <= std::max(p.x, q.x) + near; ++i)
		{
			const uint32_t c = *i;
			if (to[c] != c || c == a.From || c == a.To)
				continue;
			if (const double off = std::abs(Turn(p, q, at[c])) / far;
				off < least && Apart(p, at[c]) < far && Apart(at[c], q) < far)
			{
				least = off;
				best = c;
			} // Both parts are shorter.
		}
		if (best == ListEnd)
			out.push_back(a);
		else
		{
			add(a.From, a.To, best);
			list.push_back({a.From, best});
			list.push_back({best, a.To});
		}
	}
	Cancel(out);
	arcs = std::move(out);
}

// Follows the arcs until all are used. Where several meet, each goes on with the first one clockwise that no other
// took, so that none crosses another there and pieces that only touch stay apart.
std::vector<Round> RoundsOf(std::vector<Arc>& arcs, std::span<const dvec2> at)
{
	std::sort(arcs.begin(), arcs.end(),
		[](const Arc& a, const Arc& b) { return a.From != b.From ? a.From < b.From : a.To < b.To; });
	const uint32_t n = uint32_t(arcs.size());
	std::vector<uint32_t> byEnd(n), next(n), open;
	std::iota(byEnd.begin(), byEnd.end(), 0u);
	std::sort(byEnd.begin(), byEnd.end(),
		[&](uint32_t a, uint32_t b) { return arcs[a].To != arcs[b].To ? arcs[a].To < arcs[b].To : a < b; });
	struct Way
	{
		double Angle;
		bool Out;
		uint32_t Arc;
	};
	std::vector<Way> ways;
	for (uint32_t i = 0, first = 0; i < n; first = i)
	{ // As many come to a point as leave it: they have the same places in both orders.
		const uint32_t v = arcs[i].From;
		while (i < n && arcs[i].From == v)
			++i;
		if (i - first == 1)
		{
			next[byEnd[first]] = first;
			continue;
		}
		const auto angle = [&](uint32_t p) { return std::atan2(at[p].y - at[v].y, at[p].x - at[v].x); };
		ways.clear();
		for (uint32_t k = first; k < i; k++)
		{
			ways.push_back({angle(arcs[k].To), true, k});
			ways.push_back({angle(arcs[byEnd[k]].From), false, byEnd[k]});
		}
		std::sort(ways.begin(), ways.end(), [](const Way& a, const Way& b)
			{ return a.Angle != b.Angle ? a.Angle > b.Angle
					 : a.Out != b.Out   ? b.Out
										: a.Arc < b.Arc; });
		for (int lap = 0; lap < 2; lap++)
			for (Way& w : ways)
				if (!w.Out)
				{
					if (lap == 0)
						open.push_back(w.Arc);
				}
				else if (w.Arc != ListEnd && !open.empty())
				{
					next[open.back()] = w.Arc;
					open.pop_back();
					w.Arc = ListEnd;
				}
	}
	std::vector<uint8_t> used(n);
	std::vector<Round> out;
	for (uint32_t start = 0; start < n; start++)
		if (!used[start])
		{
			Round& r = out.emplace_back();
			for (uint32_t i = start; !used[i]; i = next[i])
			{
				used[i] = 1;
				r.push_back(arcs[i].From);
			}
		}
	return out;
}

// A hole is joined to what is round it by a line there and back, the shortest one that crosses nothing. What goes round
// the other way and lies in nothing stays as it is: a piece to be filled with triangles that go round that way too.
void JoinHoles(std::vector<Round>& rounds, std::span<const dvec2> at)
{
	std::vector<Round> outer, holes;
	std::vector<double> size;
	for (Round& r : rounds)
		if (const double area = AreaOf(r, at); area > 0)
		{
			outer.push_back(std::move(r));
			size.push_back(area);
		}
		else
			holes.push_back(std::move(r));
	std::vector<size_t> of(holes.size(), SIZE_MAX);
	for (size_t h = 0; h < holes.size(); h++)
	{
		double least = 1e300;
		for (size_t o = 0; o < outer.size(); o++)
		{
			const auto own = std::find_if(holes[h].begin(), holes[h].end(),
				[&](uint32_t p) { return std::find(outer[o].begin(), outer[o].end(), p) == outer[o].end(); });
			if (own != holes[h].end() && size[o] < least && Within(outer[o], at, at[*own]))
			{
				least = size[o];
				of[h] = o;
			}
		}
	}
	struct Way
	{
		double Far;
		size_t Hole, I, J;
	};
	for (size_t o = 0; o < outer.size(); o++)
		for (;;)
		{
			Round& round = outer[o];
			std::vector<Way> ways;
			for (size_t h = 0; h < holes.size(); h++)
				for (size_t i = 0; of[h] == o && i < holes[h].size(); i++)
					for (size_t j = 0; j < round.size(); j++)
						ways.push_back({Apart(at[holes[h][i]], at[round[j]]), h, i, j});
			if (ways.empty())
				break;
			std::sort(ways.begin(), ways.end(), [](const Way& a, const Way& b) { return a.Far < b.Far; });
			const auto inside = [&](const Round& r, size_t i, const dvec2& to) { // Does it leave this corner into what lies to the left?
                const dvec2 &a = at[r[(i + r.size() - 1) % r.size()]], &b = at[r[i]], &c = at[r[(i + 1) % r.size()]];
                return Turn(a, b, c) > 0 ? Turn(a, b, to) > 0 && Turn(b, c, to) > 0 : Turn(a, b, to) > 0 || Turn(b, c, to) > 0;
            };
			const auto crosses = [&](const Round& r, const dvec2& p, const dvec2& q) { // Or does it come by one of its points?
                const double far = Apart(p, q);
                for (size_t i = 0; i < r.size(); i++) {
                    const dvec2 &a = at[r[i]], &b = at[r[(i + 1) % r.size()]];
                    if (a == p || a == q) continue;
                    if (std::abs(Turn(p, q, a)) <= 1e-7 * far && Apart(p, a) < far && Apart(a, q) < far) return true;
                    if (b != p && b != q && Turn(p, q, a) * Turn(p, q, b) < 0 && Turn(a, b, p) * Turn(a, b, q) < 0) return true;
                }
                return false;
            };
			const auto free = std::find_if(ways.begin(), ways.end(),
				[&](const Way& w)
				{
					const dvec2 &p = at[holes[w.Hole][w.I]], &q = at[round[w.J]];
					if (!inside(holes[w.Hole], w.I, q) || !inside(round, w.J, p) || crosses(round, p, q))
						return false;
					for (size_t h = 0; h < holes.size(); h++)
						if (of[h] == o && crosses(holes[h], p, q))
							return false;
					return true;
				});
			const Way w = free != ways.end() ? *free : ways.front();
			Round& hole = holes[w.Hole];
			std::rotate(hole.begin(), hole.begin() + ptrdiff_t(w.I), hole.end());
			hole.push_back(hole[0]);
			hole.push_back(round[w.J]);
			round.insert(round.begin() + ptrdiff_t(w.J) + 1, hole.begin(), hole.end());
			hole.clear();
			of[w.Hole] = SIZE_MAX;
		}
	rounds = std::move(outer);
	for (Round& r : holes)
		if (!r.empty())
			rounds.push_back(std::move(r));
}

// The same with a net: all points go into one large triangle, the arcs are made edges, and what lies between them is
// taken out, as often as they go round it. It is faster where there are many, and right too where they cross themselves
// at a point.
bool Planted(const std::vector<Arc>& arcs, std::span<const dvec2> at, std::vector<std::array<uint32_t, 3>>& out)
{
	dvec2 lo{1e300, 1e300}, hi{-1e300, -1e300};
	for (const dvec2& p : at)
	{
		lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
		hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
	}
	const double size = std::max(hi.x - lo.x, hi.y - lo.y);
	Plate plate;
	for (const dvec2& p :
		{dvec2{lo.x - size, lo.y - size}, dvec2{lo.x + 4 * size, lo.y - size}, dvec2{lo.x - size, lo.y + 4 * size}})
		plate.Add(0, p);
	plate.Begin();
	std::vector<uint32_t> place(at.size());
	for (const Arc& a : arcs)
		place[a.From] = 1;
	for (uint32_t i = 0; i < at.size(); i++)
	{
		if (!place[i])
			continue;
		place[i] = uint32_t(plate.Ids.size());
		plate.Add(i, at[i]);
		if (!plate.Inner(place[i]))
			return false;
	}
	Pairs sides(arcs.size());
	for (const Arc& a : arcs)
	{
		if (!plate.Line(place[a.From], place[a.To]))
			return false;
		++sides.Put(place[a.From], place[a.To], 0);
	}
	std::vector<int> times(plate.Parts.size(), INT_MIN); // How often the arcs go round each part.
	std::vector<size_t> list;
	for (size_t i = 0; i < plate.Parts.size(); i++)
		if (list.empty() && *std::min_element(plate.Parts[i].begin(), plate.Parts[i].end()) < 3)
		{
			list.push_back(i);
			times[i] = 0;
		}
	for (size_t n = 0; n < list.size(); n++)
		for (size_t k = 0; k < 3; k++)
		{
			const uint32_t a = plate.Parts[list[n]][k], b = plate.Parts[list[n]][(k + 1) % 3];
			size_t side = 0;
			const size_t next = plate.With(b, a, side);
			if (next == plate.Parts.size())
				continue;
			const uint32_t *in = sides.Find(a, b), *back = sides.Find(b, a);
			const int is = times[list[n]] - int(in ? *in : 0) + int(back ? *back : 0);
			if (times[next] == INT_MIN)
			{
				times[next] = is;
				list.push_back(next);
			}
			else if (times[next] != is)
				return false;
		}
	out.clear();
	for (size_t i = 0; i < times.size(); i++)
		for (int k = times[i]; k; k += k > 0 ? -1 : 1)
			out.push_back({plate.Ids[plate.Parts[i][0]], plate.Ids[plate.Parts[i][k > 0 ? 1 : 2]],
				plate.Ids[plate.Parts[i][k > 0 ? 2 : 1]]});
	return true;
}
} // namespace

void Cancel(std::vector<Arc>& arcs)
{
	std::erase_if(arcs, [](const Arc& a) { return a.From == a.To; });
	std::sort(arcs.begin(), arcs.end(),
		[](const Arc& a, const Arc& b) { return std::minmax(a.From, a.To) < std::minmax(b.From, b.To); });
	size_t n = 0;
	for (size_t i = 0, j = 0; i < arcs.size(); i = j)
	{
		const auto [a, b] = std::pair(std::min(arcs[i].From, arcs[i].To), std::max(arcs[i].From, arcs[i].To));
		int more = 0;
		for (; j < arcs.size() && std::min(arcs[j].From, arcs[j].To) == a && std::max(arcs[j].From, arcs[j].To) == b;
			j++)
			more += arcs[j].From == a ? 1 : -1;
		for (; more; more += more > 0 ? -1 : 1)
			arcs[n++] = more > 0 ? Arc{a, b} : Arc{b, a};
	}
	arcs.resize(n);
}

void Fill(std::vector<Arc> arcs, const std::function<dvec2(uint32_t)>& place, double near,
	std::vector<std::array<uint32_t, 3>>& out)
{
	Cancel(arcs);
	std::vector<uint32_t> ids;
	for (const Arc& a : arcs)
		ids.push_back(a.From);
	std::sort(ids.begin(), ids.end());
	ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
	std::vector<dvec2> at;
	for (const uint32_t p : ids)
		at.push_back(place(p));
	for (Arc& a : arcs)
		for (uint32_t* p : {&a.From, &a.To})
			*p = uint32_t(std::lower_bound(ids.begin(), ids.end(), *p) - ids.begin());
	std::vector<std::array<uint32_t, 3>> three;
	Settle(arcs, at, near, three);
	for (const auto& t : three)
		out.push_back({ids[t[0]], ids[t[1]], ids[t[2]]});
	three.clear();
	if (arcs.size() < 100 || !Planted(arcs, at, three))
	{
		std::vector<Round> rounds = RoundsOf(arcs, at);
		if (rounds.size() > 1)
			JoinHoles(rounds, at);
		double over = 0, around = 0; // How much lies one over the other.
		for (Round& r : rounds)
		{
			const double area = AreaOf(r, at);
			if (area < 0)
				std::reverse(r.begin(), r.end());
			std::vector<dvec2> flat;
			for (const uint32_t p : r)
				flat.push_back(at[p]);
			std::vector<std::array<uint32_t, 3>> some;
			Cover(flat, some, true);
			for (const auto& t : some)
			{
				three.push_back({r[t[0]], r[t[area < 0 ? 2 : 1]], r[t[area < 0 ? 1 : 2]]});
				over += std::abs(Turn(flat[t[0]], flat[t[1]], flat[t[2]])) / 2;
			}
			over -= std::abs(area);
		}
		for (const Arc& a : arcs)
			around += Apart(at[a.From], at[a.To]);
		if (over > 1e-9 * around)
			Planted(arcs, at, three);
	}
	for (const auto& t : three)
		out.push_back({ids[t[0]], ids[t[1]], ids[t[2]]});
}

} // namespace Engine::Editor::Modelling
