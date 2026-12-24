#pragma once
// Where a grid of cubes stands, how large its cells are, and which of them are chosen. Nothing of a window in here.
#include "Editor/Modelling/CubeGrid.h"

namespace Engine::Editor::Modelling
{

// Chosen cells. They are counted in cells of their own, so that they stay where they are whatever size the grid's have
// now.
struct CellChoice
{
	Patch Cells, First; // First: those a click began with, for the choice to be spanned from.
	Grid Own;           // These cells as they lie in the grid: `At` goes along its axes, from its origin.

	Grid On(const Grid& grid) const; // What they are counted in, in the world.
	bool operator==(const CellChoice&) const = default;
};
// Cells that are counted on the grid `on`, for this one. Where they do not lie on its cells they are counted in the
// largest smaller ones that they do lie on and that its own are made of. None: there are no such cells.
std::optional<CellChoice> ChoiceOn(const Grid& grid, const Patch& cells, const Patch& first, const Grid& on);
CellChoice Slid(CellChoice choice, const Grid& grid, double metres); // Along the way it looks.
// The same cells on another grid, only if their corners are corners there too.
std::optional<Patch> Kept(const Patch& cells, const Grid& from, const Grid& to);

// The grid moved along the cells' normal, by less than a cell, until one of its planes lies there. Both are turned
// alike.
Grid Levelled(Grid grid, const Patch& cells, const Grid& on);
// The same for a surface; one that slants leaves it as it is.
Grid Fitted(const Grid& grid, const dvec3& at, const dvec3& normal);
// The grid turned so that one of its axes stands on a surface, with its origin at the corner of its cells that is
// nearest to that point.
Grid Seated(const Grid& grid, const dvec3& at, const dvec3& normal);
// The grid that a mesh stands on: turned as it is, with cells that begin at the lower corner of the box round it. Where
// none of its faces lies there, they end at its largest.
Grid GridOf(const EditMesh& mesh, const dmat4& place, const Grid& like);

Grid Sized(Grid grid, int by);              // The next larger or smaller cells; the same if there are none.
Grid WithSizes(Grid grid, bool isDoubling); // The other row of sizes, with the cell nearest to the one it had.
// Of a grid whose first two axes look that way, as nearly as they are square to each other.
std::array<double, 4> TurnOf(const dvec3& x, const dvec3& y);

} // namespace Engine::Editor::Modelling
