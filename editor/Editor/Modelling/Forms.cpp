// The ten forms by their measures.
#include "Editor/Modelling/FormParts.h"

#include <cmath>
#include <format>

namespace Engine::Editor::Modelling
{
namespace
{

using Corner = Maker::Corner;
constexpr double Least = 0.01, Most = 1000;

Measure Metres(const char* id, const char* name, double standard, const char* note = "", double min = Least)
{
	return {MeasureKind::Length, id, name, note, standard, min, Most, 0.05, {}};
}
Measure Degrees(const char* id, const char* name, double standard, double most, const char* note)
{
	return {MeasureKind::Angle, id, name, note, standard, -most, most, 5, {}};
}
Measure Whole(const char* id, const char* name, double standard, double min, double max, const char* note = "")
{
	return {MeasureKind::Number, id, name, note, standard, min, max, 1, {}};
}

enum SphereValue
{
	SRadius,
	SType,
	SBox,
	SAcross,
	SUp
};
enum RectangleValue
{
	RWidth,
	RDepth,
	RAcross,
	RAlong,
	RRounded,
	RRadius,
	RSlices
};
enum StairsValue
{
	TType,
	TSteps,
	TWidth,
	THeight,
	TDepth,
	TInner,
	TCurve,
	TSpiral,
	TThick
};
enum StairsType
{
	Linear,
	Floating,
	Curved,
	Spiral
};

const std::vector<Measure>& Table(Form form)
{
	static const std::vector<Measure> all[] = {
		{Metres("Width", "Width", 1), Metres("Depth", "Depth", 1), Metres("Height", "Height", 1),
			Whole("WidthParts", "Width Subdivisions", 1, 1, 100), Whole("DepthParts", "Depth Subdivisions", 1, 1, 100),
			Whole("HeightParts", "Height Subdivisions", 1, 1, 100)},
		{Metres("Radius", "Radius", 0.5),
			{MeasureKind::Choice, "Type", "Subdivision Type",
				"Lat Long: rows and columns, as on a globe\nBox: the six sides of a box, blown up. Its faces are all "
				"about as large",
				1, 0, 1, 1, {"Lat Long", "Box"}},
			Whole("Parts", "Subdivisions", 16, 1, 100, "Along each side of the box"),
			Whole("Across", "Horizontal Slices", 16, 3, 256), Whole("Up", "Vertical Slices", 16, 2, 256)},
		{Metres("Radius", "Radius", 0.5), Metres("Height", "Height", 2),
			Whole("Slices", "Radial Slices", 16, 3, 256, "Sides round it"),
			Whole("Rings", "Radial Subdivisions", 1, 1, 100, "Rings on its two ends"),
			Whole("HeightParts", "Height Subdivisions", 1, 1, 100)},
		{Metres("Radius", "Radius", 0.25),
			Metres("Length", "Cylinder Length", 0.5, "Of the straight part, between the two round ends", 0),
			Whole("Ends", "Hemisphere Slices", 5, 1, 100, "Rows of each round end"),
			Whole("Slices", "Cylinder Slices", 16, 3, 256, "Sides round it"),
			Whole("HeightParts", "Cylinder Subdivisions", 1, 1, 100)},
		{Metres("Radius", "Radius", 0.5), Metres("Height", "Height", 1),
			Whole("Slices", "Radial Slices", 16, 3, 256, "Sides round it"),
			Whole("Rings", "Radial Subdivisions", 1, 1, 100, "Rings on its base"),
			Whole("HeightParts", "Height Subdivisions", 1, 1, 100)},
		{Metres("MajorRadius", "Major Radius", 0.5, "From the middle to the middle of the ring's body"),
			Metres("MinorRadius", "Minor Radius", 0.25, "Of the ring's body. Always less than the other"),
			Whole("MajorSlices", "Major Slices", 16, 3, 256), Whole("MinorSlices", "Minor Slices", 16, 3, 256)},
		{Metres("ShaftRadius", "Shaft Radius", 0.2), Metres("ShaftHeight", "Shaft Height", 2),
			Metres("HeadRadius", "Head Radius", 0.6), Metres("HeadHeight", "Head Height", 1.2),
			Whole("Slices", "Radial Slices", 16, 3, 256, "Sides round it")},
		{Metres("Width", "Width", 1), Metres("Depth", "Depth", 1), Whole("WidthParts", "Width Subdivisions", 1, 1, 100),
			Whole("DepthParts", "Depth Subdivisions", 1, 1, 100),
			{MeasureKind::Switch, "Rounded", "Rounded", "", 0, 0, 1, 1, {}},
			Metres("CornerRadius", "Corner Radius", 0.25, "At most half the shorter side"),
			Whole("CornerSlices", "Corner Slices", 16, 1, 128, "Pieces of each corner")},
		{Metres("Radius", "Radius", 0.5), Whole("Slices", "Radial Slices", 16, 3, 256),
			Whole("Rings", "Radial Subdivisions", 1, 1, 100, "Rings"), Metres("HoleRadius", "Hole Radius", 0, "", 0)},
		{{MeasureKind::Choice, "Type", "Type",
			 "Linear: straight, and solid down to the ground\nFloating: a slab for each step\nCurved: round a middle, "
			 "solid down to the ground\nSpiral: round a middle and up, open below",
			 0, 0, 3, 1, {"Linear", "Floating", "Curved", "Spiral"}},
			Whole("Steps", "Steps", 8, 1, 500), Metres("Width", "Step Width", 1.5),
			Metres("Height", "Step Height", 0.2), Metres("Depth", "Step Depth", 0.3),
			Metres("InnerRadius", "Inner Radius", 1.5, "From the middle to the steps"),
			Degrees("CurveAngle", "Curve Angle", 90, 360, "How far it goes round\nBelow zero: to the left"),
			Degrees("SpiralAngle", "Spiral Angle", 90, 3600,
				"How far it goes round, also several times\nBelow zero: to the left"),
			Metres("Thickness", "Floating Thickness", 0.1,
				"Of a slab; of a spiral: what is below each step. At most a step's height")}};
	static_assert(std::size(all) == size_t(Form::Count));
	return all[size_t(form)];
}

// Every value there is, and within what it may be.
std::vector<double> Within(Form form, std::span<const double> values)
{
	const auto& t = Table(form);
	std::vector<double> v = StandardOf(form);
	for (size_t i = 0; i < std::min(v.size(), values.size()); i++)
	{
		if (!std::isfinite(values[i]))
			continue;
		v[i] = std::clamp(values[i], t[i].Min, t[i].Max);
		if (t[i].Kind != MeasureKind::Length && t[i].Kind != MeasureKind::Angle)
			v[i] = std::round(v[i]);
	}
	const auto turn = [](double& a, double most) { a = std::copysign(std::clamp(std::abs(a), 1.0, most), a); };
	if (form == Form::Torus)
		v[1] = std::min(v[1], v[0] * 0.99);
	if (form == Form::Rectangle)
		v[RRadius] = std::min(v[RRadius], std::min(v[RWidth], v[RDepth]) / 2);
	if (form == Form::Disc)
		v[3] = std::min(v[3], v[0] * 0.99);
	if (form == Form::Stairs)
	{
		turn(v[TCurve], 360);
		turn(v[TSpiral], std::min(3600., 120 * v[TSteps])); // Else a turn would run into the one below.
		v[TThick] = std::min(v[TThick], v[THeight]);
	}
	return v;
}

// A field of quads, seen from outside: `at` has the place and the UV for the shares from the left and from below.
template <class At>
void Field(Maker& m, int across, int up, uint32_t side, uint32_t smooth, At&& at)
{
	std::vector<Corner> below, row;
	for (int y = 0; y <= up; y++)
	{
		row.clear();
		for (int x = 0; x <= across; x++)
		{
			const auto [p, uv] = at(double(x) / across, double(y) / up);
			row.push_back({m.Point(p), uv});
		}
		for (size_t x = 0; y && x < size_t(across); x++)
			m.Quad(below[x], row[x], row[x + 1], below[x + 1], side, smooth);
		std::swap(row, below);
	}
}
struct Side
{
	dvec3 Out{0.0}, Up{0.0}, Right{0.0};
};
Side SideOf(int i)
{ // Of a box.
	const dvec3 out = i < 2   ? dvec3{i ? -1. : 1., 0, 0}
					  : i < 4 ? dvec3{0, i == 2 ? 1. : -1., 0}
							  : dvec3{0, 0, i == 4 ? 1. : -1.},
				up = i / 2 == 1 ? dvec3{0, 0, 1} : dvec3{0, 1, 0};
	return {out, up, glm::cross(out, up)};
}

// Adds a line of so many pieces to an outline.
void Line(Profile& p, dvec2 to, double parts, uint32_t side, uint32_t smooth)
{
	const dvec2 from = p.At.back();
	for (int i = 1; i <= int(parts); i++)
	{
		p.At.push_back(i == int(parts) ? to : from + (to - from) * (i / parts));
		p.Side.push_back(side);
		p.Smooth.push_back(smooth);
	}
}
void Arc(Profile& p, dvec2 middle, double radius, double from, double to, double parts, uint32_t side, uint32_t smooth)
{ // Radians, 0 is outward.
	for (int i = 1; i <= int(parts); i++)
	{
		const double a = from + (to - from) * i / parts, x = middle.x + radius * std::cos(a);
		p.At.push_back({middle.x == 0 && std::abs(x) < 1e-9 * radius ? 0 : x, middle.y + radius * std::sin(a)});
		p.Side.push_back(side);
		p.Smooth.push_back(smooth);
	}
}
void Round(Maker& m, const Profile& p, double slices)
{
	Sweep s;
	s.Steps = int(slices);
	Spin(m, p, s);
}

void Rectangle(Maker& m, const std::vector<double>& v)
{
	const double w = v[RWidth], d = v[RDepth], r = v[RRounded] > 0 ? v[RRadius] : 0;
	const auto at = [&](double x, double z) { return Corner{m.Point({x, 0, z}), {x + w / 2, z + d / 2}}; };
	const auto part = [&](double x0, double x1, double z0, double z1, int across, int along)
	{
		if (x1 - x0 < Same || z1 - z0 < Same)
			return;
		Field(m, across, along, 0, 0,
			[&](double u, double t)
			{
				return std::pair{dvec3{x0 + (x1 - x0) * u, 0, z0 + (z1 - z0) * t},
					dvec2{x0 + (x1 - x0) * u + w / 2, z0 + (z1 - z0) * t + d / 2}};
			});
	};
	const double x = w / 2 - r, z = d / 2 - r;
	const int across = int(v[RAcross]), along = int(v[RAlong]), slices = int(v[RSlices]);
	part(-x, x, -z, z, across, along);
	if (r == 0)
		return;
	part(-x, x, z, z + r, across, 1);
	part(-x, x, -z - r, -z, across, 1);
	part(x, x + r, -z, z, 1, along);
	part(-x - r, -x, -z, z, 1, along);
	for (int c = 0; c < 4; c++)
		for (int i = 0; i < slices; i++)
		{
			const auto edge = [&](int k) { // Clockwise from above.
                const double a = (c + double(k) / slices) * Pi / 2, mx = c < 2 ? x : -x, mz = c == 0 || c == 3 ? z : -z;
                return at(mx + r * std::sin(a), mz + r * std::cos(a));
            };
			const Corner middle = at(c < 2 ? x : -x, c == 0 || c == 3 ? z : -z);
			m.Strip(std::array{middle, edge(i)}, std::array{middle, edge(i + 1)}, 0);
		}
}

// Straight steps: one body down to the ground.
void StraightStairs(Maker& m, int steps, double w, double h, double d)
{
	const double deep = steps * d, high = steps * h;
	const auto at = [&](double x, double y, double z, dvec2 uv)
	{ return Corner{m.Point({x - w / 2, y, z - deep / 2}), uv}; };
	const auto across = [&](dvec2 a, dvec2 b, uint32_t side) { // From a to b, z and y: upright or level.
        const double from = a.x == b.x ? a.y : a.x, to = a.x == b.x ? b.y : b.x;
        m.Quad(at(0, a.y, a.x, {0, from}), at(0, b.y, b.x, {0, to}), at(w, b.y, b.x, {w, to}), at(w, a.y, a.x, {w, from}), side);
    };
	std::vector<dvec2> profile{{0, 0}}; // z and y.
	for (int k = 0; k < steps; k++)
	{
		across({k * d, k * h}, {k * d, (k + 1) * h}, uint32_t(4 + 2 * k));
		across({k * d, (k + 1) * h}, {(k + 1) * d, (k + 1) * h}, uint32_t(5 + 2 * k));
		profile.push_back({k * d, (k + 1) * h});
		profile.push_back({(k + 1) * d, (k + 1) * h});
	}
	profile.push_back({deep, 0});
	m.Quad(at(w, 0, deep, {0, 0}), at(w, high, deep, {0, high}), at(0, high, deep, {w, high}), at(0, 0, deep, {w, 0}),
		0); // The back.
	m.Quad(at(w, 0, 0, {0, 0}), at(w, 0, deep, {0, deep}), at(0, 0, deep, {w, deep}), at(0, 0, 0, {w, 0}), 1);
	std::vector<std::array<uint32_t, 3>> flat;
	Triangulate(std::array{profile}, flat);
	for (const double x : {0., w})
	{
		std::vector<std::array<Corner, 3>> all;
		for (const auto& t : flat)
		{
			const auto corner = [&](uint32_t i)
			{ return at(x, profile[i].y, profile[i].x, {x > 0 ? profile[i].x : deep - profile[i].x, profile[i].y}); };
			all.push_back(x > 0 ? std::array{corner(t[0]), corner(t[2]), corner(t[1])}
								: std::array{corner(t[0]), corner(t[1]), corner(t[2])});
		}
		m.Triangles(all, x > 0 ? 3 : 2);
	}
}

// Steps round a middle, each a wedge from `low` to its height: down to the ground, or only a part of it below each
// step.
void WindingStairs(Maker& m, int steps, double w, double h, double inner, double angle, double thick, bool solid)
{
	struct Step
	{
		double Low, High;
	};
	std::vector<Step> all;
	for (int k = 0; k < steps; k++)
		all.push_back({solid ? 0 : std::max(0., k * h - thick), (k + 1) * h});
	const double outer = inner + w, each = angle / steps;
	const int parts = std::max(1, int(std::ceil(std::abs(each) / (Pi / 18) - 1e-9))); // At most ten degrees.
	const bool ring = solid && std::abs(std::abs(angle) - 2 * Pi) < 1e-9; // Its end stands on its beginning.
	const auto place = [&](bool distance, int step, int part)
	{
		const double a = (step + double(part) / parts) * each, r = distance ? outer : inner;
		return dvec2{-r * std::cos(a) * (angle < 0 ? -1 : 1), r * std::sin(std::abs(a))};
	};
	Extent box;
	for (int k = 0; k < steps; k++)
		for (int i = 0; i <= parts; i++)
			for (const bool f : {false, true})
				box.Add({place(f, k, i).x, 0, place(f, k, i).y});
	const dvec3 middle = box.Middle();
	const auto at = [&](const dvec2& p, double y, dvec2 uv)
	{ return Corner{m.Point({p.x - middle.x, y, p.y - middle.z}), uv}; };
	const uint32_t nearby = m.Smooth(), distance = m.Smooth();
	const bool right = angle > 0; // It winds to the right: the inner side is at the right of who goes up.
	const double chord = 2 * std::sin(std::abs(each) / parts / 2);

	// What stands between two steps, or before the first and behind the last: the heights that both have, and what one
	// has alone.
	const auto border = [&](int k)
	{
		const Step before = k > 0  ? all[size_t(k - 1)]
							: ring ? all.back()
								   : Step{0, 0},
				   after = k < steps ? all[size_t(k)]
						   : ring    ? all.front()
									 : Step{0, 0};
		std::vector<double> ys;
		for (const Step& s : {before, after})
			if (s.High > s.Low)
			{
				ys.push_back(s.Low);
				ys.push_back(s.High);
			}
		std::sort(ys.begin(), ys.end());
		ys.erase(std::unique(ys.begin(), ys.end(), [](double a, double b) { return b - a < Same; }), ys.end());
		return std::tuple{before, after, ys};
	};
	for (int k = 0; k <= steps - ring; k++)
	{
		const auto [before, after, ys] = border(k);
		const dvec2 a = place(right, k, 0), b = place(!right, k, 0); // Left and right of who goes up.
		for (size_t i = 0; i + 1 < ys.size(); i++)
		{
			const double y0 = ys[i], y1 = ys[i + 1], mid = (y0 + y1) / 2;
			const bool in = mid > before.Low && mid<before.High, out = mid> after.Low && mid < after.High;
			if (in == out)
				continue;
			if (out)
				m.Quad(at(a, y0, {0, y0}), at(a, y1, {0, y1}), at(b, y1, {w, y1}), at(b, y0, {w, y0}),
					uint32_t(4 + 4 * k));
			else
				m.Quad(at(b, y0, {0, y0}), at(b, y1, {0, y1}), at(a, y1, {w, y1}), at(a, y0, {w, y0}),
					k == steps || ring ? 2 : uint32_t(7 + 4 * k));
		}
	}
	for (int k = 0; k < steps; k++)
	{
		const Step& s = all[size_t(k)];
		const double turned = (k + 0.5) * each;
		const auto [b0, a0, first] = border(k);
		const auto [b1, a1, last] = border(k + 1);
		for (int i = 0; i < parts; i++)
		{
			// The tread and what is below it lie as the step does.
			const auto flat = [&](bool f, int part, bool above)
			{
				const dvec2 p = place(f, k, part);
				const double c = std::cos(std::abs(turned)), n = std::sin(turned), u = p.x * c - p.y * n,
							 t = p.x * n + p.y * c; // Turned back to the first step's way.
				return at(p, above ? s.High : s.Low, {above ? u : -u, t});
			};
			m.Quad(flat(right, i, true), flat(right, i + 1, true), flat(!right, i + 1, true), flat(!right, i, true),
				uint32_t(5 + 4 * k));
			m.Quad(flat(!right, i, false), flat(!right, i + 1, false), flat(right, i + 1, false), flat(right, i, false),
				solid ? 3 : uint32_t(6 + 4 * k));
			for (const bool f : {false, true})
			{
				std::vector<Corner> edges[2];
				const bool onward = f != right; // Seen from outside, going up is to the right.
				for (const int e : {0, 1})
				{
					const double u = ((k * parts + i + e) * chord) * (f ? outer : inner) * (onward ? 1 : -1);
					for (const double y : i + e == 0 ? first : i + e == parts ? last : std::vector{s.Low, s.High})
						if (y > s.Low - Same && y < s.High + Same)
							edges[e].push_back(at(place(f, k, i + e), y, {u, y}));
				}
				m.Strip(edges[onward ? 0 : 1], edges[onward ? 1 : 0], f, f ? distance : nearby);
			}
		}
	}
}

} // namespace

std::span<const Measure> MeasuresOf(Form form)
{
	return Table(form);
}
std::vector<double> StandardOf(Form form)
{
	std::vector<double> out;
	for (const Measure& m : Table(form))
		out.push_back(m.Standard);
	return out;
}
bool DoesCount(Form form, std::span<const double> values, size_t measure)
{
	const auto v = Within(form, values);
	if (form == Form::Sphere)
		return measure < SBox || (measure == SBox) == (v[SType] > 0);
	if (form == Form::Rectangle)
		return measure < RRadius || v[RRounded] > 0;
	if (form != Form::Stairs)
		return true;
	const int type = int(v[TType]);
	switch (measure)
	{
	case TDepth:
		return type == Linear || type == Floating;
	case TInner:
		return type == Curved || type == Spiral;
	case TCurve:
		return type == Curved;
	case TSpiral:
		return type == Spiral;
	case TThick:
		return type == Floating || type == Spiral;
	default:
		return true;
	}
}

std::string RemarkOf(Form form, std::span<const double> values)
{
	if (form != Form::Stairs)
		return {};
	const auto v = Within(form, values);
	const double each = std::abs(v[TSpiral]) / v[TSteps];
	if (int(v[TType]) != Spiral || std::abs(v[TSpiral]) <= 360)
		return {};
	const double above = std::floor(360 / each - 1 + 1e-9) + 1; // The first step that lies over another.
	return std::format("Between two turns there are {:.2f} m of room", (above - 1) * v[THeight] - v[TThick]);
}

EditMesh Make(Form form, std::span<const double> values, const MakeOptions& how)
{
	const auto v = Within(form, values);
	Maker m(how, Space::Plan);
	Profile p;
	bool floor = false;
	switch (form)
	{
	case Form::Box:
		for (int i = 0; i < 6; i++)
		{
			const Side s = SideOf(i);
			const dvec3 size{v[0], v[2], v[1]}, parts{v[3], v[5], v[4]};
			const auto along = [](const dvec3& a, const dvec3& b) { return std::abs(glm::dot(a, b)); };
			const double wide = along(s.Right, size), high = along(s.Up, size), deep = along(s.Out, size);
			Field(m, int(along(s.Right, parts)), int(along(s.Up, parts)), uint32_t(i), 0,
				[&](double x, double y)
				{
					return std::pair{s.Out * (deep / 2) + s.Right * (wide * (x - 0.5)) + s.Up * (high * (y - 0.5)),
						dvec2{x * wide, y * high}};
				});
		}
		break;
	case Form::Sphere:
		if (v[SType] > 0)
		{
			const uint32_t smooth = m.Smooth();
			for (int i = 0; i < 6; i++)
				Field(m, int(v[SBox]), int(v[SBox]), uint32_t(i), smooth,
					[&, s = SideOf(i)](double x, double y)
					{
						const double a = (x - 0.5) * Pi / 2, b = (y - 0.5) * Pi / 2;
						return std::pair{Direction(s.Out + s.Right * std::tan(a) + s.Up * std::tan(b)) * v[SRadius],
							dvec2{a * v[SRadius], b * v[SRadius]}};
					});
			break;
		}
		p.At = {{0, -v[SRadius]}};
		Arc(p, {}, v[SRadius], -Pi / 2, Pi / 2, v[SUp], 0, m.Smooth());
		Round(m, p, v[SAcross]);
		break;
	case Form::Cylinder:
		p.At = {{0, 0}};
		Line(p, {v[0], 0}, v[3], 0, 0);
		Line(p, {v[0], v[1]}, v[4], 1, m.Smooth());
		Line(p, {0, v[1]}, v[3], 2, 0);
		Round(m, p, v[2]);
		break;
	case Form::Capsule:
	{
		const uint32_t smooth = m.Smooth();
		p.At = {{0, 0}};
		Arc(p, {0, v[0]}, v[0], -Pi / 2, 0, v[2], 0, smooth);
		if (v[1] > Same)
			Line(p, {v[0], v[0] + v[1]}, v[4], 1, smooth);
		Arc(p, {0, v[0] + v[1]}, v[0], 0, Pi / 2, v[2], 2, smooth);
		Round(m, p, v[3]);
		break;
	}
	case Form::Cone:
		p.At = {{0, 0}};
		Line(p, {v[0], 0}, v[3], 0, 0);
		Line(p, {0, v[1]}, v[4], 1, m.Smooth());
		Round(m, p, v[2]);
		break;
	case Form::Torus:
		p.At = {{v[0] + v[1], 0}};
		p.IsClosed = true;
		Arc(p, {v[0], 0}, v[1], 0, 2 * Pi, v[3], 0, m.Smooth());
		p.At.pop_back();
		Round(m, p, v[2]);
		break;
	case Form::Arrow:
		p.At = {{0, 0}};
		Line(p, {v[0], 0}, 1, 0, 0);
		Line(p, {v[0], v[1]}, 1, 1, m.Smooth());
		if (std::abs(v[2] - v[0]) > Same)
			Line(p, {v[2], v[1]}, 1, 2, 0);
		Line(p, {0, v[1] + v[3]}, 1, 3, m.Smooth());
		Round(m, p, v[4]);
		break;
	case Form::Rectangle:
		Rectangle(m, v);
		break;
	case Form::Disc:
		p.At = {{v[0], 0}};
		Line(p, {v[3], 0}, v[2], 0, 0);
		Round(m, p, v[1]);
		break;
	default:
	{
		const int steps = int(v[TSteps]), type = int(v[TType]);
		const double w = v[TWidth], h = v[THeight], d = v[TDepth];
		if (type == Linear)
			StraightStairs(m, steps, w, h, d);
		else if (type == Curved)
			WindingStairs(m, steps, w, h, v[TInner], v[TCurve] * Pi / 180, 0, true);
		else if (type == Spiral)
			WindingStairs(m, steps, w, h, v[TInner], v[TSpiral] * Pi / 180, v[TThick], false);
		else
		{
			floor = true;
			for (int k = 0; k < steps; k++)
				for (int i = 0; i < 6; i++)
				{
					const Side s = SideOf(i);
					const dvec3 half{w / 2, v[TThick] / 2, d / 2},
						middle{0, (k + 1) * h - half.y, (k + 0.5 - steps / 2.) * d};
					const double wide = std::abs(glm::dot(s.Right, half)), high = std::abs(glm::dot(s.Up, half)),
								 deep = std::abs(glm::dot(s.Out, half));
					Field(m, 1, 1, uint32_t(k * 6 + i), 0,
						[&](double x, double y)
						{
							return std::pair{
								middle + s.Out * deep + s.Right * (wide * (2 * x - 1)) + s.Up * (high * (2 * y - 1)),
								dvec2{x * 2 * wide, y * 2 * high}};
						});
				}
		}
	}
	}
	return m.Finish(how.Pivot, floor);
}

} // namespace Engine::Editor::Modelling
