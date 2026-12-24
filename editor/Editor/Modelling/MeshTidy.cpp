#include "Editor/Modelling/MeshWork.h"

#include <algorithm>
#include <numeric>

namespace Engine::Editor::Modelling
{
namespace
{
constexpr double Digits = 1e-7; // Metres: what a round surface may leave its plane by and still be flat there.
double Thickness(const dvec2& a, const dvec2& b, const dvec2& c)
{ // And which way round.
	const double most = std::max({Apart(a, b), Apart(b, c), Apart(c, a)});
	return most > 0 ? Turn(a, b, c) / most : 0;
}
} // namespace

// Ears are cut off, the least thin first. One that would leave a point on its cut counts only when there is no other.
bool Cover(std::span<const dvec2> p, std::vector<std::array<uint32_t, 3>>& out, bool anyhow)
{
	const uint32_t n = uint32_t(p.size());
	if (n < 3)
		return n == 0;
	std::vector<uint32_t> prev(n), next(n);
	std::vector<double> worth(n);
	for (uint32_t i = 0; i < n; i++)
	{
		prev[i] = (i + n - 1) % n;
		next[i] = (i + 1) % n;
	}
	double near = 2e-6;
	const auto look = [&](uint32_t i)
	{
		const uint32_t h = prev[i], j = next[i];
		const dvec2 &a = p[h], &b = p[i], &c = p[j];
		worth[i] = -1;
		const double thick = Thickness(a, b, c);
		if (!(thick > near))
			return;
		const double ab = Apart(a, b), bc = Apart(b, c), ca = Apart(c, a);
		for (uint32_t k = next[j]; k != h; k = next[k])
		{
			if (p[k] == a || p[k] == b || p[k] == c)
			{ // It comes by here once more: does it go into the ear?
				const bool ofA = p[k] == a, ofB = p[k] == b;
				for (const dvec2& to : {p[prev[k]], p[next[k]]})
					if ((p[k] == c || Turn(a, b, to) > 0) && (ofA || Turn(b, c, to) > 0) && (ofB || Turn(c, a, to) > 0))
						return;
			}
			else if (Turn(a, b, p[k]) > -1e-9 * ab && Turn(b, c, p[k]) > -1e-9 * bc && Turn(c, a, p[k]) > -near * ca)
				return;
		}
		worth[i] = thick / std::max({ab, bc, ca});
	};
	for (uint32_t i = 0; i < n; i++)
		look(i);
	uint32_t at = 0;
	for (uint32_t left = n; left > 3; left--)
	{
		uint32_t best = at;
		const auto choose = [&]
		{
			for (uint32_t i = next[at]; i != at; i = next[i])
				if (worth[i] > worth[best])
					best = i;
		};
		choose();
		if (worth[best] <= 0)
		{
			near = 1e-9;
			for (uint32_t i = next[at];; i = next[i])
			{
				look(i);
				if (i == at)
					break;
			}
			if (choose(), worth[best] <= 0 && !anyhow)
				return false;
			if (worth[best] <= 0) // It crosses itself by a hair: the thickest one.
				for (uint32_t i = next[best = at]; i != at; i = next[i])
					if (Thickness(p[prev[i]], p[i], p[next[i]]) > Thickness(p[prev[best]], p[best], p[next[best]]))
						best = i;
		}
		const uint32_t h = prev[best], j = next[best];
		out.push_back({h, best, j});
		next[h] = j;
		prev[j] = h;
		at = h;
		look(h);
		look(j);
	}
	if (!anyhow && !(Thickness(p[prev[at]], p[at], p[next[at]]) > 1e-9))
		return false;
	out.push_back({prev[at], at, next[at]});
	return true;
}

Tidier::Tidier(EditMesh& mesh, double within)
	: m_Mesh(mesh),
	  m_Within(within),
	  m_Corners(mesh.Points.size(), mesh.Triangles.size() * 3),
	  m_Gone(mesh.Triangles.size())
{
	for (uint32_t t = 0; t < m_Mesh.Triangles.size(); t++)
	{
		const auto& at = m_Mesh.Triangles[t].At;
		if (at[0] == at[1] || at[1] == at[2] || at[2] == at[0])
			m_Gone[t] = 1;
		else
			for (uint32_t k = 0; k < 3; k++)
				m_Corners.Put(at[k], t * 3 + k);
	}
}
std::vector<uint32_t> Tidier::All() const
{
	std::vector<uint32_t> out(m_Mesh.Points.size());
	std::iota(out.begin(), out.end(), 0u);
	return out;
}

void Tidier::Add(const EditTriangle& t)
{
	if (t.At[0] == t.At[1] || t.At[1] == t.At[2] || t.At[2] == t.At[0])
		return;
	for (const Wing& w : WingsOf(t.At[0])) // Back to back with another one: both go.
		if (w.X == t.At[2] && w.Y == t.At[1])
			return Drop(w.Triangle);
	const uint32_t i = uint32_t(m_Mesh.Triangles.size());
	m_Mesh.Triangles.push_back(t);
	m_Gone.push_back(0);
	m_Corners.Next.resize(size_t(i) * 3 + 3, ListEnd);
	for (uint32_t k = 0; k < 3; k++)
		m_Corners.Put(t.At[k], i * 3 + k);
}
void Tidier::Drop(uint32_t t)
{
	m_Gone[t] = 1;
}

std::vector<Tidier::Wing> Tidier::WingsOf(uint32_t at) const
{
	std::vector<Wing> out;
	for (uint32_t c = m_Corners.First[at]; c != ListEnd; c = m_Corners.Next[c])
		if (!m_Gone[c / 3])
			out.push_back({c / 3, m_Mesh.Triangles[c / 3].At[(c + 1) % 3], m_Mesh.Triangles[c / 3].At[(c + 2) % 3]});
	// The corners of a triangle stand side by side: c / 3 is the triangle, and c % 3 is counted within it.
	return out;
}
uint32_t Tidier::Beyond(uint32_t t, int side) const
{
	const uint32_t a = m_Mesh.Triangles[t].At[size_t(side)], b = m_Mesh.Triangles[t].At[size_t(side + 1) % 3];
	uint32_t found = ListEnd;
	for (uint32_t c = m_Corners.First[a]; c != ListEnd; c = m_Corners.Next[c])
	{
		if (m_Gone[c / 3] || c / 3 == t)
			continue;
		const auto& at = m_Mesh.Triangles[c / 3].At;
		const size_t k = c % 3;
		if (at[(k + 1) % 3] == b)
			return ListEnd;
		if (at[(k + 2) % 3] != b)
			continue;
		if (found != ListEnd)
			return ListEnd;
		found = c / 3;
	}
	return found;
}

void Tidier::Join(uint32_t from, uint32_t to)
{
	for (const Wing& w : WingsOf(from))
	{
		if (m_Gone[w.Triangle])
			continue;
		EditTriangle t = m_Mesh.Triangles[w.Triangle];
		Drop(w.Triangle);
		std::replace(t.At.begin(), t.At.end(), from, to);
		Add(t);
	}
}
void Tidier::Split(uint32_t a, uint32_t b, uint32_t at)
{
	const dvec3 way = m_Mesh.Points[b] - m_Mesh.Points[a];
	const double f = std::clamp(glm::dot(m_Mesh.Points[at] - m_Mesh.Points[a], way) / glm::dot(way, way), 0., 1.);
	for (const Wing& w : WingsOf(a))
	{
		if ((w.X != b && w.Y != b) || m_Gone[w.Triangle])
			continue;
		const EditTriangle t = m_Mesh.Triangles[w.Triangle];
		const size_t i = size_t(std::find(t.At.begin(), t.At.end(), a) - t.At.begin()),
					 j = size_t(std::find(t.At.begin(), t.At.end(), b) - t.At.begin());
		const vec2 uv{float(t.Uv[i].x + (t.Uv[j].x - t.Uv[i].x) * f), float(t.Uv[i].y + (t.Uv[j].y - t.Uv[i].y) * f)};
		Drop(w.Triangle);
		for (const size_t k : {i, j})
		{
			EditTriangle half = t;
			half.At[k] = at;
			half.Uv[k] = uv;
			Add(half);
		}
	}
}

void Tidier::Weld()
{
	// Points hang in cells that are far larger than what is put together, so that most have to look into their own
	// only.
	const double cell = m_Within * 64;
	const uint32_t n = uint32_t(m_Mesh.Points.size());
	Pairs cells(n);
	Lists in(0, n);
	const auto cellOf = [&](int64_t x, int64_t y, int64_t z)
	{
		const uint64_t h =
			(uint64_t(x) * 0x9e3779b97f4a7c15ull ^ uint64_t(y) * 0xc2b2ae3d27d4eb4full) * 0x165667b19e3779f9ull ^
			uint64_t(z) * 0x27d4eb2f165667c5ull;
		return std::array{uint32_t(h >> 32) & 0x7fffffffu, uint32_t(h)};
	};
	for (uint32_t i = 0; i < n; i++)
	{
		const dvec3& p = m_Mesh.Points[i];
		std::array<int64_t, 3> lo, hi;
		for (int k = 0; k < 3; k++)
		{
			lo[size_t(k)] = int64_t(std::floor((p[k] - m_Within) / cell));
			hi[size_t(k)] = int64_t(std::floor((p[k] + m_Within) / cell));
		}
		uint32_t same = ListEnd;
		for (int64_t x = lo[0]; x <= hi[0]; x++)
			for (int64_t y = lo[1]; y <= hi[1]; y++)
				for (int64_t z = lo[2]; z <= hi[2]; z++)
				{
					const auto key = cellOf(x, y, z);
					if (const uint32_t* list = cells.Find(key[0], key[1]))
						for (uint32_t j = in.First[*list]; j != ListEnd; j = in.Next[j])
							if (j < same && glm::length(m_Mesh.Points[j] - p) <= m_Within)
								same = j;
				}
		if (same != ListEnd)
		{
			Join(i, same);
			continue;
		}
		const auto key =
			cellOf(int64_t(std::floor(p.x / cell)), int64_t(std::floor(p.y / cell)), int64_t(std::floor(p.z / cell)));
		const uint32_t list = cells.Put(key[0], key[1], uint32_t(in.First.size()));
		if (list == in.First.size())
			in.First.push_back(ListEnd);
		in.Put(list, i);
	}
}

void Tidier::Close()
{
	struct Edge
	{
		uint32_t A, B;
	};
	std::vector<Edge> edges, open;
	std::vector<int> sides;
	Pairs known(m_Mesh.Triangles.size() * 2);
	for (size_t i = 0; i < m_Mesh.Triangles.size(); i++)
	{
		if (m_Gone[i])
			continue;
		const auto& at = m_Mesh.Triangles[i].At;
		for (size_t k = 0; k < 3; k++)
		{
			const uint32_t a = at[k], b = at[(k + 1) % 3],
						   e = known.Put(std::min(a, b), std::max(a, b), uint32_t(edges.size()));
			if (e == edges.size())
			{
				edges.push_back({std::min(a, b), std::max(a, b)});
				sides.push_back(0);
			}
			sides[e] += a < b ? 1 : -1;
		}
	}
	std::vector<uint32_t> ends;
	for (size_t i = 0; i < edges.size(); i++)
		if (sides[i])
		{
			open.push_back(edges[i]);
			ends.push_back(edges[i].A);
			ends.push_back(edges[i].B);
		}
	const auto& points = m_Mesh.Points;
	std::sort(ends.begin(), ends.end(),
		[&](uint32_t a, uint32_t b) { return points[a].x != points[b].x ? points[a].x < points[b].x : a < b; });
	ends.erase(std::unique(ends.begin(), ends.end()), ends.end());
	for (const Edge& e : open)
	{
		const dvec3 a = points[e.A], way = points[e.B] - a;
		const double far = glm::length(way), low = std::min(a.x, points[e.B].x) - m_Within,
					 high = std::max(a.x, points[e.B].x) + m_Within;
		std::vector<std::pair<double, uint32_t>> on;
		for (auto i =
				 std::lower_bound(ends.begin(), ends.end(), low, [&](uint32_t p, double x) { return points[p].x < x; });
			i != ends.end() && points[*i].x <= high; ++i)
		{
			const double f = glm::dot(points[*i] - a, way) / far;
			if (*i != e.A && *i != e.B && f > 0 && f < far && glm::length(a + way * (f / far) - points[*i]) <= m_Within)
				on.push_back({f, *i});
		}
		std::sort(on.begin(), on.end());
		uint32_t from = e.A;
		for (const auto& [f, p] : on)
		{
			Split(from, e.B, p);
			from = p;
		}
	}
}

void Tidier::Clean(std::span<const uint32_t> at)
{
	std::vector<uint32_t> list, left;
	for (const uint32_t p : at)
		for (const Wing& w : WingsOf(p))
			list.push_back(w.Triangle);
	std::sort(list.begin(), list.end());
	list.erase(std::unique(list.begin(), list.end()), list.end());
	for (const uint32_t t : list)
	{ // Two back to back: a skin with nothing in it.
		const auto& c = m_Mesh.Triangles[t].At;
		for (uint32_t w = m_Gone[t] ? ListEnd : m_Corners.First[c[0]]; w != ListEnd; w = m_Corners.Next[w])
			if (const auto& o = m_Mesh.Triangles[w / 3].At;
				!m_Gone[w / 3] && o[(w + 1) % 3] == c[2] && o[(w + 2) % 3] == c[1])
			{
				Drop(t);
				Drop(w / 3);
				break;
			}
	}
	size_t most = list.size() * 4 + 256, fresh = m_Mesh.Triangles.size();
	// A thin triangle goes by giving its middle corner to those beyond its longest edge, if that leaves nothing
	// thinner. Those where it does so wait until the others are done. Then two that lie back to back on the longest
	// edge of both do it all the same (what edges there are gets shorter each time, so it ends), and of the rest the
	// shortest edge goes.
	for (int late = 0; !list.empty() && most; list.swap(left), left.clear())
	{
		bool some = false;
		for (size_t i = 0; i < list.size() && most; i++)
		{
			const uint32_t t = list[i];
			if (m_Gone[t])
				continue;
			const auto corner = m_Mesh.Triangles[t].At;
			std::array<double, 3> far;
			for (size_t k = 0; k < 3; k++)
				far[k] = glm::length(m_Mesh.Points[corner[(k + 1) % 3]] - m_Mesh.Points[corner[k]]);
			const size_t shortest = size_t(std::min_element(far.begin(), far.end()) - far.begin()),
						 longest = size_t(std::max_element(far.begin(), far.end()) - far.begin());
			const uint32_t a = corner[shortest], b = corner[(shortest + 1) % 3], from = corner[longest],
						   to = corner[(longest + 1) % 3], mid = corner[(longest + 2) % 3];
			const double thick = ThicknessOf(t);
			if (far[shortest] <= m_Within * (late && thick <= m_Within ? 10 : 1))
				Join(std::max(a, b), std::min(a, b));
			else if (thick > m_Within)
				continue;
			else
			{
				const double least = Halves(from, to, mid, t);
				const uint32_t other = Beyond(t, int(longest));
				bool back = false;
				uint32_t aside = ListEnd, z = 0;
				if (other != ListEnd)
				{
					const auto& o = m_Mesh.Triangles[other].At;
					z = *std::find_if(o.begin(), o.end(), [&](uint32_t p) { return p != from && p != to; });
					back = ThicknessOf(other) <= m_Within &&
						   std::max(glm::length(m_Mesh.Points[z] - m_Mesh.Points[from]),
							   glm::length(m_Mesh.Points[z] - m_Mesh.Points[to])) < far[longest];
					for (const uint32_t end : {from, to}) // Or it lies on another edge of the one beyond: if that goes.
														  // By it, a piece falls together with this one.
						if (const dvec3 way = m_Mesh.Points[z] - m_Mesh.Points[end],
							by = m_Mesh.Points[mid] - m_Mesh.Points[end];
							ThicknessOf(end, mid, z) <= thick && glm::dot(by, way) > 0 &&
							glm::dot(by, by) < glm::dot(way, way) &&
							std::min(ThicknessOf(mid, z, from + to - end), Halves(end, z, mid, other)) > thick)
							aside = end;
				}
				if (least <= thick && aside != ListEnd)
					Split(aside, z, mid);
				else if (least <= thick && !(late && back))
				{
					left.push_back(t);
					continue;
				}
				else
					Split(from, to, mid);
			}
			for (some = true, --most; fresh < m_Mesh.Triangles.size(); fresh++)
				list.push_back(uint32_t(fresh));
		}
		late = some ? 0 : late + 1;
		if (late == 3)
			break;
	}
}

double Tidier::ThicknessOf(uint32_t p, uint32_t q, uint32_t r) const
{ // The height over the longest edge.
	const dvec3 a = m_Mesh.Points[q] - m_Mesh.Points[p], b = m_Mesh.Points[r] - m_Mesh.Points[q],
				c = m_Mesh.Points[p] - m_Mesh.Points[r];
	return glm::length(glm::cross(a, b)) / std::sqrt(std::max({glm::dot(a, a), glm::dot(b, b), glm::dot(c, c)}));
}
double Tidier::Halves(uint32_t a, uint32_t b, uint32_t mid, uint32_t but) const
{
	double least = 1e300;
	for (const Wing& w : WingsOf(a))
		if (const uint32_t z = w.X == b ? w.Y : w.X; w.Triangle != but && (w.X == b || w.Y == b))
			least = std::min({least, ThicknessOf(a, mid, z), ThicknessOf(mid, b, z)});
	return least;
}
bool Tidier::Alike(uint32_t a, uint32_t b) const
{
	const EditTriangle *s = &m_Mesh.Triangles[a], *t = &m_Mesh.Triangles[b];
	if (s->Group != t->Group || s->Smooth != t->Smooth || s->Material != t->Material)
		return false;
	if (ThicknessOf(a) < ThicknessOf(b))
		std::swap(s, t); // The thicker one says where the plane is, and the mapping.
	const dvec3 n = CrossOf(m_Mesh, *s), m = CrossOf(m_Mesh, *t), &p = m_Mesh.Points[s->At[0]];
	if (!(glm::dot(n, m) > 0) || (s->Smooth && glm::length(glm::cross(n, m)) > 1e-4 * glm::length(n) * glm::length(m)))
		return false;
	// Dvec2 is what is so thin a body, its four corners taken together: a fold at a short edge may only be rounding.
	const uint32_t* const fourth = std::find_if(t->At.data(), t->At.data() + 3,
		[&](uint32_t i) { return std::find(s->At.begin(), s->At.end(), i) == s->At.end(); });
	if (fourth == t->At.data() + 3)
		return false;
	const dvec3 &q = m_Mesh.Points[*fourth], &p1 = m_Mesh.Points[s->At[1]], &p2 = m_Mesh.Points[s->At[2]];
	const double most = std::max({glm::length(n), glm::length(m), glm::length(glm::cross(p1 - p, q - p2)),
		glm::length(glm::cross(p2 - p1, q - p)), glm::length(glm::cross(p - p2, q - p1))});
	if (std::abs(glm::dot(n, q - p)) > (s->Smooth ? Digits : m_Within) * most)
		return false;
	const int axis = Steepest(n);
	const dvec2 c[3] = {Onto(p, axis, n[axis] > 0), Onto(m_Mesh.Points[s->At[1]], axis, n[axis] > 0),
		Onto(m_Mesh.Points[s->At[2]], axis, n[axis] > 0)};
	const double whole = Turn(c[0], c[1], c[2]);
	double dense = 0; // Pictures to a metre: a corner may be `within` beside its place in the picture too.
	for (size_t k = 0; k < 3; k++)
		dense = std::max(
			dense, std::hypot(double(s->Uv[(k + 1) % 3].x) - s->Uv[k].x, double(s->Uv[(k + 1) % 3].y) - s->Uv[k].y) /
					   glm::length(m_Mesh.Points[s->At[(k + 1) % 3]] - m_Mesh.Points[s->At[k]]));
	for (size_t k = 0; k < 3; k++)
	{
		const dvec2 o = Onto(m_Mesh.Points[t->At[k]], axis, n[axis] > 0);
		const double part[3] = {Turn(c[1], c[2], o) / whole, Turn(c[2], c[0], o) / whole, Turn(c[0], c[1], o) / whole};
		double u = 0, v = 0, sum = 0;
		for (size_t i = 0; i < 3; i++)
		{
			u += part[i] * s->Uv[i].x;
			v += part[i] * s->Uv[i].y;
			sum += std::abs(part[i]) * (4e-7 * (std::abs(s->Uv[i].x) + std::abs(s->Uv[i].y)) + dense * m_Within);
		}
		if (std::max(std::abs(u - t->Uv[k].x), std::abs(v - t->Uv[k].y)) > 1e-3 + sum)
			return false;
	}
	return true;
}

bool Tidier::Needless(uint32_t at)
{
	const std::vector<Wing> wings = WingsOf(at);
	const uint32_t n = uint32_t(wings.size());
	if (n < 2)
		return false;
	// Which triangle follows across each edge that only parts one flat face; what else goes out from here is a border.
	std::vector<uint32_t> byX(n), next(n, ListEnd), before(n, ListEnd);
	std::iota(byX.begin(), byX.end(), 0u);
	std::sort(byX.begin(), byX.end(), [&](uint32_t a, uint32_t b) { return wings[a].X < wings[b].X; });
	std::vector<uint32_t> byY = byX;
	std::sort(byY.begin(), byY.end(), [&](uint32_t a, uint32_t b) { return wings[a].Y < wings[b].Y; });
	std::array<uint32_t, 2> ends{};
	size_t borders = 0;
	for (size_t i = 0, j = 0; i < n || j < n;)
	{
		const uint32_t p = std::min(i < n ? wings[byX[i]].X : ~0u, j < n ? wings[byY[j]].Y : ~0u);
		const size_t x = i, y = j;
		while (i < n && wings[byX[i]].X == p)
			++i;
		while (j < n && wings[byY[j]].Y == p)
			++j;
		if (i - x == 1 && j - y == 1 && Alike(wings[byX[x]].Triangle, wings[byY[y]].Triangle))
		{
			next[byY[y]] = byX[x];
			before[byX[x]] = byY[y];
		}
		else if (borders == 2)
			return false;
		else
			ends[borders++] = p;
	}
	if (borders == 1)
		return false;
	const dvec3 here = m_Mesh.Points[at];
	if (borders == 2)
	{
		const dvec3 a = here - m_Mesh.Points[ends[0]], b = m_Mesh.Points[ends[1]] - here;
		if (!(glm::dot(a, b) > 0))
			return false;
		if (glm::length(glm::cross(a, b)) > m_Within * glm::length(a + b))
			return false;
	}
	std::vector<EditTriangle> made;
	std::vector<uint8_t> done(n);
	for (const bool rings : {false, true})
		for (uint32_t start = 0; start < n; start++)
		{
			if (done[start] || (!rings && before[start] != ListEnd))
				continue;
			std::vector<uint32_t> points;
			std::vector<vec2> uvs;
			const auto corner = [&](const Wing& w, uint32_t p)
			{
				const EditTriangle& t = m_Mesh.Triangles[w.Triangle];
				points.push_back(p);
				uvs.push_back(t.Uv[size_t(std::find(t.At.begin(), t.At.end(), p) - t.At.begin())]);
			};
			uint32_t thickest = start, i = start;
			double most = 0;
			dvec3 n0{0.0}, middle{0.0};
			if (!rings)
				corner(wings[start], wings[start].X);
			do
			{
				done[i] = 1;
				corner(wings[i], wings[i].Y);
				n0 = n0 + CrossOf(m_Mesh, m_Mesh.Triangles[wings[i].Triangle]);
				if (const double thick = ThicknessOf(wings[i].Triangle); thick > most)
				{
					most = thick;
					thickest = i;
				}
				i = next[i];
			} while (i != ListEnd && i != start);
			if (!rings && (points.front() == points.back()))
				return false;
			const EditTriangle& by = m_Mesh.Triangles[wings[thickest].Triangle];
			const int axis = Steepest(n0);
			std::vector<dvec2> round;
			for (const uint32_t p : points)
				middle = middle + m_Mesh.Points[p] * (1. / double(points.size()));
			for (const uint32_t p : points)
			{
				if (std::abs(glm::dot(n0, m_Mesh.Points[p] - middle)) >
					(by.Smooth ? Digits : m_Within) * 2 * glm::length(n0))
					return false;
				round.push_back(Onto(m_Mesh.Points[p], axis, n0[axis] > 0));
			}
			if (points.size() < 3)
				continue; // It was as thin as the line.
			std::vector<std::array<uint32_t, 3>> three;
			if (!Modelling::Cover(round, three))
				return false;
			double was = 0, is = 0, far = 0;
			const dvec2 hub = Onto(here, axis, n0[axis] > 0);
			for (size_t k = rings ? 0 : 1; k < round.size(); k++)
				was += Turn(hub, round[(k + round.size() - 1) % round.size()], round[k]);
			for (const dvec2& p : round)
				far += Apart(p, hub);
			for (const auto& t : three)
				is += Turn(round[t[0]], round[t[1]], round[t[2]]);
			if (std::abs(is - was) > 1e-6 * was + 4 * m_Within * far)
				return false; // It did not lie round the point.
			EditTriangle t = by;
			for (const auto& c : three)
			{
				for (size_t k = 0; k < 3; k++)
				{
					t.At[k] = points[c[k]];
					t.Uv[k] = uvs[c[k]];
				}
				made.push_back(t);
			}
		}
	for (const Wing& w : wings)
		Drop(w.Triangle);
	for (const EditTriangle& t : made)
		Add(t);
	return true;
}

void Tidier::Cover(std::span<const uint32_t> at, size_t from)
{
	for (const uint32_t p : at)
		Needless(p);
	TurnEdges(from);
	Fatten(from);
}

// What is still thinner than a micrometre goes, or its longest edge is turned. A short edge seen from far away stays a
// sliver whichever way the corners there are are joined: it gets a new corner close by, on the edge across from it.
void Tidier::Fatten(size_t from)
{
	constexpr double Sliver = 1e-6;
	size_t most = 256;
	for (size_t i = from; i < m_Mesh.Triangles.size() && most; i++)
	{
		const uint32_t t = uint32_t(i);
		if (m_Gone[i] || ThicknessOf(t) >= Sliver)
			continue;
		const auto at = m_Mesh.Triangles[i].At;
		std::array<double, 3> far;
		for (size_t k = 0; k < 3; k++)
			far[k] = glm::length(m_Mesh.Points[at[(k + 1) % 3]] - m_Mesh.Points[at[k]]);
		const size_t shortest = size_t(std::min_element(far.begin(), far.end()) - far.begin()),
					 longest = size_t(std::max_element(far.begin(), far.end()) - far.begin());
		most--;
		if (Halves(at[longest], at[(longest + 1) % 3], at[(longest + 2) % 3], t) >= Sliver)
		{
			Split(at[longest], at[(longest + 1) % 3], at[(longest + 2) % 3]);
			continue;
		}
		const uint32_t c = at[(shortest + 2) % 3]; // The far corner.
		for (const size_t k : {longest, (longest + (shortest == (longest + 1) % 3 ? 2 : 1)) % 3})
		{
			const uint32_t other = Beyond(t, int(k)), near = at[k] == c ? at[(k + 1) % 3] : at[k];
			if (other == ListEnd || !Alike(t, other))
				continue;
			if (TurnEdge(t, k, other, Sliver))
				break;
			const auto& o = m_Mesh.Triangles[other].At;
			const uint32_t d = *std::find_if(o.begin(), o.end(), [&](uint32_t p) { return p != c && p != near; }),
						   fresh = uint32_t(m_Mesh.Points.size());
			const dvec3 &a = m_Mesh.Points[at[shortest]], &b = m_Mesh.Points[at[(shortest + 1) % 3]],
						way = m_Mesh.Points[d] - m_Mesh.Points[c];
			const double part = glm::dot((a + b) * 0.5 - m_Mesh.Points[c], way) / glm::dot(way, way);
			if (!(part > 0 && part < 1))
				continue;
			m_Mesh.Points.push_back(m_Mesh.Points[c] + way * part);
			m_Corners.First.push_back(ListEnd);
			if (std::min({Halves(c, d, fresh, t), ThicknessOf(at[shortest], at[(shortest + 1) % 3], fresh),
					ThicknessOf(at[shortest] + at[(shortest + 1) % 3] - near, fresh, c)}) < Sliver)
				continue;
			Split(c, d, fresh);
			if (const uint32_t half = Beyond(t, int(k)); half != ListEnd)
				TurnEdge(t, k, half, 0);
			break;
		}
	}
}

// Two triangles of one flat face take the other diagonal of their four corners, when that makes them less thin.
void Tidier::TurnEdges(size_t from)
{
	size_t most = (m_Mesh.Triangles.size() - from) * 8 + 64;
	for (size_t i = from; i < m_Mesh.Triangles.size() && most; i++)
		for (size_t k = 0; k < 3 && !m_Gone[i]; k++)
		{
			const uint32_t other = Beyond(uint32_t(i), int(k));
			if (other == ListEnd)
				continue;
			const EditTriangle s = m_Mesh.Triangles[i], t = m_Mesh.Triangles[other];
			const size_t j = size_t(std::find(t.At.begin(), t.At.end(), s.At[k]) - t.At.begin());
			const uint32_t a = s.At[k], b = s.At[(k + 1) % 3], c = s.At[(k + 2) % 3], d = t.At[(j + 1) % 3];
			const auto slope = [&](uint32_t p) { // The cotangent of the angle opposite the edge.
                const dvec3 x = m_Mesh.Points[a] - m_Mesh.Points[p], y = m_Mesh.Points[b] - m_Mesh.Points[p];
                return glm::dot(x, y) / std::max(glm::length(glm::cross(x, y)), 1e-300);
            };
			if (c == d || !(slope(c) + slope(d) < -1e-6) || !Alike(uint32_t(i), other))
				continue;
			if (TurnEdge(uint32_t(i), k, other, 1e-9))
				--most;
		}
}
bool Tidier::TurnEdge(uint32_t t, size_t k, uint32_t other, double thin)
{
	const EditTriangle s = m_Mesh.Triangles[t], o = m_Mesh.Triangles[other];
	const size_t j =
		size_t(std::find(o.At.begin(), o.At.end(), s.At[k]) - o.At.begin()); // Its next corner is the one across.
	const uint32_t c = s.At[(k + 2) % 3], d = o.At[(j + 1) % 3];
	EditTriangle one = s, two = s;
	one.At = {s.At[k], d, c};
	one.Uv = {s.Uv[k], o.Uv[(j + 1) % 3], s.Uv[(k + 2) % 3]};
	two.At = {d, s.At[(k + 1) % 3], c};
	two.Uv = {o.Uv[(j + 1) % 3], s.Uv[(k + 1) % 3], s.Uv[(k + 2) % 3]};
	const dvec3 n = Direction(CrossOf(m_Mesh, s) + CrossOf(m_Mesh, o));
	for (const EditTriangle* half : {&one, &two})
	{
		const dvec3 by = CrossOf(m_Mesh, *half);
		double far = 0;
		for (size_t i = 0; i < 3; i++)
			far = std::max(far, glm::length(m_Mesh.Points[half->At[(i + 1) % 3]] - m_Mesh.Points[half->At[i]]));
		if (!(glm::dot(n, by) > thin * far))
			return false;
	}
	const auto wings = WingsOf(c);
	if (std::any_of(wings.begin(), wings.end(), [&](const Wing& w) { return w.X == d || w.Y == d; }))
		return false;
	Drop(t);
	Drop(other);
	Add(one);
	Add(two);
	return true;
}

void Tidier::Finish()
{
	size_t n = 0;
	for (size_t i = 0; i < m_Mesh.Triangles.size(); i++)
		if (!m_Gone[i])
			m_Mesh.Triangles[n++] = m_Mesh.Triangles[i];
	m_Mesh.Triangles.resize(n);
	std::vector<uint32_t> to(m_Mesh.Points.size(), ListEnd);
	for (const EditTriangle& t : m_Mesh.Triangles)
		for (const uint32_t p : t.At)
			to[p] = 0;
	n = 0;
	for (size_t i = 0; i < to.size(); i++)
		if (to[i] != ListEnd)
		{
			m_Mesh.Points[n] = m_Mesh.Points[i];
			to[i] = uint32_t(n++);
		}
	m_Mesh.Points.resize(n);
	for (EditTriangle& t : m_Mesh.Triangles)
		for (uint32_t& p : t.At)
			p = to[p];
}

void Tidy(EditMesh& mesh, double within)
{
	std::erase_if(mesh.Triangles,
		[&](const EditTriangle& t)
		{
			return std::any_of(t.At.begin(), t.At.end(), [&](uint32_t p)
				{ return p >= mesh.Points.size() || !std::isfinite(glm::dot(mesh.Points[p], mesh.Points[p])); });
		});
	for (dvec3& p : mesh.Points)
		if (!std::isfinite(glm::dot(p, p)))
			p = {};
	Tidier t(mesh, std::max(within, 1e-9));
	t.Weld();
	t.Close();
	const auto points = t.All();
	t.Clean(points);
	t.Cover(points, mesh.Triangles.size());
	t.Finish();
}

} // namespace Engine::Editor::Modelling
