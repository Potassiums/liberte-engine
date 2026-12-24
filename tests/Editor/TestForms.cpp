// The volume, size and faces of every form are worked out here by formulas, and every mesh is looked through for what
// no mesh may have.
#include "Editor/Modelling/Forms.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <numbers>
#include <random>
#include <set>

using namespace Engine;
using namespace Engine::Editor;
using namespace Engine::Editor::Modelling;

TEST_SUITE_BEGIN("Forms");

namespace
{

// How often something is tried that is made up by chance.
int Times(int count)
{
#ifdef NDEBUG
	return count;
#else
	return count / 8; // Without the compiler's help this takes twenty times as long.
#endif
}

// The mesh, or an empty one; `said` is why, or what one should know about it.
EditMesh Take(Result<Made> made, std::string* said = nullptr)
{
	if (said)
		*said = made ? made->Remark : made.GetError().Message;
	return made ? std::move(made->Mesh) : EditMesh();
}

constexpr double Pi = std::numbers::pi;
std::mt19937 dice(7);
double Any(double lo, double hi)
{
	return std::uniform_real_distribution(lo, hi)(dice);
}
int AnyInt(int lo, int hi)
{
	return std::uniform_int_distribution(lo, hi)(dice);
}

int unseen = 0;
bool isDamaging = false; // Then every mesh is damaged before it is looked at, and what nobody notices is counted.

void Damage(EditMesh& m)
{
	if (m.IsEmpty())
		return;
	auto& t = m.Triangles[size_t(AnyInt(0, int(m.Triangles.size()) - 1))];
	switch (AnyInt(IsClosed(m) ? 0 : 1, 5))
	{
	case 0:
		t = m.Triangles.back();
		m.Triangles.pop_back();
		break;
	case 1:
		std::swap(t.At[0], t.At[1]);
		break;
	case 2:
		m.Points[t.At[1]].y = std::nan("");
		break;
	case 3:
		t.Uv[2].x = INFINITY;
		break;
	case 4:
		m.Points.push_back(m.Points[t.At[0]]);
		t.At[0] = uint32_t(m.Points.size() - 1);
		break;
	default:
		m.Triangles.push_back(m.Triangles[size_t(AnyInt(0, int(m.Triangles.size()) - 1))]);
	}
}

// What is wrong with a mesh by itself.
std::string Faults(const EditMesh& m, bool closed, double uvMetres = 1, double stretch = 1.9)
{
	if (m.IsEmpty())
		return "nothing";
	std::vector<char> used(m.Points.size());
	std::map<std::pair<uint32_t, uint32_t>, int> edges;
	std::set<std::array<uint32_t, 3>> seen;
	double least = 1e9, most = 0;
	for (const auto& p : m.Points)
		if (!std::isfinite(glm::length(p)))
			return "a point is no number";
	for (const auto& t : m.Triangles)
	{
		for (int i = 0; i < 3; i++)
		{
			if (t.At[size_t(i)] >= m.Points.size())
				return "a point that is not there";
			if (!std::isfinite(t.Uv[size_t(i)].x) || !std::isfinite(t.Uv[size_t(i)].y))
				return "a UV is no number";
			used[t.At[size_t(i)]] = 1;
			const uint32_t a = t.At[size_t(i)], b = t.At[size_t(i + 1) % 3];
			edges[std::minmax(a, b)] += a < b ? 1 : -1;
		}
		auto turned = t.At;
		std::rotate(turned.begin(), std::min_element(turned.begin(), turned.end()), turned.end());
		if (!seen.insert(turned).second)
			return "the same triangle twice";
		const dvec3 a = m.Points[t.At[1]] - m.Points[t.At[0]], b = m.Points[t.At[2]] - m.Points[t.At[0]],
					n = glm::cross(a, b);
		const double area = glm::length(n), longest = std::max({glm::length(a), glm::length(b), glm::length(b - a)});
		if (area < 1e-9 * longest * longest || area < 1e-13)
			return std::format("no area: {:.3g} of {:.3g}", area, longest);
		// How many times as long a way in the picture is as in the world, at least and at most.
		const dvec3 x = Direction(a), y = Direction(glm::cross(n, a));
		const double ux = (t.Uv[1].x - t.Uv[0].x) * uvMetres, vx = (t.Uv[1].y - t.Uv[0].y) * uvMetres,
					 uy = (t.Uv[2].x - t.Uv[0].x) * uvMetres, vy = (t.Uv[2].y - t.Uv[0].y) * uvMetres;
		const double l = glm::length(a), bx = glm::dot(b, x), by = glm::dot(b, y), p = ux / l, q = vx / l,
					 r = (uy - p * bx) / by, s = (vy - q * bx) / by;
		const double sum = p * p + q * q + r * r + s * s, det = p * s - q * r,
					 root = std::sqrt(std::max(0., sum * sum - 4 * det * det));
		if (longest > 0.02 && by > 1e-4 * longest)
		{
			least = std::min(least, std::sqrt(std::max(0., (sum - root) / 2)));
			most = std::max(most, std::sqrt((sum + root) / 2));
		}
		if (longest > 0.02 && by > 1e-4 * longest && det > 0)
			return "a picture is seen from behind"; // a picture\'s v goes down.
	}
	if (std::ranges::find(used, 0) != used.end())
		return "a point nobody uses";
	std::vector<dvec3> sorted = m.Points;
	std::sort(sorted.begin(), sorted.end(), [](const dvec3& a, const dvec3& b) { return a.x < b.x; });
	for (size_t i = 0; i < sorted.size(); i++)
		for (size_t k = i + 1; k < sorted.size() && sorted[k].x - sorted[i].x < 5e-8 && k < i + 4000; k++)
			if (glm::length(sorted[k] - sorted[i]) < 5e-8)
				return "a doubled point";
	for (const auto& [e, n] : edges)
		if (closed ? n != 0 : std::abs(n) > 1)
			return closed ? "not closed" : "neighbours that look to different sides";
	if (stretch > 0 && (least < 1 / stretch || most > stretch))
		return std::format("a picture is stretched {:.2f} to {:.2f} times", least, most);
	return {};
}

void Look(const std::string& kind, const std::string& what, EditMesh m,
	const std::function<std::string(const EditMesh&)>& check)
{
	if (isDamaging)
	{
		Damage(m);
		unseen += check(m).empty();
		return;
	}
	if (const std::string wrong = check(m); !wrong.empty())
		FAIL_CHECK(kind, " ", what, ": ", wrong);
}
void Expect(bool ok, const std::string& what)
{
	if (isDamaging)
		return;
	CHECK_MESSAGE(ok, what);
}
bool Near(double a, double b, double share = 1e-6)
{
	return std::abs(a - b) <= share * std::max({std::abs(a), std::abs(b), 1e-9});
}

double Ngon(double r, double n)
{
	return n / 2 * r * r * std::sin(2 * Pi / n);
}
double Frustum(double a, double b, double high)
{
	return high / 3 * (a + b + std::sqrt(a * b));
}

// --- the ten forms ---
struct Should
{
	double Volume = -1;
	dvec3 Size{-1, -1, -1};
	int Sides = 1;
	bool IsClosed = true, Floor = false;
	double Least = 1;
};
Should Expected(Form form, const std::vector<double>& v)
{
	using F = Form;
	const auto n4 = [](double n, double r) { return std::fmod(n, 4) == 0 ? 2 * r : -1; };
	switch (form)
	{
	case F::Box:
		return {v[0] * v[1] * v[2], {v[0], v[2], v[1]}, 6};
	case F::Sphere:
	{
		const double r = v[0];
		if (v[1] > 0)
			return {-1, {-1, -1, -1}, 6, true, false, v[2] < 2 ? 0.3 : v[2] < 4 ? 0.7 : 0.9};
		double sum = 0;
		for (double i = 0; i < v[4]; i++)
			sum += Frustum(Ngon(r * std::sin(Pi * i / v[4]), v[3]), Ngon(r * std::sin(Pi * (i + 1) / v[4]), v[3]),
				r * (std::cos(Pi * i / v[4]) - std::cos(Pi * (i + 1) / v[4])));
		return {sum, {-1, 2 * r, -1}, 1};
	}
	case F::Cylinder:
		return {Ngon(v[0], v[2]) * v[1], {n4(v[2], v[0]), v[1], n4(v[2], v[0])}, 3};
	case F::Capsule:
	{
		double sum = Ngon(v[0], v[3]) * v[1];
		for (double i = 0; i < v[2]; i++)
			sum += 2 * Frustum(Ngon(v[0] * std::sin(Pi / 2 * i / v[2]), v[3]),
						   Ngon(v[0] * std::sin(Pi / 2 * (i + 1) / v[2]), v[3]),
						   v[0] * (std::cos(Pi / 2 * i / v[2]) - std::cos(Pi / 2 * (i + 1) / v[2])));
		return {sum, {n4(v[3], v[0]), v[1] + 2 * v[0], n4(v[3], v[0])}, v[1] > 0 ? 3 : 2};
	}
	case F::Cone:
		return {Ngon(v[0], v[2]) * v[1] / 3, {n4(v[2], v[0]), v[1], n4(v[2], v[0])}, 2};
	case F::Torus:
	{
		const double b = std::min(v[1], v[0] * 0.99);
		double sum = 0;
		for (double i = 0; i < v[3]; i++)
		{
			const double p = 2 * Pi * i / v[3], q = 2 * Pi * (i + 1) / v[3];
			sum += Frustum(Ngon(v[0] + b * std::cos(p), v[2]), Ngon(v[0] + b * std::cos(q), v[2]),
				b * (std::sin(q) - std::sin(p)));
		}
		return {sum, {n4(v[2], v[0] + b), n4(v[3], b), n4(v[2], v[0] + b)}, 1};
	}
	case F::Arrow:
		return {Ngon(v[0], v[4]) * v[1] + Ngon(v[2], v[4]) * v[3] / 3,
			{n4(v[4], std::max(v[0], v[2])), v[1] + v[3], -1}, std::abs(v[0] - v[2]) > 1e-6 ? 4 : 3};
	case F::Rectangle:
		return {-1, {v[0], 0, v[1]}, 1, false};
	case F::Disc:
		return {-1, {n4(v[1], v[0]), 0, n4(v[1], v[0])}, 1, false};
	default:
		break;
	}
	const double n = v[1], w = v[2], h = v[3], d = v[4], r = v[5], t = std::min(v[8], h);
	if (v[0] == 0)
		return {w * d * h * n * (n + 1) / 2, {w, n * h, n * d}, 4 + 2 * int(n)};
	if (v[0] == 1)
		return {n * w * d * t, {w, (n - 1) * h + t, n * d}, 6 * int(n), true, true};
	const double angle = v[0] == 2 ? std::abs(v[6]) : std::min(std::abs(v[7]), 120 * n),
				 each = std::max(1., angle) * Pi / 180 / n, parts = std::max(1., std::ceil(each / (Pi / 18) - 1e-9));
	const double wedge = parts / 2 * ((r + w) * (r + w) - r * r) * std::sin(each / parts);
	return {wedge * (v[0] == 2 ? h * n * (n + 1) / 2 : h * n + t * (n - 1)), {-1, n * h, -1}, -1};
}

void Forms()
{
	static constexpr const char* names[] = {
		"box", "sphere", "cylinder", "capsule", "cone", "torus", "arrow", "rectangle", "disc", "stairs"};
	for (int f = 0; f < int(Form::Count); f++)
	{
		const auto form = Form(f);
		const auto measures = MeasuresOf(form);
		const auto one = [&](const std::vector<double>& v, FaceKind faces, PivotKind pivot, double uv)
		{
			const MakeOptions how{faces, pivot, uv, 3};
			std::string what;
			for (const double x : v)
				what += std::format("{:.4g} ", x);
			const Should want = Expected(form, v);
			Look(names[f], what, Make(form, v, how),
				[&](const EditMesh& m) -> std::string
				{
					// Where it is so coarse that a corner is worth more than half a right angle, no picture lies on it
					// without being pulled.
					if (std::string s =
							Faults(m, want.IsClosed, uv, form == Form::Sphere && v[1] > 0 && v[2] < 3 ? 3 : 1.9);
						!s.empty())
						return s;
					const auto box = BoxOf(m);
					const double volume = VolumeOf(m), high = box.Size().y;
					if (want.Volume >= 0 && !Near(volume, want.Volume))
						return std::format("volume {:.6g}, not {:.6g}", volume, want.Volume);
					if (want.IsClosed && volume <= 0)
						return "inside out";
					if (form == Form::Sphere && v[1] > 0 &&
						(volume > 4 * Pi / 3 * v[0] * v[0] * v[0] ||
							volume < want.Least * 4 * Pi / 3 * v[0] * v[0] * v[0]))
						return std::format("volume {:.4g} is no sphere's", volume);
					for (int i = 0; i < 3; i++)
						if (want.Size[i] >= 0 && !Near(want.Size[i] + 1, box.Size()[i] + 1, 1e-7))
							return std::format("size {} is {:.6g}, not {:.6g}", i, box.Size()[i], want.Size[i]);
					const double top = want.Floor ? v[1] * v[3] : high, stands = pivot == PivotKind::Base     ? top
																				 : pivot == PivotKind::Middle ? top / 2
																											  : 0;
					if (std::abs(box.Max.y - stands) > 1e-7 * (1 + high))
						return std::format("its top is at {:.5g}, not {:.5g}", box.Max.y, stands);
					if ((form == Form::Box || form == Form::Stairs) &&
						std::abs(box.Middle().x) + std::abs(box.Middle().z) > 1e-7 * (1 + glm::length(box.Size())))
						return "not in the middle";
					std::map<uint32_t, std::vector<const EditTriangle*>> groups;
					for (const auto& t : m.Triangles)
					{
						if (t.Material != 3)
							return "another material";
						groups[t.Group].push_back(&t);
						const dvec3 normal = NormalOf(m, t),
									middle = (m.Points[t.At[0]] + m.Points[t.At[1]] + m.Points[t.At[2]]) * (1. / 3);
						if (!want.IsClosed && normal.y < 0.999)
							return "does not look up";
						if (form <= Form::Cone && glm::dot(normal, middle - dvec3{0, box.Middle().y, 0}) <= 0)
							return "a face looks inward";
					}
					if (faces == FaceKind::Shape && groups.size() != 1)
						return "more than one group";
					if (faces == FaceKind::Sides && want.Sides > 0 && groups.size() != size_t(want.Sides))
						return std::format("{} sides, not {}", groups.size(), want.Sides);
					if (faces == FaceKind::Quads &&
						std::ranges::any_of(groups, [](const auto& g) { return g.second.size() > 6; }) &&
						form != Form::Stairs)
						return "a group of more than a quad";
					if (faces == FaceKind::Sides)
						for (const auto& [g, all] : groups)
						{
							const dvec3 n = NormalOf(m, *all[0]);
							for (const auto* t : all)
								if (!t->Smooth && glm::dot(NormalOf(m, *t), n) < 0.99999)
									return "a side that is neither flat nor round";
						}
					return {};
				});
		};
		const auto standard = StandardOf(form);
		Expect(standard.size() == measures.size(), std::string(names[f]) + ": standard");
		for (int k = 0; k < 9; k++)
			one(standard, FaceKind(k / 3), PivotKind(k % 3), k % 2 ? 1 : 2.5);
		for (size_t i = 0; i < measures.size(); i++)
			for (const bool most : {false, true})
			{
				std::vector<double> v = standard;
				v[i] = most ? measures[i].Max : measures[i].Min;
				if (form == Form::Stairs) // And with each of its kinds.
					for (int type = 0; type < 4; type++)
					{
						if (i)
							v[0] = type;
						one(v, FaceKind::Sides, PivotKind::Base, 1);
					}
				else if (form == Form::Sphere && i > 2)
				{
					v[1] = 0;
					one(v, FaceKind::Sides, PivotKind::Base, 1);
				}
				else if (form == Form::Rectangle && i > 4)
				{
					v[4] = 1;
					v[5] = std::min(v[5], 0.5);
					one(v, FaceKind::Sides, PivotKind::Base, 1);
				}
				else
					one(v, FaceKind::Sides, PivotKind::Base, 1);
			}
		for (int k = 0; k < Times(400); k++)
		{
			std::vector<double> v;
			for (const auto& m : measures)
				switch (m.Kind)
				{
				case MeasureKind::Length:
					v.push_back(std::max(m.Min, std::exp(Any(std::log(0.02), std::log(40)))));
					break;
				case MeasureKind::Angle:
					v.push_back((AnyInt(0, 1) ? 1 : -1) * Any(1, AnyInt(0, 3) ? 360 : m.Max));
					break;
				case MeasureKind::Number:
					v.push_back(
						m.Min + std::floor(std::min(m.Max - m.Min, AnyInt(0, 9) ? 24. : 60.) * std::pow(Any(0, 1), 2)));
					break;
				default:
					v.push_back(AnyInt(0, int(m.Max)));
				}
			if (form == Form::Rectangle)
				v[5] = std::min(v[5], std::min(v[0], v[1]) / 2);
			if (form == Form::Disc)
				v[3] = std::min(v[3], v[0] * 0.99);
			one(v, FaceKind(AnyInt(0, 2)), PivotKind(AnyInt(0, 2)), Any(0.25, 4));
		}
		// Nonsense is brought into range.
		for (const double x : {-1e9, 1e9, 0., -0., std::nan(""), double(INFINITY)})
		{
			if (x == 1e9 && form != Form::Box)
				continue; // As many slices as there may be: that was tried one by one.
			std::vector<double> v(measures.size(), x);
			if (x == 1e9)
				v = {x, x, x, 1, 1, 1};
			const EditMesh m = Make(form, v);
			Expect(Faults(m, form != Form::Rectangle && form != Form::Disc, 1, 0).empty(),
				std::format("{} with {} everywhere: {}", names[f], x, Faults(m, true, 1, 0)));
		}
		Expect(!Make(form, {}).IsEmpty(), std::string(names[f]) + " without values");
	}
}

// --- flat things ---
std::vector<dvec2> Star(dvec2 at, double lo, double hi, int n)
{
	std::vector<dvec2> out;
	for (int i = 0; i < n; i++)
	{
		const double a = 2 * Pi * (i + Any(0.1, 0.9)) / n, r = Any(lo, hi);
		out.push_back({at.x + r * std::cos(a), at.y + r * std::sin(a)});
	}
	if (AnyInt(0, 1))
		std::reverse(out.begin(), out.end());
	return out;
}
double AreaOf(const std::vector<dvec2>& r)
{
	double a = 0;
	for (size_t i = 0; i < r.size(); i++)
		a += r[i].x * r[(i + 1) % r.size()].y - r[(i + 1) % r.size()].x * r[i].y;
	return std::abs(a / 2);
}
bool Inside(const std::vector<dvec2>& ring, const dvec2& p)
{
	bool in = false;
	for (size_t i = 0, k = ring.size() - 1; i < ring.size(); k = i++)
		if ((ring[i].y > p.y) != (ring[k].y > p.y) &&
			p.x < ring[i].x + (ring[k].x - ring[i].x) * (p.y - ring[i].y) / (ring[k].y - ring[i].y))
			in = !in;
	return in;
}
// Of a body that was pulled up: its volume by its height is what it covers, seen from above and from below.
std::string Pulled(const EditMesh& m, double area, double height, double within = 1e-6)
{
	if (std::string s = Faults(m, height != 0, 1, 1.3); !s.empty())
		return s;
	double up = 0, down = 0;
	for (const auto& t : m.Triangles)
	{
		const dvec3 n = glm::cross(m.Points[t.At[1]] - m.Points[t.At[0]], m.Points[t.At[2]] - m.Points[t.At[0]]);
		(n.y > 0 ? up : down) += n.y / 2;
	}
	if (area >= 0 && !Near(up, area, within))
		return std::format("covers {:.7g}, not {:.7g}", up, area);
	if (height != 0 && !Near(up, -down, 1e-6))
		return "above and below differ";
	if (height != 0 && !Near(VolumeOf(m), up * std::abs(height), 1e-6))
		return std::format("volume {:.6g}, not {:.6g}", VolumeOf(m), up * std::abs(height));
	return {};
}

void Outlines()
{
	for (int k = 0; k < Times(600); k++)
	{
		Outline o{.Points = Star({}, 1, AnyInt(0, 1) ? 1.2 : 8, AnyInt(3, k % 10 ? 20 : 120))};
		const int holes = AnyInt(0, 4);
		double area = AreaOf(o.Points);
		for (int h = 0; h < holes; h++)
		{
			const double a = 2 * Pi * h / holes + 0.3;
			auto hole = Star({0.45 * std::cos(a), 0.45 * std::sin(a)}, 0.05, 0.2, AnyInt(3, 9));
			if (std::ranges::all_of(hole, [&](const dvec2& p) { return Inside(o.Points, p); }) &&
				WhatIsWrong(Outline{o.Points, {hole}}).empty())
			{
				o.Holes.push_back(hole);
				area -= AreaOf(hole);
			}
		}
		if (!WhatIsWrong(o).empty())
			continue; // a flat star's edge may cut through where its holes are.
		const double height = k % 7 ? Any(0.05, 5) * (AnyInt(0, 1) ? 1 : -1) : 0;
		std::string error;
		Look("extrude", std::format("#{} {} points {} holes", k, o.Points.size(), o.Holes.size()),
			Take(Extrude(o, height, {FaceKind(AnyInt(0, 2)), PivotKind(0), 1, 0}), &error),
			[&](const EditMesh& m)
			{
				const auto s = Pulled(m, area, height);
				const auto box = BoxOf(m);
				return !s.empty() ? s + " " + error
					   : !Near(1 + box.Min.y, 1 + std::min(0., height)) ||
							   !Near(1 + box.Max.y, 1 + std::max(0., height))
						   ? "not where it was drawn"
						   : s;
			});
	}
	// Points on one line, a comb, a spiral.
	std::vector<Outline> own{{{{0, 0}, {1, 0}, {2, 0}, {3, 0}, {3, 1}, {3, 2}, {1.5, 2}, {0, 2}, {0, 1}}},
		{{{0, 0}, {4, 0}, {4, 4}, {0, 4}}, {{{1, 1}, {1, 2}, {1, 3}, {3, 3}, {3, 1}}}}};
	Outline comb, coil;
	for (int i = 0; i < 40; i++)
		comb.Points.push_back({i * 0.1, i % 4 < 2 ? 0. : 3.});
	comb.Points.push_back({3.9, -1});
	comb.Points.push_back({0, -1});
	for (int i = 0; i <= 200; i++)
		coil.Points.push_back({(1 + i * 0.02) * std::cos(i * 0.1), (1 + i * 0.02) * std::sin(i * 0.1)});
	for (int i = 200; i >= 0; i--)
		coil.Points.push_back({(1.3 + i * 0.02) * std::cos(i * 0.1), (1.3 + i * 0.02) * std::sin(i * 0.1)});
	own.push_back(comb);
	own.push_back(coil);
	for (const auto& o : own)
	{
		std::string error;
		Look("extrude", "by hand", Take(Extrude(o, 2, {}), &error), [&](const EditMesh& m)
			{ return Pulled(m, AreaOf(o.Points) - (o.Holes.empty() ? 0 : AreaOf(o.Holes[0])), 2) + error; });
	}
	Outline ring;
	ring.Round = 30;
	for (int i = 0; i < 24; i++)
		ring.Points.push_back({std::cos(i * Pi / 12), std::sin(i * Pi / 12)});
	const EditMesh round = Take(Extrude(ring, 1, {}));
	Expect(round.FreeGroup() == 3, "a round outline has three sides");
	const std::vector<std::pair<const char*, Outline>> wrong{{"none", {}}, {"two", {{{0, 0}, {1, 0}}}},
		{"a line", {{{0, 0}, {1, 0}, {2, 0}}}}, {"bow", {{{0, 0}, {1, 1}, {1, 0}, {0, 1}}}},
		{"twice", {{{0, 0}, {1, 0}, {1, 0}, {0, 1}}}}, {"nan", {{{0, 0}, {1, std::nan("")}, {0, 1}}}},
		{"hole outside", {{{0, 0}, {1, 0}, {0, 1}}, {{{5, 5}, {6, 5}, {5, 6}}}}},
		{"hole across", {{{0, 0}, {4, 0}, {0, 4}}, {{{1, 1}, {9, 1}, {1, 2}}}}},
		{"back", {{{0, 0}, {3, 0}, {1, 0}, {1, 1}}}},
		{"hole in hole",
			{{{0, 0}, {9, 0}, {9, 9}, {0, 9}}, {{{1, 1}, {8, 1}, {8, 8}, {1, 8}}, {{2, 2}, {3, 2}, {3, 3}}}}}};
	for (const auto& [name, o] : wrong)
	{
		std::string error;
		Expect(Take(Extrude(o, 1, {}), &error).IsEmpty() && !error.empty(), std::string("extrude takes ") + name);
	}
}

double LengthOf(const std::vector<dvec2>& p, bool closed)
{
	double l = 0;
	for (size_t i = 0; i + !closed < p.size(); i++)
		l += std::hypot(p[(i + 1) % p.size()].x - p[i].x, p[(i + 1) % p.size()].y - p[i].y);
	return l;
}
void Paths()
{
	using L = PathOptions;
	int refused = 0;
	for (int k = 0; k < Times(900); k++)
	{
		const int kind = k % 3; // 0: plain, so that its area is known; 1: anyhow, also across itself; 2: a ramp.
		std::vector<dvec2> path{{Any(-3, 3), Any(-3, 3)}};
		double way = Any(0, 6.28);
		const double width = Any(0.1, kind == 1 ? 3 : 0.6);
		double lost = 0; // Of a side that is not the middle: by the corners.
		for (int i = 0, n = AnyInt(1, 9); i < n; i++)
		{
			const double l = kind == 1 ? Any(0.2, 6) : Any(3, 6), turn = kind == 1 ? Any(-3.1, 3.1) : Any(-0.6, 0.6);
			if (i)
			{
				way += turn;
				lost += std::tan(turn / 2) * width * width;
			}
			path.push_back({path.back().x + l * std::cos(way), path.back().y + l * std::sin(way)});
		}
		L look_{.Width = width,
			.Height = k % 5 ? Any(0.1, 4) : 0,
			.Side = PathSide(AnyInt(0, 2)),
			.Corners = kind ? PathCorners(AnyInt(0, 2)) : PathCorners::Sharp,
			.Radius = Any(0.05, 2),
			.IsClosed = kind == 1 && AnyInt(0, 1),
			.Rise = kind == 2 ? Any(-4, 4) : 0};
		std::string error;
		const EditMesh m = Take(ExtrudePath(path, look_, {FaceKind(AnyInt(0, 2)), PivotKind::Base, 1, 0}), &error);
		const double area = LengthOf(path, false) * width - (look_.Side == PathSide::Left       ? lost
																: look_.Side == PathSide::Right ? -lost
																								: 0);
		const std::string what = std::format("#{} {} points, width {:.2f}, corners {}, side {}, closed {}, rise {:.2f}",
			k, path.size(), width, int(look_.Corners), int(look_.Side), look_.IsClosed, look_.Rise);
		if (kind == 2 && m.IsEmpty() && !error.empty())
		{
			refused++;
			continue;
		}
		Look("path", what, m,
			[&](const EditMesh& mesh) -> std::string
			{
				if (!error.empty())
					return error;
				if (kind == 2)
				{ // The slabs lie one above the other: the height is the same everywhere.
					if (std::string s = Faults(mesh, look_.Height > 0, 1, 2); !s.empty())
						return s;
					if (look_.Corners == PathCorners::Sharp && look_.Height > 0 &&
						!Near(VolumeOf(mesh), area * look_.Height, 1e-4))
						return std::format("volume {:.6g}, not {:.6g}", VolumeOf(mesh), area * look_.Height);
					const auto box = BoxOf(mesh);
					return Near(box.Size().y + 1, std::abs(look_.Rise) + look_.Height + 1)
							   ? ""
							   : std::format("rises {:.4g}, not {:.4g}", box.Size().y - look_.Height, look_.Rise);
				}
				if (std::string s = Pulled(mesh, kind ? -1 : area, look_.Height); !s.empty())
					return s;
				// Beside the path it is there, and far from it it is not.
				if (kind == 1 && look_.Corners == PathCorners::Sharp)
					for (int t = 0; t < 60; t++)
					{
						const size_t i = size_t(AnyInt(0, int(path.size()) - 2));
						const dvec2 d{path[i + 1].x - path[i].x, path[i + 1].y - path[i].y};
						const double l = std::hypot(d.x, d.y),
									 lo = look_.Side == PathSide::Left    ? 0
										  : look_.Side == PathSide::Right ? -1
																		  : -0.5,
									 s = Any(0.01, 0.99), o = (lo + Any(0.01, 0.99)) * width;
						const dvec3 p{path[i].x + d.x * s - d.y / l * o, 50, -(path[i].y + d.y * s + d.x / l * o)};
						if (!FindHit(mesh, p, {0, -1, 0}))
							return "a hole in it";
						const dvec3 distance{Any(-20, 20), 50, Any(-20, 20)};
						double away = 1e9;
						for (size_t e = 0; e + !look_.IsClosed < path.size(); e++)
						{
							const dvec2 a = path[e], b = path[(e + 1) % path.size()], u{b.x - a.x, b.y - a.y};
							const double r = std::clamp(
								((distance.x - a.x) * u.x + (-distance.z - a.y) * u.y) / (u.x * u.x + u.y * u.y), 0.,
								1.);
							away = std::min(away, std::hypot(distance.x - a.x - u.x * r, -distance.z - a.y - u.y * r));
						}
						if (away > 4.001 * width && FindHit(mesh, distance, {0, -1, 0}))
							return "something where nothing should be";
					}
				return {};
			});
	}
	// An eight, one closed, one over itself.
	const std::vector<dvec2> eight{{0, 0}, {4, 4}, {4, 0}, {0, 4}};
	Look("path", "an eight", Take(ExtrudePath(eight, {.Width = 0.5, .Height = 3, .IsClosed = true}, {})),
		[&](const EditMesh& m) { return Pulled(m, -1, 3); });
	Look("path", "a square",
		Take(ExtrudePath(
			std::vector<dvec2>{{0, 0}, {4, 0}, {4, 4}, {0, 4}}, {.Width = 0.5, .Height = 3, .IsClosed = true}, {})),
		[&](const EditMesh& m) { return Pulled(m, 4.5 * 4.5 - 3.5 * 3.5, 3); });
	Look("path", "and back",
		Take(ExtrudePath(std::vector<dvec2>{{0, 0}, {4, 0}, {2, 0}}, {.Width = 0.5, .Height = 3}, {})),
		[&](const EditMesh& m) { return Pulled(m, 2, 3); });
	std::vector<dvec2> coil;
	for (int i = 0; i <= 48; i++)
		coil.push_back({5 * std::cos(i * Pi / 12), 5 * std::sin(i * Pi / 12)});
	std::string error;
	Expect(!Take(ExtrudePath(coil, {.Width = 2, .Height = 0.3, .Rise = 6}, {}), &error).IsEmpty(),
		"a ramp of two turns: " + error);
	Expect(Take(ExtrudePath(coil, {.Width = 2, .Height = 0.3, .Rise = 0.5}, {}), &error).IsEmpty() && !error.empty(),
		"a ramp that runs into itself");
	for (const auto& p : std::vector<std::vector<dvec2>>{{}, {{0, 0}}, {{0, 0}, {0, 0}}, {{0, 0}, {std::nan(""), 1}}})
	{
		error.clear();
		Expect(Take(ExtrudePath(p, {}, {}), &error).IsEmpty() && !error.empty(), "a path of nothing");
	}
	Expect(Take(ExtrudePath(eight, {.Width = 0}, {}), &error).IsEmpty() &&
			   Take(ExtrudePath(eight, {.Width = -1}, {}), &error).IsEmpty() &&
			   Take(ExtrudePath(eight, {.Height = std::nan("")}, {}), &error).IsEmpty(),
		"a path without width");
	Expect(refused < 60, std::format("{} ramps refused", refused));
}

// --- turned ---
void Turned()
{
	for (int k = 0; k < Times(900); k++)
	{
		const int kind =
			k %
			4; // 0: closed, beside the axis; 1: from the axis to the axis; 2: open, to be closed; 3: open and left so.
		const dvec3 at{Any(-5, 5), Any(-5, 5), Any(-5, 5)}, axis = Direction({Any(-1, 1), Any(-1, 1), Any(-1, 1)}),
															out = Direction(glm::cross(axis, {0.3, 0.5, 0.8}));
		std::vector<dvec2> flat;
		if (kind == 0)
			flat = Star({4, 0}, 0.3, 2.5, AnyInt(3, 14));
		else
		{
			const int n = AnyInt(2, 9);
			for (int i = 0; i < n; i++)
				flat.push_back({Any(0.3, 3), i * 0.7});
			if (kind == 1)
			{
				flat.insert(flat.begin(), {0, Any(-1, 0.3)});
				flat.push_back({0, flat.back().y + Any(-0.3, 1)});
			}
			if (AnyInt(0, 1))
				std::reverse(flat.begin(), flat.end());
		}
		std::vector<dvec3> outline;
		for (const dvec2& p : flat)
			outline.push_back(at + axis * p.y + out * p.x);
		RevolveOptions t{.Degrees = AnyInt(0, 1) ? 360 : Any(5, 355) * (AnyInt(0, 1) ? 1 : -1),
			.Start = Any(-90, 90),
			.Steps = AnyInt(3, 40),
			.Rise = k % 5 ? 0 : Any(3, 12),
			.Smooth = AnyInt(0, 1) > 0,
			.Sharp = Any(0, 60),
			.IsOpen = kind == 3};
		if (t.Rise != 0)
		{
			t.Degrees = Any(30, 1500);
			t.Steps = int(t.Degrees / 8) + 3;
		}
		// The area's first moment, for each step.
		std::vector<dvec2> ring = flat;
		if (kind == 2)
		{
			ring.insert(ring.begin(), {0, flat.front().y});
			ring.push_back({0, flat.back().y});
		}
		double moment = 0;
		for (size_t i = 0; i < ring.size(); i++)
		{
			const dvec2 &a = ring[i], &b = ring[(i + 1) % ring.size()];
			moment += (a.x * b.y - b.x * a.y) * (a.x + b.x) / 6;
		}
		const double steps = std::max(double(t.Steps), std::ceil(std::abs(t.Degrees) / 120 - 1e-9)),
					 volume = std::abs(moment) * steps * std::sin(std::abs(t.Degrees) * Pi / 180 / steps);
		std::string error;
		Look("revolve",
			std::format("#{} kind {} {} points, {:.0f} degrees, {} steps, rise {:.1f}", k, kind, flat.size(), t.Degrees,
				t.Steps, t.Rise),
			Take(Revolve(outline, kind == 0, at, axis, t, {FaceKind(AnyInt(0, 2)), PivotKind::Base, 1, 0}), &error),
			[&](const EditMesh& m) -> std::string
			{
				if (std::string s = Faults(m, kind != 3, 1,
						t.Rise == 0              ? 1.9
						: kind == 1 || kind == 2 ? 0
												 : 6);
					!s.empty())
					return s + " " + error;
				if (kind == 3)
					return VolumeOf(m) == 0 ? "flat" : "";
				// a screw's faces are twisted: which way they are divided counts a little.
				return Near(VolumeOf(m), volume,
						   t.Rise == 0 ? 1e-6
						   : kind      ? 0.12
									   : 0.05)
						   ? ""
						   : std::format("volume {:.6g}, not {:.6g}", VolumeOf(m), volume);
			});
	}
	const auto turn = [&](std::vector<dvec3> p, bool closed, RevolveOptions t = {})
	{
		std::string error;
		const EditMesh m = Take(Revolve(p, closed, {}, {0, 1, 0}, t, {}), &error);
		return std::pair{m, error};
	};
	// An hourglass that touches the axis in its middle, half of it.
	Look("revolve", "an hourglass",
		turn({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 2, 0}, {0, 2, 0}}, false, {.Degrees = 180, .Steps = 8}).first,
		[](const EditMesh& m)
		{
			const auto s = Faults(m, true, 1, 2.1);
			return !s.empty() ? s : Near(VolumeOf(m), 2. / 3 * 4 * std::sin(Pi / 8), 1e-6) ? "" : "volume";
		});
	for (const auto& [name, p, closed] : std::vector<std::tuple<const char*, std::vector<dvec3>, bool>>{
			 {"nothing", {}, false}, {"a point", {{1, 0, 0}}, false}, {"the axis", {{0, 0, 0}, {0, 1, 0}}, false},
			 {"across", {{1, 0, 0}, {-1, 1, 0}}, false}, {"a bow", {{1, 0, 0}, {2, 1, 0}, {2, 0, 0}, {1, 1, 0}}, true},
			 {"nan", {{1, 0, 0}, {std::nan(""), 1, 0}}, false}, {"no area", {{1, 0, 0}, {2, 0, 0}, {3, 0, 0}}, true}})
	{
		const auto [m, error] = turn(p, closed);
		Expect(m.IsEmpty() && !error.empty(), std::string("revolve takes ") + name);
	}
	Expect(Take(Revolve(std::vector<dvec3>{{1, 0, 0}, {1, 1, 0}}, false, {}, {}, {}, {})).IsEmpty(),
		"an axis without a direction");
	const EditMesh vase = turn({{0, 0, 0}, {1, 0, 0}, {1, 2, 0}, {0, 2, 0}}, false).first;
	std::set<uint32_t> smooth, groups;
	for (const auto& t : vase.Triangles)
	{
		smooth.insert(t.Smooth);
		groups.insert(t.Group);
	}
	Expect(smooth.size() == 2 && groups.size() == 3, "a turned cylinder is round at its side and flat at its ends");
}

// --- lines ---
Spline LineThrough(const std::vector<dvec3>& p, bool closed, double pull = 0)
{
	Spline s;
	s.IsClosed = closed;
	for (size_t i = 0; i < p.size(); i++)
	{
		const dvec3 d = pull > 0 && (closed || (i && i + 1 < p.size()))
							? (p[(i + 1) % p.size()] - p[(i + p.size() - 1) % p.size()]) * (pull / 2)
							: dvec3{};
		s.Knots.push_back({p[i], -d, d, pull == 0});
	}
	return s;
}
void Lines()
{
	using I = FillKind;
	for (int k = 0; k < Times(300); k++)
	{
		const bool closed = AnyInt(0, 1), straight = AnyInt(0, 1);
		std::vector<dvec3> p;
		const int n = AnyInt(closed ? 4 : 2, 8);
		for (int i = 0; i < n; i++)
			closed ? p.push_back({6 * std::cos(2 * Pi * i / n) + Any(-1, 1), Any(-1, 1),
						 6 * std::sin(2 * Pi * i / n) + Any(-1, 1)})
				   : p.push_back({i * 3., Any(-1, 1), Any(-1.5, 1.5)});
		const Spline s = LineThrough(p, closed, straight ? 0 : 0.33);
		const auto points = LineOf(s, 0.01);
		double long_ = 0;
		for (size_t i = 0; i + !closed < points.size(); i++)
			long_ += glm::length(points[(i + 1) % points.size()] - points[i]);
		const double radius = Any(0.03, 0.3);
		const int sides = AnyInt(3, 16);
		std::string error;
		Look("tube",
			std::format(
				"#{} {} points closed {} straight {} radius {:.2f} sides {}", k, n, closed, straight, radius, sides),
			Take(Fill(std::array{s}, {.Kind = I::Tube, .Radius = radius, .Sides = sides},
					 {FaceKind(AnyInt(0, 2)), PivotKind::Base, 1, 0}),
				&error),
			[&](const EditMesh& m)
			{
				const auto f = Faults(m, true, 1, 0);
				return !f.empty() ? f
					   : Near(VolumeOf(m), Ngon(radius, sides) * long_, 0.03)
						   ? ""
						   : std::format(
								 "volume {:.5g}, not {:.5g} {}", VolumeOf(m), Ngon(radius, sides) * long_, error);
			});
		Look("ribbon", std::format("#{} {} points closed {} straight {} radius {:.2f}", k, n, closed, straight, radius),
			Take(Fill(std::array{s}, {.Kind = I::Ribbon, .Radius = radius}, {}), &error),
			[&](const EditMesh& m)
			{
				const auto f = Faults(m, false, 1, 0);
				return !f.empty() ? f
					   : Near(Modelling::AreaOf(m), 2 * radius * long_, 0.06)
						   ? ""
						   : std::format("area {:.5g}, not {:.5g}", Modelling::AreaOf(m), 2 * radius * long_);
			});
	}
	// On any plane, with one in another, and an island in that.
	for (int k = 0; k < Times(200); k++)
	{
		const dvec3 up = Direction({Any(-1, 1), Any(-1, 1), Any(-1, 1)}),
					a = Direction(glm::cross(up, {0.1, 0.9, 0.4})), b = glm::cross(up, a),
					at{Any(-5, 5), Any(-5, 5), Any(-5, 5)};
		std::vector<Spline> all;
		double area = 0;
		for (int i = 0; i < 3; i++)
		{
			std::vector<dvec3> p;
			std::vector<dvec2> flat = Star({},
				i == 0   ? 5
				: i == 1 ? 2
						 : 0.5,
				i == 0   ? 8
				: i == 1 ? 3
						 : 0.9,
				AnyInt(8, 16));
			for (const dvec2& f : flat)
				p.push_back(at + a * f.x + b * f.y);
			all.push_back(LineThrough(p, true));
			area += AreaOf(flat) * (i == 1 ? -1 : 1);
		}
		std::shuffle(all.begin(), all.end(), dice);
		const double thick = k % 4 ? Any(0.1, 2) : 0;
		std::string error;
		Look("fill", std::format("#{}", k), Take(Fill(all, {.Thickness = thick}, {}), &error),
			[&](const EditMesh& m)
			{
				const auto f = Faults(m, thick > 0, 1, 1.3);
				const double is = thick > 0 ? VolumeOf(m) / thick : Modelling::AreaOf(m);
				return !f.empty()             ? f + error
					   : Near(is, area, 1e-4) ? error
											  : std::format("area {:.6g}, not {:.6g} {}", is, area, error);
			});
	}
	std::string error;
	Expect(Take(Fill({}, {}, {}), &error).IsEmpty() && !error.empty(), "no lines");
	error.clear();
	Expect(
		Take(Fill(std::array{LineThrough({{0, 0, 0}, {1, 0, 0}}, false)}, {}, {}), &error).IsEmpty() && !error.empty(),
		"an open line has no inside");
	error.clear();
	Expect(!Take(Fill(std::array{LineThrough({{0, 0, 0}, {2, 1, 0}, {2, 0, 2}, {0, 0.5, 2}}, true)}, {.Thickness = 0.2},
					 {}),
			   &error)
				   .IsEmpty() &&
			   !error.empty(),
		"one that is not flat is filled, with a remark");
	error.clear();
	Expect(Take(Fill(std::array{LineThrough({{1, 1, 1}}, true)}, {.Kind = I::Tube}, {}), &error).IsEmpty() &&
			   !error.empty(),
		"a line of one point");
	Expect(
		Take(Fill(std::array{LineThrough({{0, 0, 0}, {1, 0, 0}}, false)}, {.Kind = I::Tube, .Radius = 0}, {}), &error)
			.IsEmpty(),
		"a tube without a radius");

	// The borders of the forms.
	const auto count = [](const EditMesh& m, LineOptions how = {}, std::vector<uint32_t> groups = {})
	{
		const auto all = LinesOf(m, how, groups);
		size_t knots = 0, closed = 0;
		for (const auto& s : all)
		{
			knots += s.Knots.size();
			closed += s.IsClosed;
		}
		return std::array{all.size(), closed, knots};
	};
	const EditMesh box = Make(Form::Box, std::vector<double>{1, 1, 1, 3, 3, 3}), can = Make(Form::Cylinder, {}),
				   disc = Make(Form::Disc, std::vector<double>{1, 12, 2, 0.5});
	Expect(count(box) == std::array<size_t, 3>{12, 0, 24}, "a box has twelve edges");
	Expect(count(box, {}, {2}) == std::array<size_t, 3>{1, 1, 4}, "a box's top has one line with four corners");
	Expect(count(can) == std::array<size_t, 3>{2, 2, 32}, "a cylinder has two edges");
	Expect(count(disc) == std::array<size_t, 3>{2, 2, 24} && count(disc, {.Open = false})[0] == 0,
		"a disc with a hole has two");
}
} // namespace

TEST_CASE("Forms have the measures that were asked for")
{
	Forms();
}
TEST_CASE("Outlines are extruded")
{
	Outlines();
}
TEST_CASE("Paths are extruded")
{
	Paths();
}
TEST_CASE("Outlines are turned round an axis")
{
	Turned();
}
TEST_CASE("Lines are filled, and taken from meshes")
{
	Lines();
}

// Compilers work out arguments in different orders. Nothing of that may be seen in a mesh: a file would change by
// itself.
TEST_CASE("Every build makes the same mesh")
{
	std::vector<std::pair<std::string, EditMesh>> all;
	for (int f = 0; f < int(Form::Count); f++)
		all.emplace_back(std::format("form {}", f), Make(Form(f), StandardOf(Form(f))));
	const std::vector<dvec2> bent{{0, 0}, {2, 0}, {2, 2}, {4, 2}};
	const PathOptions look{.Width = 0.3, .Height = 1, .Corners = PathCorners::Round};
	all.emplace_back("wall", ExtrudePath(bent, look, {})->Mesh);
	PathOptions rising = look;
	rising.Rise = 1;
	all.emplace_back("ramp", ExtrudePath(bent, rising, {})->Mesh);
	all.emplace_back("plate", Extrude({{{0, 0}, {3, 0}, {3, 2}, {0, 2}}, {{{1, 0.5}, {2, 0.5}, {2, 1}}}}, 1, {})->Mesh);
	all.emplace_back(
		"vase", Revolve(std::vector<dvec3>{{1, 0, 0}, {2, 1, 0}, {1, 2, 0}}, false, {}, {0, 1, 0}, {}, {})->Mesh);
	for (const auto& [name, mesh] : all)
	{
		INFO(name);
		// The points are numbered as the triangles come to them, and none is left over.
		uint32_t next = 0;
		bool isInOrder = !mesh.Triangles.empty();
		for (const EditTriangle& triangle : mesh.Triangles)
			for (const uint32_t point : triangle.At)
			{
				isInOrder = isInOrder && point <= next;
				next += point == next;
			}
		CHECK(isInOrder);
		CHECK_EQ(next, mesh.Points.size());
	}

	// A wall's picture begins where the path does, at its right.
	const EditMesh& wall = all[size_t(Form::Count)].second;
	double least = 1e9;
	dvec3 begin{0.0};
	for (const EditTriangle& triangle : wall.Triangles)
		if (std::abs(NormalOf(wall, triangle).y) < 0.5)
			for (int k = 0; k < 3; k++)
				if (triangle.Uv[k].x < least)
				{
					least = triangle.Uv[k].x;
					begin = wall.Points[triangle.At[k]];
				}
	CHECK_EQ(least, 0);
	CHECK_LT(glm::length(dvec3(begin.x, 0, begin.z) - dvec3(0, 0, 0.15)), 1e-6);
}

TEST_CASE("These checks notice what is damaged")
{
	isDamaging = true;
	unseen = 0;
	Forms();
	Outlines();
	Paths();
	Turned();
	Lines();
	isDamaging = false;
	CHECK_EQ(unseen, 0);
}

TEST_SUITE_END();
