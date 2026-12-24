#include "Editor/Modelling/MeshWork.h"

#include <algorithm>
#include <format>

namespace Engine::Editor::Modelling
{

void Extent::Add(const dvec3& p)
{
	Min = {std::min(Min.x, p.x), std::min(Min.y, p.y), std::min(Min.z, p.z)};
	Max = {std::max(Max.x, p.x), std::max(Max.y, p.y), std::max(Max.z, p.z)};
}

Pairs::Pairs(size_t about)
{
	size_t n = 32;
	while (n < about * 2)
		n *= 2;
	m_Slots.assign(n, {~0ull, 0});
}
uint32_t* Pairs::Find(uint32_t a, uint32_t b)
{
	const uint64_t key = uint64_t(a) << 32 | b;
	for (size_t i = size_t(key * 0x9e3779b97f4a7c15ull >> 20);; i++)
	{
		Slot& s = m_Slots[i & (m_Slots.size() - 1)];
		if (s.Key == key)
			return &s.Value;
		if (s.Key == ~0ull)
			return nullptr;
	}
}
uint32_t& Pairs::Put(uint32_t a, uint32_t b, uint32_t fresh)
{
	if (m_Count * 2 >= m_Slots.size())
	{
		std::vector<Slot> old(m_Slots.size() * 2, Slot{~0ull, 0});
		old.swap(m_Slots);
		m_Count = 0;
		for (const Slot& s : old)
			if (s.Key != ~0ull)
				Put(uint32_t(s.Key >> 32), uint32_t(s.Key), s.Value);
	}
	const uint64_t key = uint64_t(a) << 32 | b;
	size_t i = size_t(key * 0x9e3779b97f4a7c15ull >> 20);
	while (m_Slots[i & (m_Slots.size() - 1)].Key != key && m_Slots[i & (m_Slots.size() - 1)].Key != ~0ull)
		++i;
	Slot& s = m_Slots[i & (m_Slots.size() - 1)];
	if (s.Key == ~0ull)
	{
		s = {key, fresh};
		++m_Count;
	}
	return s.Value;
}

// --- what a mesh is ---
dvec3 NormalOf(const EditMesh& m, const EditTriangle& t)
{
	return Direction(CrossOf(m, t));
}
double VolumeOf(const EditMesh& m)
{
	if (m.Points.empty())
		return 0;
	const dvec3 from = m.Points[0]; // Far from the origin the parts would be far larger than their sum.
	double v = 0;
	for (const EditTriangle& t : m.Triangles)
		v += glm::dot(m.Points[t.At[0]] - from, glm::cross(m.Points[t.At[1]] - from, m.Points[t.At[2]] - from));
	return v / 6;
}
double AreaOf(const EditMesh& m)
{
	double a = 0;
	for (const EditTriangle& t : m.Triangles)
		a += glm::length(CrossOf(m, t));
	return a / 2;
}
Extent BoxOf(const EditMesh& m)
{
	Extent b;
	for (const dvec3& p : m.Points)
		b.Add(p);
	return b;
}

bool IsClosed(const EditMesh& m)
{
	// Every edge has a number of its own by chance, counted up on the one side and down on the other: only pairs come
	// to nothing.
	uint64_t sum = 0;
	for (const EditTriangle& t : m.Triangles)
		for (size_t k = 0; k < 3; k++)
		{
			const uint32_t a = t.At[k], b = t.At[(k + 1) % 3];
			uint64_t x = uint64_t(std::min(a, b)) << 32 | std::max(a, b);
			x = (x ^ x >> 30) * 0xbf58476d1ce4e5b9ull + 0x9e3779b97f4a7c15ull;
			x = (x ^ x >> 27) * 0x94d049bb133111ebull;
			x ^= x >> 31;
			sum += a < b ? x : a > b ? 0 - x : 0;
		}
	return sum == 0;
}

std::string WhatIsWrong(const EditMesh& m)
{
	for (size_t i = 0; i < m.Points.size(); i++)
		if (const dvec3& p = m.Points[i]; !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
			return std::format("Point {} is not a number.", i);
	std::vector<std::array<uint32_t, 3>> seen;
	seen.reserve(m.Triangles.size());
	for (size_t i = 0; i < m.Triangles.size(); i++)
	{
		const EditTriangle& t = m.Triangles[i];
		for (const uint32_t p : t.At)
			if (p >= m.Points.size())
				return std::format("EditTriangle {} has a point that is not there.", i);
		for (const auto& uv : t.Uv)
			if (!std::isfinite(uv.x) || !std::isfinite(uv.y))
				return std::format("EditTriangle {} has a UV that is not a number.", i);
		double longest = 0;
		for (size_t k = 0; k < 3; k++)
			longest = std::max(longest, glm::length(m.Points[t.At[(k + 1) % 3]] - m.Points[t.At[k]]));
		if (!(glm::length(CrossOf(m, t)) > longest * 1e-9))
			return std::format("EditTriangle {} has no area.", i);
		std::array<uint32_t, 3> at = t.At;
		std::rotate(at.begin(), std::min_element(at.begin(), at.end()), at.end());
		seen.push_back(at);
	}
	std::sort(seen.begin(), seen.end());
	if (std::adjacent_find(seen.begin(), seen.end()) != seen.end())
		return "The same triangle is there twice.";
	return {};
}

std::vector<std::array<uint32_t, 2>> Borders(const EditMesh& m)
{
	struct Edge
	{
		uint32_t A, B, Group;
	};
	std::vector<Edge> edges;
	edges.reserve(m.Triangles.size() * 3);
	for (const EditTriangle& t : m.Triangles)
		for (size_t k = 0; k < 3; k++)
			edges.push_back({std::min(t.At[k], t.At[(k + 1) % 3]), std::max(t.At[k], t.At[(k + 1) % 3]), t.Group});
	std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b)
		{ return a.A != b.A   ? a.A < b.A
				 : a.B != b.B ? a.B < b.B
							  : a.Group < b.Group; });
	std::vector<std::array<uint32_t, 2>> out;
	for (size_t i = 0, j = 0; i < edges.size(); i = j)
	{
		while (j < edges.size() && edges[j].A == edges[i].A && edges[j].B == edges[i].B)
			++j;
		if (j - i != 2 || edges[i].Group != edges[i + 1].Group)
			out.push_back({edges[i].A, edges[i].B});
	}
	return out;
}

std::optional<MeshHit> FindHit(const EditMesh& m, const dvec3& from, const dvec3& way, bool cull)
{
	std::optional<MeshHit> best;
	const dvec3* const points = m.Points.data();
	for (uint32_t i = 0; i < m.Triangles.size(); i++)
	{
		const auto& at = m.Triangles[i].At;
		const dvec3 a = points[at[0]], ab = points[at[1]] - a, ac = points[at[2]] - a, h = glm::cross(way, ac);
		const double d = glm::dot(ab, h); // > 0: seen from outside.
		if (cull ? !(d > 0) : d == 0)
			continue;
		const dvec3 s = from - a;
		const double u = glm::dot(s, h) / d, most = 1 + 1e-9;
		if (u < -1e-9 || u > most)
			continue;
		const dvec3 q = glm::cross(s, ab);
		const double v = glm::dot(way, q) / d, f = glm::dot(ac, q) / d;
		if (v < -1e-9 || u + v > most || f <= 0 || (best && f >= best->Distance))
			continue;
		best = MeshHit{f, i, {}, {}};
	}
	if (best)
	{
		best->At = from + way * best->Distance;
		best->Normal = NormalOf(m, m.Triangles[best->Triangle]);
	}
	return best;
}

// --- changing one ---
void Move(EditMesh& m, const dmat4& by)
{
	for (dvec3& p : m.Points)
		p = dvec3(by * glm::dvec4(p, 1));
	if (glm::determinant(glm::dmat3(by)) < 0)
		Flip(m);
}
void Move(EditMesh& m, const dvec3& by)
{
	for (dvec3& p : m.Points)
		p = p + by;
}
void Flip(EditMesh& m)
{
	for (EditTriangle& t : m.Triangles)
	{
		std::swap(t.At[1], t.At[2]);
		std::swap(t.Uv[1], t.Uv[2]);
	}
}
void Append(EditMesh& to, const EditMesh& from)
{
	const uint32_t points = uint32_t(to.Points.size()), group = to.FreeGroup(), smooth = to.FreeSmooth() - 1;
	const std::vector<EditTriangle> more = from.Triangles; // It may be the same mesh.
	to.Points.insert(to.Points.end(), from.Points.begin(), from.Points.end());
	for (EditTriangle t : more)
	{
		for (uint32_t& i : t.At)
			i += points;
		t.Group += group;
		t.Smooth += t.Smooth ? smooth : 0;
		to.Triangles.push_back(t);
	}
}

vec2 BoxUv(const dvec3& p, const dvec3& n, double metres)
{
	// At 45 degrees it is a floor rather than a wall, whatever the last digit says.
	const double x = std::abs(n.x), y = std::abs(n.y) + 1e-6, z = std::abs(n.z);
	const dvec2 at = y >= x && y >= z ? dvec2{n.y > 0 ? p.x : -p.x, p.z}
					 : x + 1e-6 >= z  ? dvec2{n.x > 0 ? -p.z : p.z, -p.y}
									  : dvec2{n.z > 0 ? p.x : -p.x, -p.y};
	return vec2(at / metres);
}
void MapUv(EditMesh& m, double metres, std::span<const uint32_t> groups)
{
	for (EditTriangle& t : m.Triangles)
	{
		if (!groups.empty() && std::find(groups.begin(), groups.end(), t.Group) == groups.end())
			continue;
		const dvec3 n = NormalOf(m, t);
		for (size_t k = 0; k < 3; k++)
			t.Uv[k] = BoxUv(m.Points[t.At[k]], n, metres);
	}
}

// --- lines ---
size_t PiecesOf(const Spline& s)
{
	return s.Knots.size() < 2 ? 0 : s.Knots.size() - !s.IsClosed;
}
dvec3 Along(const Spline& s, double t)
{
	if (s.Knots.empty())
		return {};
	if (s.Knots.size() < 2)
		return s.Knots[0].At;
	const size_t i = std::min(size_t(std::max(t, 0.)), PiecesOf(s) - 1);
	const SplineKnot &a = s.Knots[i], &b = s.Knots[(i + 1) % s.Knots.size()];
	const double u = std::clamp(t - double(i), 0., 1.), v = 1 - u;
	return a.At * (v * v * v) + (a.At + a.Out) * (3 * v * v * u) + (b.At + b.In) * (3 * v * u * u) + b.At * (u * u * u);
}

namespace
{
void Bend(
	std::vector<dvec3>& out, const dvec3& a, const dvec3& b, const dvec3& c, const dvec3& d, double within, int depth)
{
	// A cubic leaves its chord by no more than three quarters of what its handles do.
	const auto off = [&, way = d - a](const dvec3& p)
	{
		return glm::length(
			p - a - way * std::clamp(glm::dot(p - a, way) / std::max(glm::dot(way, way), 1e-300), 0., 1.));
	};
	if (depth == 0 || std::max(off(b), off(c)) * 0.75 <= within)
		return out.push_back(d);
	const dvec3 ab = (a + b) * 0.5, bc = (b + c) * 0.5, cd = (c + d) * 0.5, abc = (ab + bc) * 0.5,
				bcd = (bc + cd) * 0.5, mid = (abc + bcd) * 0.5;
	Bend(out, a, ab, abc, mid, within, depth - 1);
	Bend(out, mid, bcd, cd, d, within, depth - 1);
}
} // namespace
std::vector<dvec3> LineOf(const Spline& s, double within)
{
	std::vector<dvec3> out;
	if (!s.Knots.empty())
		out.push_back(s.Knots[0].At);
	for (size_t i = 0; i < PiecesOf(s); i++)
	{
		const SplineKnot &a = s.Knots[i], &b = s.Knots[(i + 1) % s.Knots.size()];
		Bend(out, a.At, a.At + a.Out, b.At + b.In, b.At, std::max(within, 1e-6), 12);
	}
	if (s.IsClosed && out.size() > 1)
		out.pop_back();
	return out;
}

void Smooth(Spline& s)
{
	const size_t n = s.Knots.size();
	if (n < 2)
		return;
	const auto to = [&](size_t i, bool next) -> std::optional<dvec3>
	{ // Towards the neighbour.
		if (!s.IsClosed && (next ? i + 1 == n : i == 0))
			return {};
		return s.Knots[(i + (next ? 1 : n - 1)) % n].At - s.Knots[i].At;
	};
	const auto between = [](const dvec3& a, const dvec3& b)
	{ return std::acos(std::clamp(glm::dot(a, b), -1., 1.)) * 57.29577951308232; };
	std::vector<dvec3> ways(n); // Where the line runs at each knot, a metre long; 0: an end.
	// From 0 to 1: where it turns sharply, or runs a short way beside a long one, that circle would be a wide bow far
	// outside the points.
	std::vector<double> sharp(n);
	for (size_t i = 0; i < n; i++)
	{
		const auto back = to(i, false), on = to(i, true);
		if (!back || !on)
			continue;
		const double d0 = glm::length(*back), d1 = glm::length(*on);
		ways[i] = d0 > 0 && d1 > 0 ? Direction(Direction(*on) * d0 - Direction(*back) * d1)
								   : Direction(*on - *back); // Through three points of a circle: its tangent.
		if (glm::length(ways[i]) == 0)
			ways[i] = Direction(*on);
		if (d0 <= 0 || d1 <= 0)
			continue;
		const dvec3 from = -Direction(*back), next = Direction(*on);
		const double turn = between(from, next), most = std::max(between(from, ways[i]), between(next, ways[i])),
					 t = std::clamp((2 * most - turn / 2 - 60) / 15, 0., 1.);
		sharp[i] = t * t * (3 - 2 * t);
	}
	for (size_t i = 0; i < n; i++)
	{
		SplineKnot& k = s.Knots[i];
		if (k.Corner)
			continue;
		const auto back = to(i, false), on = to(i, true);
		dvec3 way = ways[i];
		if (!back || !on)
		{ // An end goes on in the bow of its neighbour.
			const dvec3 chord = Direction(on ? *on : -*back);
			const dvec3 beside = ways[on ? (i + 1) % n : i - 1];
			way = glm::length(beside) > 0 ? Direction(chord * (2 * glm::dot(chord, beside)) - beside) : chord;
		}
		const auto far = [&](const dvec3& chord)
		{
			return glm::length(chord) * 2 / (3 * std::max(1 + std::abs(glm::dot(Direction(chord), way)), 1.));
		}; // That of an arc.
		k.Out = on ? way * far(*on) : dvec3{};
		k.In = back ? way * -far(*back) : dvec3{};
		if (const double w = sharp[i]; w > 0)
		{ // Half way between the two ways, and shorter the sharper it turns (a centripetal Catmull-Rom line).
			const double r0 = std::sqrt(glm::length(*back)), r1 = std::sqrt(glm::length(*on));
			const dvec3 both = Direction(*on) - Direction(*back);
			const double reach = glm::length(both) * r0 * r1 / (3 * (r0 + r1));
			way = Direction(way * (1 - w) + Direction(both) * w);
			k.Out = way * (glm::length(k.Out) * (1 - w) + reach * r1 * w);
			k.In = way * -(glm::length(k.In) * (1 - w) + reach * r0 * w);
		}
	}
	if (s.IsClosed || n < 3)
		return;
	for (const size_t i : {size_t(0), n - 1}) // Beside such a turn an end runs straight out.
		if (const size_t by = i ? n - 2 : 1; !s.Knots[i].Corner && sharp[by] > 0)
		{
			dvec3& h = i ? s.Knots[i].In : s.Knots[i].Out;
			h = h * (1 - sharp[by]) +
				(s.Knots[by].At + (i ? s.Knots[by].Out : s.Knots[by].In) - s.Knots[i].At) * (0.5 * sharp[by]);
		}
}

} // namespace Engine::Editor::Modelling
