#include "Editor/Modelling/GridPlace.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace Engine::Editor::Modelling
{

namespace
{

bool IsWhole(double x)
{
	return std::abs(x - std::round(x)) < 1e-6;
}

dvec3 Across(const dvec3& a, const dvec3& n) // The part of it that lies across n.
{
	return Direction(a - n * glm::dot(a, n));
}

int NearestAxis(const Grid& grid, const dvec3& way)
{
	int best = 0;
	for (int i = 1; i < 3; i++)
		if (std::abs(glm::dot(grid.Axis(i), way)) > std::abs(glm::dot(grid.Axis(best), way)) + 1e-6)
			best = i;
	return best;
}

} // namespace

// --- what is chosen ---

Grid CellChoice::On(const Grid& grid) const
{
	Grid on = Own;
	on.Turn = grid.Turn;
	on.At = grid.At + grid.Axis(0) * Own.At.x + grid.Axis(1) * Own.At.y + grid.Axis(2) * Own.At.z;
	return on;
}

std::optional<CellChoice> ChoiceOn(const Grid& grid, const Patch& cells, const Patch& first, const Grid& on)
{
	for (Grid smaller = grid; smaller.Power >= 0; smaller.Power--)
	{
		if (!IsWhole(grid.Cell() / smaller.Cell())) // 5 cm are not made of 2.
			continue;
		const std::optional<Patch> keptCells = Kept(cells, on, smaller), keptFirst = Kept(first, on, smaller);
		if (keptCells && keptFirst)
			return CellChoice{*keptCells, *keptFirst,
				{.Base = smaller.Base, .Power = smaller.Power, .IsDoubling = smaller.IsDoubling}};
	}
	return {};
}

CellChoice Slid(CellChoice choice, const Grid& grid, double metres)
{
	choice.Own.At[choice.Cells.Axis] += choice.Cells.Positive ? metres : -metres;
	return ChoiceOn(grid, choice.Cells, choice.First, choice.On(grid)).value_or(choice);
}

std::optional<Patch> Kept(const Patch& cells, const Grid& from, const Grid& to)
{
	const Patch there = OnGrid(cells, from, to);
	const std::array<dvec3, 4> before = CornersOf(from, cells), after = CornersOf(to, there);
	// As well as floats say where something stands, but not a noticeable part of a cell.
	const double near = std::min(to.Cell() * 1e-3, 1e-5 + glm::length(to.At) * 2.5e-7);
	for (size_t i = 0; i < 4; i++)
		if (glm::length(before[i] - after[i]) > near)
			return {};
	return there;
}

// --- where it stands ---

Grid Levelled(Grid grid, const Patch& cells, const Grid& on)
{
	const double plane = grid.ToCells(CornersOf(on, cells)[0])[cells.Axis];
	if (!IsWhole(plane))
		grid.At += grid.Axis(cells.Axis) * ((plane - std::round(plane)) * grid.Cell());
	return grid;
}

Grid Fitted(const Grid& grid, const dvec3& at, const dvec3& normal)
{
	const int axis = NearestAxis(grid, normal);
	if (std::abs(glm::dot(grid.Axis(axis), Direction(normal))) < 0.99)
		return grid;
	const double plane = grid.ToCells(at)[axis];
	Grid fitted = grid;
	fitted.At += grid.Axis(axis) * (std::round((plane - std::round(plane)) * grid.Cell() * 1000) / 1000);
	return fitted;
}

Grid Seated(const Grid& grid, const dvec3& at, const dvec3& normal)
{
	const dvec3 n = Direction(normal);
	Grid seated = grid;
	if (std::abs(glm::dot(grid.Axis(NearestAxis(grid, n)), n)) < 0.9999995) // 0.06 degrees.
	{
		dvec3 x{0.0}, y{0.0};
		if (std::abs(n.y) >= 0.7) // On a floor it keeps where its x looks; on a wall it stands level.
		{
			y = n.y < 0 ? -n : n;
			x = Across(std::abs(glm::dot(grid.Axis(0), y)) < 0.9 ? grid.Axis(0) : -grid.Axis(1), y);
		}
		else
		{
			const double byX = glm::dot(grid.Axis(0), n), byZ = glm::dot(grid.Axis(2), n);
			y = Across({0, 1, 0}, n);
			x = std::abs(byX) >= std::abs(byZ) ? (byX < 0 ? -n : n) : glm::cross(y, byZ < 0 ? -n : n);
		}
		seated.Turn = TurnOf(x, y);
	}
	const dvec3 corner = grid.ToWorld(glm::round(grid.ToCells(at)));
	seated.At = corner + n * (std::round(glm::dot(at - corner, n) * 1e4) / 1e4);
	return seated;
}

Grid GridOf(const EditMesh& mesh, const dmat4& place, const Grid& like)
{
	const dvec3 x(place[0]), y(place[1]);
	Grid grid = like;
	if (mesh.IsEmpty() || glm::length(glm::cross(Direction(x), Direction(y))) < 1e-3) // So flat that it has no axes.
		return grid;
	grid.Turn = TurnOf(x, y);
	grid.At = dvec3(place[3]);
	std::vector<dvec3> cells;
	Extent box;
	for (const dvec3& point : mesh.Points)
	{
		cells.push_back(grid.ToCells(dvec3(place * dvec4(point, 1))));
		box.Add(cells.back());
	}
	dvec3 from = box.Min;
	for (int axis = 0; axis < 3; axis++)
	{
		struct Plane
		{
			double Area = 0, At = 0;
		};
		std::map<int64_t, Plane> planes; // By where they lie within a cell.
		for (const EditTriangle& triangle : mesh.Triangles)
		{
			const dvec3& a = cells[triangle.At[0]];
			const dvec3 n = glm::cross(cells[triangle.At[1]] - a, cells[triangle.At[2]] - a);
			if (std::abs(n[axis]) < glm::length(n) * (1 - 1e-9))
				continue;
			Plane& plane = planes[std::llround((a[axis] - std::floor(a[axis])) * 1000) % 1000];
			plane.Area += std::abs(a[axis] - box.Min[axis]) < 1e-3 ? 1e300 : glm::length(n); // It begins there.
			plane.At = a[axis];
		}
		if (planes.empty())
			continue;
		const double at =
			std::ranges::max_element(planes, {}, [](const auto& plane) { return plane.second.Area; })->second.At;
		from[axis] = at - std::ceil(at - box.Min[axis] - 1e-3);
	}
	grid.At = grid.ToWorld(from);
	return grid;
}

// --- its cells and its turn ---

Grid Sized(Grid grid, int by)
{
	grid.Power = std::clamp(grid.Power + by, 0, Grid::Powers - 1);
	return grid;
}

Grid WithSizes(Grid grid, bool isDoubling)
{
	if (grid.IsDoubling == isDoubling)
		return grid;
	const double before = grid.Cell();
	const auto off = [&](const Grid& other) { return std::abs(std::log(other.Cell() / before)); };
	grid.IsDoubling = isDoubling;
	Grid best = grid;
	for (int power = 0; power < Grid::Powers; power++)
	{
		grid.Power = power;
		if (off(grid) < off(best))
			best = grid;
	}
	return best;
}

std::array<double, 4> TurnOf(const dvec3& along, const dvec3& up)
{
	const auto exact = [](dvec3 way) // What is a quarter turn but for a float's last digits is one.
	{
		for (int i = 0; i < 3; i++)
			if (std::abs(way[i] - std::round(way[i])) < 1e-6)
				way[i] = std::round(way[i]);
		return Direction(way);
	};
	const dvec3 x = exact(Direction(along)), y = exact(Across(up, x));
	const glm::dquat turn = glm::normalize(glm::quat_cast(dmat3(x, y, glm::cross(x, y))));
	return {turn.x, turn.y, turn.z, turn.w};
}

} // namespace Engine::Editor::Modelling
