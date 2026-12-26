#pragma once
// What canvases with nodes on them are made of: which part of the paper is seen, how dots, wires and nodes are drawn,
// and the small map of all of it in the corner. Nothing here knows what the nodes are for.
#include "Editor/Window/Theme.h"

#include <span>

namespace Engine::Editor::Ui
{

inline constexpr ImU32 s_CanvasGround = IM_COL32(20, 21, 22, 255), s_NodeBody = IM_COL32(40, 42, 45, 255);
inline constexpr ImU32 s_LineColor = IM_COL32(255, 92, 160, 255); // Of what is in line, and how far apart things are.
inline constexpr float s_NodePadding = 12, s_NodeRounding = 5;    // Points at 100 %.

// Places on the paper are in points at 100 %, those on the screen in pixels.
struct Paper
{
	ImVec2 Low{}, High{}; // On the screen.
	ImVec2 Corner{};      // What lies in the upper left corner.
	float Unit = 1;       // Pixels to a point: the zoom times the theme's scale.

	ImVec2 ToScreen(float x, float y) const { return {Low.x + (x - Corner.x) * Unit, Low.y + (y - Corner.y) * Unit}; }
	ImVec2 ToPaper(ImVec2 screen) const
	{
		return {Corner.x + (screen.x - Low.x) / Unit, Corner.y + (screen.y - Low.y) / Unit};
	}
};

float ZoomStep(float zoom, int by); // The next larger or smaller size.
float ZoomThatFits(float zoom);     // The largest size that is no larger than this, nor than 100 %.
void DrawDots(ImDrawList* list, const Paper& paper, float step); // Fewer where they would come close to each other.
void DrawBox(ImDrawList* list, ImVec2 a, ImVec2 b);              // Around what a drag selects.

float DistanceOf(ImVec2 a, ImVec2 b);

// The points of a wire from an output to an input, good until the next call.
std::span<const ImVec2> WireLine(ImVec2 from, ImVec2 to, float unit);
float DistanceTo(std::span<const ImVec2> line, ImVec2 point);
// How far from `low` a line comes into the box. Below 0: it does not.
float EntersBox(std::span<const ImVec2> line, ImVec2 low, ImVec2 high);
bool AreCrossing(std::span<const ImVec2> line, std::span<const ImVec2> other);
// `points`: how thick it is at 100 %.
void DrawWire(ImDrawList* list, std::span<const ImVec2> line, ImU32 from, ImU32 to, float unit, bool isBright,
	float points = 2.6f);

void DrawSocket(ImDrawList* list, ImVec2 at, float radius, float unit, ImU32 color, bool isHot);
void DrawNodePlate(ImDrawList* list, ImVec2 low, ImVec2 high, float title, float unit, ImU32 tint, bool isFolded);

struct MapBox
{
	ImVec2 Low{}, High{}; // On the paper.
	ImU32 Color = 0;
};
// In the lower right corner. True while the mouse brings another part into the middle: then `corner` is that of it.
// `place`: what it covers of the screen. `isBusy`: the mouse is in the middle of something else.
// `below`: so many pixels are left free under it.
bool DrawMinimap(
	const Paper& paper, std::span<const MapBox> boxes, bool isBusy, ImVec2& corner, ImVec4& place, float below = 0);

} // namespace Engine::Editor::Ui
