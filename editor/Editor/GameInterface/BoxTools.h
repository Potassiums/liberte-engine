#pragma once
// The thinking behind the paper on which interfaces are made: what a click takes, what becomes of a Box whose handle
// is pulled, at which lines one stops, and where in a row something goes. Everything is in units of the Canvas. Nothing
// here knows of a window.
#include "Editor/GameInterface/InterfaceMap.h"

#include <span>
#include <unordered_set>

namespace Engine::Editor
{

// Its eye in the outliner is closed, or that of something it lies in.
bool IsHiddenForWork(const World& world, const std::unordered_set<EntityId>& hidden, Entity entity);

// Leaves out what is hidden in the editor, and shows what is not shown for as long as it or something in it is
// selected: a menu that waits for its button has to be made as well.
void ShowForWork(InterfaceLayout& layout, const World& world, const std::unordered_set<EntityId>& hidden,
	std::span<const Entity> selected);

// The one of its own, or the one that is written on it, as on a button. Null: there is none.
EntityId LabelOf(const World& world, Entity box);

// The Boxes at a point, from the outermost to the one on top. One in which there is nothing to see counts unless it
// reaches over the whole Canvas, where it would be in the way of everything.
std::vector<Entity> BoxesAt(const InterfaceMap::Sheet& sheet, vec2 point);
// Which of them a click takes: the outermost, or what lies beside something selected or beside what that lies in.
Entity TakenOf(const World& world, std::span<const Entity> boxes, std::span<const Entity> selected);

// Something new goes into this one, or, if they are moved, what is picked. None: right on the Canvas. One that reaches
// over the whole Canvas with nothing to see takes only what belongs to it already, or what is made while it is in use.
Entity HolderAt(
	const World& world, const InterfaceMap::Sheet& sheet, vec2 point, std::span<const Entity> picked, bool areMoved);

// Something over what stands in a Stack goes between that and its neighbour if it is near the edge of it, and into it
// if not. What comes out of the same Stack only changes places in there: nobody wants a button in a button.
Entity OutOfStack(
	const World& world, const InterfaceMap& map, Entity holder, vec2 point, std::span<const Entity> moved);

// --- sizes ---

// A handle is -1, 0 or 1 in each direction: {1, 0} is the middle of the right edge.
struct BoxPull
{
	ivec2 Side{0};
	vec2 By{0.0f};
	bool KeepsShape = false;
	bool IsFromMiddle = false; // Else the other side stays where it is.
	bool IsWhole = false;      // Its size comes out in whole units.
};
struct PulledBox // As it was when that began.
{
	BoxSpot Spot;
	FlatPlace Room; // What it lies in, on the Canvas,
	FlatPlace Own;  // and it itself.
	vec2 Pivot{0.5f};
};
PulledBox PulledFrom(const World& world, const InterfaceMap& map, Entity box);
BoxSpot Pulled(const PulledBox& box, const BoxPull& pull); // Also one that is turned.
// Several at once, by the frame around all of them.
BoxSpot Pulled(const BoxSpot& spot, const BoxSpot& around, const BoxSpot& now);
BoxSpot PulledFrame(const BoxSpot& around, const BoxPull& pull);

// --- lines ---

struct BoxGuide // Two or more lie on it.
{
	int Axis = 0; // 0: it stands at x = At, 1: it lies at y = At.
	float At = 0;
	float From = 0;
	float To = 0;
};

class BoxGuides
{
public:
	void Clear() { m_Boxes.clear(), m_Grid = 0; }
	void Add(const BoxSpot& box) { m_Boxes.push_back(box); } // Something whose edges and middle count.
	void SetGrid(float step) { m_Grid = step; }              // Lines so far apart, from 0 on. 0: there is none.

	// How much further something has to go to be in line with one of them, in each direction for itself; 0 where none
	// is closer than `reach`. There it goes on to the nearest line of the grid, however far that is: with its upper
	// left corner, or with the edge that is pulled. `side`: the handle it is pulled by. None: all of it is moved.
	vec2 Snap(const BoxSpot& box, ivec2 side, float reach) const;
	std::vector<BoxGuide> Touched(const BoxSpot& box, ivec2 side) const; // Those on which it lies now. Not the grid's.

private:
	std::vector<BoxSpot> m_Boxes;
	float m_Grid = 0;
};

// --- rows and columns ---

struct StackSlot
{
	int Index = 0;             // For Entity.Reparent: how many stand before it.
	vec2 From{0.0f}, To{0.0f}; // A line where it would go.
};
StackSlot SlotIn(const World& world, const InterfaceMap& map, Entity stack, vec2 point, std::span<const Entity> moved);

} // namespace Engine::Editor
