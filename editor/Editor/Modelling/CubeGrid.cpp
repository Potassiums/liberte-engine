#include "Editor/Modelling/CubeGrid.h"

#include "Editor/Modelling/MeshWork.h"

#include <algorithm>

namespace Engine::Editor::Modelling
{
namespace
{
dvec3 Turned(const std::array<double, 4>& by, const dvec3& v, bool back = false)
{
	const double l = std::sqrt(by[0] * by[0] + by[1] * by[1] + by[2] * by[2] + by[3] * by[3]);
	if (!(l > 0))
		return v;
	const dvec3 q = dvec3{by[0], by[1], by[2]} * (back ? -1 / l : 1 / l), c = glm::cross(q, v) * 2.0;
	return v + c * (by[3] / l) + glm::cross(q, c);
}
dvec3 InCells(const Patch& p, double along, double u, double v)
{
	dvec3 c{0.0};
	c[p.Axis] = along;
	c[(p.Axis + 1) % 3] = u;
	c[(p.Axis + 2) % 3] = v;
	return c;
}
std::array<int64_t, 4> Heights(const PushOptions& how)
{
	return how.ByCorners ? how.Corners : std::array{how.Steps, how.Steps, how.Steps, how.Steps};
}
// How far a step goes along the axis, in cells.
double StepOf(const Grid& g, const Patch& p, const PushOptions& how)
{
	return (p.Positive ? 1 : -1) * (how.Step > 0 ? how.Step / g.Cell() : 1);
}
} // namespace

// --- the grid ---
double Grid::Cell() const
{
	const int p = std::clamp(Power, 0, Powers - 1);
	static constexpr double Steps[] = {0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 20};
	return IsDoubling ? Base * double(1 << p) : Steps[p];
}
dvec3 Grid::Axis(int i) const
{
	dvec3 a{0.0};
	a[i] = 1;
	return Turned(Turn, a);
}
dvec3 Grid::ToWorld(const dvec3& c) const
{
	return At + Turned(Turn, c * Cell());
}
dvec3 Grid::ToCells(const dvec3& w) const
{
	return Turned(Turn, w - At, true) * (1 / Cell());
}

dvec3 NormalOf(const Grid& g, const Patch& p)
{
	return g.Axis(p.Axis) * (p.Positive ? 1. : -1.);
}
std::array<dvec3, 4> CornersOf(const Grid& g, const Patch& p)
{
	std::array<dvec3, 4> out;
	for (size_t i = 0; i < 4; i++)
		out[i] = g.ToWorld(InCells(
			p, double(p.Plane), double(i == 1 || i == 2 ? p.Hi[0] : p.Lo[0]), double(i >= 2 ? p.Hi[1] : p.Lo[1])));
	return out;
}

// A surface within the tolerance (in cells) of a plane of the grid lies on it. Else it goes through the middle of a
// cell: "outside" that one is still free, and its far side is meant, so that a pull fills it; "inside" it is taken as
// full.
Patch CellAt(const Grid& g, const dvec3& at, const dvec3& normal, const dvec3& way, Facing facing, double tolerance)
{
	const dvec3 n = Turned(g.Turn, normal, true), w = Turned(g.Turn, way, true), c = g.ToCells(at);
	Patch p;
	p.Axis = std::abs(n.y) + 1e-6 >= std::max(std::abs(n.x), std::abs(n.z)) ? 1
			 : std::abs(n.x) + 1e-6 >= std::abs(n.z)                        ? 0
																			: 2;
	const bool byView = facing == Facing::OutByView || facing == Facing::InByView,
			   out = facing == Facing::OutByFace || facing == Facing::OutByView;
	p.Positive = byView && std::abs(w[p.Axis]) > 1e-9 ? w[p.Axis] < 0 : n[p.Axis] >= 0;
	const double along = c[p.Axis], nearest = std::round(along);
	p.Plane = int64_t(std::abs(along - nearest) <= std::max(tolerance, 1e-6) ? nearest
					  : p.Positive == out                                    ? std::floor(along)
																			 : std::ceil(along));
	for (int k = 0; k < 2; k++)
	{
		p.Lo[size_t(k)] = int64_t(std::floor(c[(p.Axis + 1 + k) % 3]));
		p.Hi[size_t(k)] = p.Lo[size_t(k)] + 1;
	}
	return p;
}
std::optional<Patch> CellOn(const Grid& g, const Patch& plane, const dvec3& from, const dvec3& way)
{
	const dvec3 f = g.ToCells(from), w = Direction(Turned(g.Turn, way, true));
	if (std::abs(w[plane.Axis]) < 1e-9)
		return {};
	const double far = (double(plane.Plane) - f[plane.Axis]) / w[plane.Axis];
	if (!(far > 0))
		return {};
	Patch p = plane;
	for (int k = 0; k < 2; k++)
	{
		const double c = std::floor(f[(p.Axis + 1 + k) % 3] + w[(p.Axis + 1 + k) % 3] * far);
		if (!(std::abs(c) < 1e9))
			return {};
		p.Lo[size_t(k)] = int64_t(c);
		p.Hi[size_t(k)] = p.Lo[size_t(k)] + 1;
	}
	return p;
}
Patch Spanned(const Patch& a, const Patch& b)
{
	if (a.Axis != b.Axis || a.Plane != b.Plane)
		return b;
	Patch p = a;
	for (size_t k = 0; k < 2; k++)
	{
		p.Lo[k] = std::min(a.Lo[k], b.Lo[k]);
		p.Hi[k] = std::max(a.Hi[k], b.Hi[k]);
	}
	return p;
}
Patch Slid(Patch p, int64_t steps)
{
	p.Plane += p.Positive ? steps : -steps;
	return p;
}
Patch Flipped(Patch p)
{
	p.Positive = !p.Positive;
	return p;
}
Patch OnGrid(const Patch& p, const Grid& from, const Grid& to)
{
	const dvec3 n = Turned(to.Turn, NormalOf(from, p), true);
	Patch out;
	out.Axis = std::abs(n.y) + 1e-6 >= std::max(std::abs(n.x), std::abs(n.z)) ? 1
			   : std::abs(n.x) + 1e-6 >= std::abs(n.z)                        ? 0
																			  : 2;
	out.Positive = n[out.Axis] >= 0;
	Extent box;
	for (const dvec3& c : CornersOf(from, p))
		box.Add(to.ToCells(c));
	// Halfway between two planes: the one behind, so that nothing that is pulled out from there hangs in the air.
	const double along = box.Middle()[out.Axis];
	out.Plane = int64_t(out.Positive ? std::ceil(along - 0.5 - 1e-6) : std::floor(along + 0.5 + 1e-6));
	for (int k = 0; k < 2; k++)
	{
		const int axis = (out.Axis + 1 + k) % 3;
		out.Lo[size_t(k)] = int64_t(std::floor(box.Min[axis] + 1e-6));
		out.Hi[size_t(k)] = std::max(int64_t(std::ceil(box.Max[axis] - 1e-6)), out.Lo[size_t(k)] + 1);
	}
	return out;
}

// --- pushing ---
namespace
{
// The picture lies square to the grid, however that is turned, and begins at its origin: so its lines meet the cells'
// edges.
void Paint(EditMesh& m, EditTriangle& t, const Grid& g, double metres)
{
	const dvec3 n = Turned(g.Turn, NormalOf(m, t), true);
	for (size_t k = 0; k < 3; k++)
		t.Uv[k] = BoxUv(Turned(g.Turn, m.Points[t.At[k]] - g.At, true), n, metres);
}
// The grid with its origin where the picture on the body begins, if that is a corner of its cells too: the grid may
// have been moved by some cells meanwhile, and the lines are to go on round the body. The largest faces say it, for
// each axis.
Grid Painted(const EditMesh& m, Grid g, double metres)
{
	const double cell = std::min(g.Cell(), metres), near = std::min(1e-3, cell * 0.02);
	dvec3 from{0.0};
	double most[3] = {};
	for (const EditTriangle& t : m.Triangles)
	{
		const dvec3 n = Turned(g.Turn, NormalOf(m, t), true);
		const int axis = Steepest(n);
		if (std::abs(n[axis]) < 0.999999)
			continue;
		dvec2 off[3];
		for (size_t k = 0; k < 3; k++)
		{
			const auto here = BoxUv(Turned(g.Turn, m.Points[t.At[k]] - g.At, true), n, metres);
			off[k] = {(double(here.x) - t.Uv[k].x) * metres, (double(here.y) - t.Uv[k].y) * metres};
		}
		if (std::max(Apart(off[0], off[1]), Apart(off[0], off[2])) > near)
			continue; // It lies there otherwise turned, or is of another size.
		const double size = glm::length(CrossOf(m, t));
		for (int i = 0; i < 3; i++)
		{
			if (i == axis || size <= most[i])
				continue;
			dvec3 one{0.0};
			one[i] = 1;
			const auto way = BoxUv(one, n, 1);
			const double by = way.x * off[0].x + way.y * off[0].y, whole = std::round(by / cell) * cell;
			if (std::abs(by - whole) < near)
			{
				from[i] = whole;
				most[i] = size;
			}
		}
	}
	g.At = g.At + Turned(g.Turn, from);
	return g;
}

constexpr double Near = 1e-4;      // Metres: how far off a grid may be that is meant to be the body's own.
constexpr double NearPlane = 1e-5; // And how far off a plane of it a point that is meant to lie in it.

// The grid the body was built on, if this is it but for what rounding left (it was read from a matrix, or is far out in
// the level): turned and moved to where the body's largest faces lie. So the body need not be touched, and slopes stay
// flat. A face that lies in a plane of the grid already says more than any other: then nothing is moved along that
// axis.
Grid Fitted(const EditMesh& m, Grid g)
{
	const double fine = g.IsDoubling ? g.Base : 0.01, near = std::min(Near, fine * 0.02);
	dvec3 axes[3], normal[3], at[3];
	double most[3] = {};
	for (int k = 0; k < 3; k++)
		axes[k] = g.Axis(k);
	for (const EditTriangle& t : m.Triangles)
	{
		const dvec3 c = CrossOf(m, t);
		const double size = glm::dot(c, c);
		for (int k = 0; k < 3; k++)
		{
			const double by = glm::dot(c, axes[k]);
			if (!(by * by > size * (1 - 1e-12)))
				continue;
			const dvec3& p = m.Points[t.At[0]];
			const dvec3 beside = c - axes[k] * by;
			const double along = glm::dot(p - g.At, axes[k]), off = along - std::round(along / fine) * fine;
			if (glm::dot(beside, beside) < 1e-18 * size && std::abs(off) < 1e-7)
			{
				most[k] = 1e300;
				normal[k] = axes[k];
				at[k] = p;
			}
			else if (size > most[k])
			{
				most[k] = size;
				normal[k] = Direction(c) * (by < 0 ? -1. : 1.);
				at[k] = p;
			}
		}
	}
	// Each part of the small turn shows in two of the normals; the larger face says it better.
	const auto part = [&](int i, int j)
	{
		return most[i] == 0 && most[j] == 0 ? 0
			   : most[i] > most[j]          ? glm::dot(normal[i], axes[j])
											: -glm::dot(normal[j], axes[i]);
	};
	const dvec3 w = axes[0] * part(1, 2) + axes[1] * part(2, 0) + axes[2] * part(0, 1);
	const dvec3 q{g.Turn[0], g.Turn[1], g.Turn[2]}, v = q + (w * g.Turn[3] + glm::cross(w, q)) * 0.5;
	g.Turn = {v.x, v.y, v.z, g.Turn[3] - glm::dot(w, q) * 0.5};
	dvec3 by{0.0};
	for (int k = 0; k < 3; k++)
	{
		if (most[k] == 0)
			continue;
		const dvec3 axis = g.Axis(k);
		const double c = glm::dot(at[k] - g.At, axis), off = c - std::round(c / fine) * fine;
		if (std::abs(off) < near)
			by = by + axis * off;
	}
	g.At = g.At + by;
	return g;
}

// Edges that lie in planes of the grid but for what rounding left (a grid read from a matrix, a shape far out in the
// level) are put into them: from then on what touches does so exactly. (Edges, for where two materials meet in a wall
// there is no face across.) Not those of a slope: the end of a low ramp is that thin, and would have nothing in it any
// more.
void PutOnPlanes(EditMesh& m, const Grid& g)
{
	const double fine = g.IsDoubling ? g.Base : 0.01;
	const dvec3 axes[3] = {g.Axis(0), g.Axis(1), g.Axis(2)};
	std::vector<dvec3> off(m.Points.size());
	for (size_t i = 0; i < off.size(); i++)
		for (int k = 0; k < 3; k++)
		{
			const double c = glm::dot(m.Points[i] - g.At, axes[k]);
			off[i][k] = std::round(c / fine) * fine - c;
		}
	std::vector<uint8_t> in(m.Points.size()),
		slope(m.Points.size()); // The planes to put a point into, or not, a bit for each axis.
	for (const EditTriangle& t : m.Triangles)
	{
		const dvec3 n = CrossOf(m, t);
		for (size_t i = 0; i < 3; i++)
		{
			const uint32_t a = t.At[i], b = t.At[(i + 1) % 3];
			const dvec3 along = m.Points[b] - m.Points[a];
			if (glm::dot(along, along) < 100 * Near * Near)
				continue;
			for (int k = 0; k < 3; k++)
				if (std::abs(off[a][k]) < NearPlane && std::abs(off[b][k]) < NearPlane &&
					std::abs(glm::dot(along, axes[k])) < 2 * NearPlane)
				{
					in[a] |= 1 << k;
					in[b] |= 1 << k;
				}
		}
		for (int k = 0; k < 3; k++)
			if (const double by = glm::dot(n, axes[k]) * glm::dot(n, axes[k]) / glm::dot(n, n);
				by > 0.5 && by < 1 - 2.5e-7)
				for (const uint32_t p : t.At)
					slope[p] |= 1 << k;
	}
	std::vector<uint32_t> moved;
	for (size_t i = 0; i < in.size(); i++)
	{
		dvec3 by{0.0};
		for (int k = 0; k < 3; k++)
			if ((in[i] & ~slope[i]) >> k & 1)
				by = by + axes[k] * off[i][k];
		if (glm::dot(by, by) > 1e-20)
		{
			m.Points[i] = m.Points[i] + by;
			moved.push_back(uint32_t(i));
		}
	}
	if (moved.empty())
		return;
	Tidier t(m, 1e-5); // Two of them may have come to the same place.
	t.Clean(moved);
	t.Finish();
}

// New faces that go on in the plane of an old one beside them become one with it, and take over how the picture lies on
// it.
void GoOn(EditMesh& m, const Tidier& tidier, const Changed& changed, const Grid& grid, double metres)
{
	std::vector<uint8_t> done(m.Triangles.size() - changed.From);
	for (size_t i = changed.From; i < m.Triangles.size(); i++)
	{
		const uint32_t group = m.Triangles[i].Group;
		if (done[i - changed.From] || group < changed.Group)
			continue;
		const dvec3 n = NormalOf(m, m.Triangles[i]);
		std::vector<uint32_t> list{uint32_t(i)};
		done[i - changed.From] = 1;
		struct Beside
		{
			uint32_t Group, Triangle;
			double Far;
		};
		std::vector<Beside> beside;
		for (size_t j = 0; j < list.size(); j++)
			for (int k = 0; k < 3; k++)
			{
				const uint32_t other = tidier.Beyond(list[j], k);
				if (other == ListEnd)
					continue;
				const EditTriangle &t = m.Triangles[list[j]], &o = m.Triangles[other];
				if (o.Group == group && other >= changed.From)
				{
					if (glm::dot(NormalOf(m, o), n) > 0.999999 && !done[other - changed.From])
					{
						done[other - changed.From] = 1;
						list.push_back(other);
					}
					continue;
				}
				const dvec3 &a = m.Points[t.At[size_t(k)]], &b = m.Points[t.At[size_t(k + 1) % 3]];
				if (o.Group >= changed.Group || o.Material != t.Material || o.Smooth ||
					glm::dot(NormalOf(m, o), n) < 0.999999)
					continue;
				const auto same =
					std::find_if(beside.begin(), beside.end(), [&](const Beside& x) { return x.Group == o.Group; });
				if (same == beside.end())
					beside.push_back({o.Group, other, glm::length(b - a)});
				else
					same->Far += glm::length(b - a);
			}
		if (beside.empty())
			continue;
		const Beside best = *std::max_element(
			beside.begin(), beside.end(), [](const Beside& a, const Beside& b) { return a.Far < b.Far; });
		const dvec3 at = m.Points[m.Triangles[i].At[0]];
		const auto flat = [&](const EditTriangle& t)
		{
			return glm::dot(NormalOf(m, t), n) > 0.999999 &&
				   std::all_of(t.At.begin(), t.At.end(),
					   [&](uint32_t p) { return std::abs(glm::dot(n, m.Points[p] - at)) < 1e-4; });
		};
		// Does the picture lie there as it would here? If not, the largest triangle of that face says how it does.
		const EditTriangle& old = m.Triangles[best.Triangle];
		EditTriangle would = old;
		Paint(m, would, grid, metres);
		double off = 0;
		for (size_t k = 0; k < 3; k++)
			off = std::max(
				{off, double(std::abs(would.Uv[k].x - old.Uv[k].x)), double(std::abs(would.Uv[k].y - old.Uv[k].y))});
		if (off > 1e-3)
		{
			const EditTriangle* by = &old;
			double most = 0;
			for (const EditTriangle& t : m.Triangles)
				if (t.Group == best.Group && t.Material == old.Material)
					if (const double area = glm::length(CrossOf(m, t)); area > most && flat(t))
					{
						by = &t;
						most = area;
					}
			const EditTriangle from = *by;
			const int axis = Steepest(n);
			const dvec2 c[3] = {Onto(m.Points[from.At[0]], axis, true), Onto(m.Points[from.At[1]], axis, true),
				Onto(m.Points[from.At[2]], axis, true)};
			const double whole = Turn(c[0], c[1], c[2]);
			for (const uint32_t j : list)
				for (size_t k = 0; k < 3; k++)
				{
					const dvec2 q = Onto(m.Points[m.Triangles[j].At[k]], axis, true);
					const double x = Turn(c[1], c[2], q) / whole, y = Turn(c[2], c[0], q) / whole, z = 1 - x - y;
					m.Triangles[j].Uv[k] = {float(x * from.Uv[0].x + y * from.Uv[1].x + z * from.Uv[2].x),
						float(x * from.Uv[0].y + y * from.Uv[1].y + z * from.Uv[2].y)};
				}
		}
		for (const uint32_t j : list)
			m.Triangles[j].Group = best.Group;
		// It may be a bridge between several: those that are flat as a whole become one too.
		for (const Beside& b : beside)
		{
			if (b.Group == best.Group)
				continue;
			if (std::all_of(m.Triangles.begin(), m.Triangles.end(), [&](const EditTriangle& t)
					{ return t.Group != b.Group || (t.Material == old.Material && flat(t)); }))
				for (EditTriangle& t : m.Triangles)
					if (t.Group == b.Group)
						t.Group = best.Group;
		}
	}
}
} // namespace

EditMesh Cubes(const Grid& grid, const Patch& p, const PushOptions& how)
{
	const auto high = Heights(how);
	const double step = StepOf(grid, p, how);
	const bool out = std::any_of(high.begin(), high.end(), [](int64_t h) { return h > 0; });
	EditMesh m;
	std::array<uint32_t, 4> top;
	const auto base = CornersOf(grid, p);
	m.Points.assign(base.begin(), base.end());
	for (uint32_t i = 0; i < 4; i++)
	{
		top[i] = i;
		if (high[i] == 0)
			continue; // It stays where it is: one point.
		top[i] = uint32_t(m.Points.size());
		m.Points.push_back(grid.ToWorld(InCells(p, double(p.Plane) + step * double(high[i]),
			double(i == 1 || i == 2 ? p.Hi[0] : p.Lo[0]), double(i >= 2 ? p.Hi[1] : p.Lo[1]))));
	}
	const auto add = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t group)
	{
		if (a != b && b != c && c != a)
			m.Triangles.push_back({{a, b, c}, {}, group, 0, how.Material});
	};
	static constexpr uint32_t Folds[2][2][3] = {{{0, 1, 2}, {0, 2, 3}}, {{1, 2, 3}, {1, 3, 0}}};
	for (const auto& f : Folds[how.Crosswise])
	{
		if (top[f[0]] == f[0] && top[f[1]] == f[1] && top[f[2]] == f[2])
			continue; // This half stays flat.
		add(top[f[0]], top[f[1]], top[f[2]], 0);
		add(f[0], f[2], f[1], 1);
	}
	if (m.IsEmpty())
		return {};
	for (uint32_t i = 0; i < 4; i++)
	{
		const uint32_t j = (i + 1) % 4;
		add(i, j, top[j], 2 + i);
		add(i, top[j], top[i], 2 + i);
	}
	if (p.Positive != out)
		Flip(m);
	Tidier(m, 1e-5).Finish(); // a corner of the half that stays flat is not needed.
	for (EditTriangle& t : m.Triangles)
		Paint(m, t, grid, how.UvMetres);
	return m;
}

namespace
{
// The same as bodies without dents, for a body to be carved with: one, or one for each half where the far side is
// folded.
std::vector<Block> BlocksOf(const Grid& grid, const Patch& p, const PushOptions& how)
{
	const auto high = Heights(how);
	const double step = StepOf(grid, p, how);
	const bool out = std::any_of(high.begin(), high.end(), [](int64_t h) { return h > 0; });
	const auto base = CornersOf(grid, p);
	std::vector<std::vector<uint32_t>> parts{{0, 1, 2, 3}};
	if (high[0] + high[2] != high[1] + high[3])
		parts = how.Crosswise ? std::vector<std::vector<uint32_t>>{{1, 2, 3}, {1, 3, 0}}
							  : std::vector<std::vector<uint32_t>>{{0, 1, 2}, {0, 2, 3}};
	std::vector<Block> blocks;
	for (const auto& round : parts)
	{
		const uint32_t n = uint32_t(round.size());
		Block b;
		b.Material = how.Material;
		std::vector<uint32_t> low(n), top(n);
		for (uint32_t i = 0; i < n; i++)
		{
			low[i] = top[i] = i;
			b.Points.push_back(base[round[i]]);
		}
		for (uint32_t i = 0; i < n; i++)
			if (const uint32_t c = round[i]; high[c])
			{
				top[i] = uint32_t(b.Points.size());
				b.Points.push_back(grid.ToWorld(InCells(p, double(p.Plane) + step * double(high[c]),
					double(c == 1 || c == 2 ? p.Hi[0] : p.Lo[0]), double(c >= 2 ? p.Hi[1] : p.Lo[1]))));
			}
		if (b.Points.size() == n)
			continue; // This half stays flat.
		b.Sides.push_back({top, 0});
		b.Sides.push_back({{low.rbegin(), low.rend()}, 1});
		for (uint32_t i = 0; i < n; i++)
		{
			const uint32_t j = (i + 1) % n;
			std::vector<uint32_t> side{i, j};
			if (top[j] != j)
				side.push_back(top[j]);
			if (top[i] != i)
				side.push_back(top[i]);
			if (side.size() > 2)
				b.Sides.push_back({side, (round[i] + 1) % 4 == round[j] ? 2 + round[i] : 6});
		}
		if (p.Positive != out)
			for (auto& side : b.Sides)
				std::reverse(side.Round.begin(), side.Round.end());
		blocks.push_back(std::move(b));
	}
	return blocks;
}
} // namespace

Result<bool> Push(EditMesh& mesh, const Grid& given, const Patch& p, const PushOptions& how)
{
	const auto high = Heights(how);
	const auto [low, top] = std::minmax_element(high.begin(), high.end());
	if (*low < 0 && *top > 0)
		return Error{"the corners have to go all out or all in"};
	if ((*low == 0 && *top == 0) || (*low < 0 && mesh.IsEmpty()))
		return false;
	if (const Result<void> good = CheckBody(mesh); !good)
		return good.GetError();
	const Grid grid = Fitted(mesh, given);
	EditMesh cubes = Cubes(grid, p, how);
	if (const Result<void> good = CheckBody(cubes); !good)
		return good.GetError();
	if (mesh.IsEmpty())
	{
		mesh = std::move(cubes);
		return true;
	}
	EditMesh out = mesh;
	PutOnPlanes(out, grid);
	const Grid picture = Painted(out, grid, how.UvMetres);
	Changed changed;
	changed.Group = out.FreeGroup();
	for (const Block& b : BlocksOf(grid, p, how))
		if (!Carve(out, b, *top > 0 ? Joining::Unite : Joining::Subtract, changed.Group, changed) || !IsClosed(out))
			return Error{
				"this push could not be worked out, so nothing was changed. Try it a cell longer or shorter, or with "
				"another size of cell"};
	if (!changed.Any)
		return false;
	for (size_t i = changed.From; i < out.Triangles.size(); i++)
	{ // Cut again and again, the picture would drift by its last digits.
		EditTriangle& t = out.Triangles[i];
		EditTriangle exact = t;
		Paint(out, exact, picture, how.UvMetres);
		bool same = true;
		for (size_t k = 0; k < 3; k++)
			same = same && std::abs(exact.Uv[k].x - t.Uv[k].x) < 1e-3f && std::abs(exact.Uv[k].y - t.Uv[k].y) < 1e-3f;
		if (same || t.Group >= changed.Group)
			t = exact;
	}
	Tidier tidier(out, 1e-5);
	if (how.KeepSides)
		GoOn(out, tidier, changed, picture, how.UvMetres);
	tidier.Clean(changed.Points);
	tidier.Cover(changed.Points, changed.From);
	tidier.Finish();
	mesh = std::move(out);
	return true;
}

} // namespace Engine::Editor::Modelling
