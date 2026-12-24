#pragma once
// CubeGrid: a grid of cubes that stands anywhere in the scene. One marks cells on one of its planes and pulls them out
// (the body grows by these cubes) or pushes them in (it loses them); in the corner mode only some corners go: ramps.
#include "Editor/Modelling/MeshTools.h"

namespace Engine::Editor::Modelling
{

struct Grid
{
	dvec3 At{0.0};                          // Its origin.
	std::array<double, 4> Turn{0, 0, 0, 1}; // A quaternion: x, y, z, w.
	double Base = 0.03125;                  // Metres: the smallest cell.
	int Power = 5;                          // How often that is doubled: 1 m.
	// Else the cells go in the steps 1, 2, 5, 10, 20, 50 ... of a centimetre, and Power counts them.
	bool IsDoubling = true;
	static constexpr int Powers = 11; // 0 to 10.

	double Cell() const;
	dvec3 ToWorld(const dvec3& cells) const; // From cells to metres.
	dvec3 ToCells(const dvec3& world) const;
	dvec3 Axis(int i) const; // One metre long.
	bool operator==(const Grid&) const = default;
};

// Cells side by side on one plane of the grid, seen from one side. u and v are the two axes that follow: (Axis + 1) % 3
// and (Axis + 2) % 3.
struct Patch
{
	int Axis = 1;
	bool Positive = true;                      // It looks along the axis.
	int64_t Plane = 0;                         // In cells.
	std::array<int64_t, 2> Lo{0, 0}, Hi{1, 1}; // Lo < Hi
	bool operator==(const Patch&) const = default;
};
dvec3 NormalOf(const Grid& grid, const Patch& p);
std::array<dvec3, 4> CornersOf(const Grid& grid, const Patch& p); // (lo, lo) (hi, lo) (hi, hi) (lo, hi) of u and v.

// Which side of what was hit is meant: the cube before or behind the surface, by the surface's own normal or by who
// looks.
enum class Facing : uint8_t
{
	OutByFace,
	InByFace,
	OutByView,
	InByView,
};
// The cell at a point of a surface: on the grid's plane that lies nearest to it, square to the axis nearest to the
// normal.
Patch CellAt(const Grid& grid, const dvec3& at, const dvec3& normal, const dvec3& way, Facing facing, double tolerance);
// The cell of the same plane a way goes through; none: it runs beside it.
std::optional<Patch> CellOn(const Grid& grid, const Patch& plane, const dvec3& from, const dvec3& way);
Patch Spanned(const Patch& a, const Patch& b); // Both, and all between. If they do not lie on one plane: b.
Patch Slid(Patch p, int64_t steps);            // Along the way it looks.
Patch Flipped(Patch p);                        // The same place, seen from the other side.
// Another cell size: the cells there that cover it, at least one.
Patch OnGrid(const Patch& p, const Grid& from, const Grid& to);

struct PushOptions
{
	int64_t Steps = 1; // Above 0 it is pulled out and the body grows; below 0 it is pushed in and the body loses that.
	bool ByCorners = false; // The corners each go their own way instead, counted as in CornersOf: all out, or all in.
	std::array<int64_t, 4> Corners{};
	bool Crosswise = false; // A face that is not flat is folded along the other diagonal.
	bool KeepSides = true;  // A side that goes on in the plane of a face beside it stays one face with it.
	double UvMetres = 1;
	uint16_t Material = 0;
	double Step = 0; // Metres that a step goes; 0: a cell of the grid.
};
// The body of cubes itself, closed: to show what will come.
EditMesh Cubes(const Grid& grid, const Patch& p, const PushOptions& how);
// Does it to a mesh that is in the world's metres, and returns whether that changed it: where there is nothing, nothing
// can be pushed in. An empty mesh begins with the cubes themselves.
Result<bool> Push(EditMesh& mesh, const Grid& grid, const Patch& p, const PushOptions& how);

} // namespace Engine::Editor::Modelling
