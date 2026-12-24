#include "Editor/Modelling/FormParts.h"

#include <cmath>

namespace Engine::Editor::Modelling
{

uint32_t Maker::Point(const dvec3& p)
{
	constexpr double Side = 1e-5;
	const auto cell = [](double v) { return int64_t(std::floor(v / Side)); };
	const Cell lo{cell(p.x - Same), cell(p.y - Same), cell(p.z - Same)},
		hi{cell(p.x + Same), cell(p.y + Same), cell(p.z + Same)};
	for (int64_t x = lo.X; x <= hi.X; x++)
		for (int64_t y = lo.Y; y <= hi.Y; y++)
			for (int64_t z = lo.Z; z <= hi.Z; z++)
				for (auto [i, end] = m_Cells.equal_range({x, y, z}); i != end; i++)
					if (glm::length(m_Mesh.Points[i->second] - p) <= Same)
						return i->second;
	const uint32_t id = uint32_t(m_Mesh.Points.size());
	m_Mesh.Points.push_back(p);
	m_Cells.insert({{cell(p.x), cell(p.y), cell(p.z)}, id});
	return id;
}

void Maker::Triangle(const Corner& a, const Corner& b, const Corner& c, uint32_t group, uint32_t smooth)
{
	if (a.At == b.At || b.At == c.At || c.At == a.At)
		return;
	const auto uv = [&](const Corner& k)
	{
		return vec2{
			float((m_Space == Space::Plan ? k.Uv.x : -k.Uv.x) / m_How.UvMetres), float(-k.Uv.y / m_How.UvMetres)};
	}; // a picture's v goes down.
	m_Mesh.Triangles.push_back({.At = {a.At, b.At, c.At},
		.Uv = {uv(a), uv(b), uv(c)},
		.Group = group,
		.Smooth = smooth,
		.Material = m_How.Material});
}

void Maker::Strip(std::span<const Corner> l, std::span<const Corner> r, uint32_t side, uint32_t smooth)
{
	const uint32_t g = Group(side);
	for (size_t i = 0, k = 0; i + 1 < l.size() || k + 1 < r.size();)
	{
		const bool up =
			k + 1 >= r.size() || (i + 1 < l.size() && glm::length(At(l[i + 1].At) - At(r[k].At)) <=
														  glm::length(At(r[k + 1].At) - At(l[i].At)) * (1 + 1e-9));
		if (up)
		{
			Triangle(l[i], l[i + 1], r[k], g, smooth);
			++i;
		}
		else
		{
			Triangle(l[i], r[k + 1], r[k], g, smooth);
			++k;
		}
	}
}
void Maker::Quad(const Corner& a, const Corner& b, const Corner& c, const Corner& d, uint32_t side, uint32_t smooth)
{
	Strip(std::array{a, b}, std::array{d, c}, side, smooth);
}

void Maker::Triangles(std::span<const std::array<Corner, 3>> all, uint32_t side)
{
	const uint32_t g = Group(side);
	for (const auto& t : all)
		Triangle(t[0], t[1], t[2], g, 0);
}

void Maker::SplitAlong(const dvec3& at, const dvec3& axis)
{
	std::vector<std::pair<double, uint32_t>> on; // How far along it.
	std::unordered_map<uint32_t, size_t> place;
	for (uint32_t i = 0; i < m_Mesh.Points.size(); i++)
	{
		const dvec3 d = m_Mesh.Points[i] - at;
		const double t = glm::dot(d, axis);
		if (glm::length(d - axis * t) < Same)
			on.push_back({t, i});
	}
	std::sort(on.begin(), on.end());
	for (size_t i = 0; i < on.size(); i++)
		place[on[i].second] = i;
	std::vector<EditTriangle> out;
	for (const EditTriangle& t : m_Mesh.Triangles)
	{
		size_t e = 0;
		for (; e < 3; e++)
			if (place.contains(t.At[e]) && place.contains(t.At[(e + 1) % 3]))
				break;
		if (e == 3)
		{
			out.push_back(t);
			continue;
		}
		const size_t from = place[t.At[e]], to = place[t.At[(e + 1) % 3]];
		const double whole = on[to].first - on[from].first;
		const auto uv = [&](size_t i)
		{
			const float s = float((on[i].first - on[from].first) / whole);
			const auto &a = t.Uv[e], &b = t.Uv[(e + 1) % 3];
			return vec2{a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s};
		};
		for (size_t i = from; i != to;)
		{
			const size_t next = to > from ? i + 1 : i - 1;
			EditTriangle n = t;
			n.At = {on[i].second, on[next].second, t.At[(e + 2) % 3]};
			n.Uv = {uv(i), uv(next), t.Uv[(e + 2) % 3]};
			out.push_back(n);
			i = next;
		}
	}
	m_Mesh.Triangles = std::move(out);
}

EditMesh Maker::Finish(std::optional<PivotKind> stand, bool floor)
{
	if (stand)
	{
		Extent box = BoxOf(m_Mesh);
		if (floor)
			box.Min.y = std::min(box.Min.y, 0.0);
		const double up = box.IsEmpty()               ? 0
						  : *stand == PivotKind::Base ? -box.Min.y
						  : *stand == PivotKind::Top  ? -box.Max.y
													  : -box.Middle().y;
		for (dvec3& p : m_Mesh.Points)
			p.y += up;
	}
	if (m_Space == Space::Plan)
	{
		for (dvec3& p : m_Mesh.Points)
			p.z = -p.z;
		Flip(m_Mesh);
	}
	// Points got their numbers as they were asked for, among them as arguments of one call, which every compiler works
	// out in an order of its own. By the triangles they are the same everywhere.
	constexpr uint32_t None = ~0u;
	std::vector<uint32_t> number(m_Mesh.Points.size(), None);
	std::vector<dvec3> points;
	points.reserve(m_Mesh.Points.size());
	for (EditTriangle& triangle : m_Mesh.Triangles)
		for (uint32_t& at : triangle.At)
		{
			if (number[at] == None)
			{
				number[at] = uint32_t(points.size());
				points.push_back(m_Mesh.Points[at]);
			}
			at = number[at];
		}
	m_Mesh.Points = std::move(points);
	return std::move(m_Mesh);
}

Runs RunsOf(std::span<const double> bends, bool closed, double sharp, Maker& maker)
{
	constexpr double Straight = 0.01;
	const size_t n = bends.size();
	Runs out{std::vector<uint32_t>(n), std::vector<uint32_t>(n)};
	std::vector<size_t> starts;
	for (size_t i = 0; i < n; i++)
		if (bends[i] > std::max(sharp, Straight) || (!closed && !i))
			starts.push_back(i);
	const bool ring = starts.empty();
	if (ring)
		starts.push_back(0);
	out.Sides = uint32_t(starts.size());
	for (size_t s = 0; s < starts.size(); s++)
	{
		const size_t from = starts[s], to = s + 1 < starts.size() ? starts[s + 1] : closed ? starts[0] + n : n;
		bool round = ring && bends[0] > Straight;
		size_t least = from + 1;
		for (size_t i = from + 1; i < to; i++)
		{
			round |= bends[i % n] > Straight;
			least = bends[i % n] < bends[least % n] ? i : least;
		}
		uint32_t number = round ? maker.Smooth() : 0;
		for (size_t i = from; i < to; i++)
		{
			// Both ends of the only side meet in an edge: it has to have two numbers, which part where it bends least.
			if (round && closed && !ring && starts.size() == 1 && i == least)
				number = maker.Smooth();
			out.Side[i % n] = uint32_t(s);
			out.Smooth[i % n] = number;
		}
	}
	return out;
}

dvec3 Sweep::Place(const dvec2& p, int step) const
{
	if (Whole() && step == Steps)
		step = 0;
	const double t = double(step) / Steps, a = Start + Angle * t;
	return At + Axis * (p.y + Rise * t) + (Out * std::cos(a) + glm::cross(Axis, Out) * std::sin(a)) * p.x;
}

// UVs: what is flatter than half a right angle is seen along the axis; the rest is unrolled, in bands within which the
// radius does not change much. A piece whose radius does so by itself (a cone), or that has few sides, has each step
// laid out on its own.
void Spin(Maker& maker, const Profile& profile, const Sweep& sweep)
{
	using Corner = Maker::Corner;
	constexpr double Much = 1.45;
	const auto& p = profile.At;
	const size_t pieces = profile.Pieces(), n = p.size();
	struct Band
	{
		double Radius = 0;
		bool Fan = false, Flat = false;
	};
	std::vector<Band> bands(pieces);
	const double half = std::sin(std::abs(sweep.Angle) / sweep.Steps / 2),
				 nearer = std::sqrt(1 - half * half); // The middle of a step is nearer to the axis than its edges.
	std::vector<double> up{0};
	double distance = 0;
	const auto next = [&](size_t j) -> const dvec2& { return p[(j + 1) % n]; };
	for (const dvec2& a : p)
		distance = std::max(distance, a.x);
	for (size_t j = 0; j < pieces; j++)
	{
		const dvec2 d{(next(j).x - p[j].x) * nearer, next(j).y - p[j].y};
		bands[j].Flat = std::abs(d.x) > std::abs(d.y) * (1 + 1e-9);
		up.push_back(up.back() + (d.y < 0 ? -glm::length(d) : glm::length(d)));
	}
	for (size_t j = 0; j < pieces;)
	{
		if (bands[j].Flat)
		{
			j++;
			continue;
		}
		double lo = 1e300, hi = 0, whole = 0, mean = 0, longest = 0, its = 0;
		size_t end = j;
		for (; end < pieces && !bands[end].Flat; end++)
		{
			const double a = p[end].x, b = next(end).x, l = glm::length(next(end) - p[end]);
			if (end > j && std::max({hi, a, b}) > Much * std::min({lo, a, b}))
				break;
			lo = std::min({lo, a, b});
			hi = std::max({hi, a, b});
			whole += l;
			mean += l * (a + b) / 2;
			if (l > longest)
			{
				longest = l;
				its = std::max(a, b);
			}
		}
		for (; j < end; j++)
			bands[j] = {hi > Much * lo          ? hi
						: longest > 0.4 * whole ? its
												: mean / whole,
				hi > Much * lo || std::abs(next(j).x - p[j].x) * half > 0.45 * std::abs(up[j + 1] - up[j])};
	}

	const bool turned = sweep.Angle < 0;
	std::vector<uint32_t> now(n), then(n);
	for (size_t j = 0; j < n; j++)
		then[j] = maker.Point(sweep.Place(p[j], 0));
	for (int i = 0; i < sweep.Steps; i++)
	{
		std::swap(now, then);
		for (size_t j = 0; j < n; j++)
			then[j] = maker.Point(sweep.Place(p[j], i + 1));
		const double middle = turned ? i + 0.5 : sweep.Steps - i - 0.5;
		for (size_t j = 0; j < pieces; j++)
		{
			const size_t k = (j + 1) % n;
			const dvec2 d = p[k] - p[j];
			if ((p[j].x == 0 && p[k].x == 0) || (d.x == 0 && d.y == 0))
				continue;
			const auto corner = [&](size_t which, bool later) -> Corner { // j or k; at this step or the next.
                const uint32_t at = (later ? then : now)[which];
                const bool end = which != j || k == j;
                if (bands[j].Flat) {
                    const dvec3 v = maker.At(at) - sweep.At;
                    const double u = glm::dot(v, sweep.Out);
                    return {at, {(d.x < 0 ? u : -u) + distance, distance - glm::dot(v, glm::cross(sweep.Axis, sweep.Out))}};
                }
                const double radius = bands[j].Radius, wide = (bands[j].Fan ? p[which].x : radius) * half, sign = d.y < 0 ? -1 : 1;
                const double u = middle * 2 * radius * half + (later != turned ? -wide : wide);
                return {at, {sign * u, up[j + end] + sweep.Rise * (i + later) / sweep.Steps * std::abs(d.y) / glm::length(d)}};
            };
			const std::array a{corner(j, !turned), corner(k, !turned)}, b{corner(j, turned), corner(k, turned)};
			maker.Strip(a, b, profile.Side[j], profile.Smooth[j]);
		}
	}
}

} // namespace Engine::Editor::Modelling
