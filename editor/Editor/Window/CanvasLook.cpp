#include "Editor/Window/CanvasLook.h"

#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_Zooms[] = {
	0.2f, 0.25f, 0.3f, 0.35f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1, 1.15f, 1.3f, 1.5f, 1.75f, 2};

bool AreCrossing(ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d)
{
	const auto side = [](ImVec2 p, ImVec2 q, ImVec2 r)
	{ return (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x); };
	return side(a, b, c) * side(a, b, d) < 0 && side(c, d, a) * side(c, d, b) < 0;
}

// A line whose colour goes from one to the other, with soft edges.
void DrawStrip(ImDrawList* list, std::span<const ImVec2> line, ImU32 from, ImU32 to, float width)
{
	const float half = std::max(0.0f, width / 2 - 0.5f);
	const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
	const int count = static_cast<int>(line.size());
	list->PrimReserve((count - 1) * 18, count * 4);
	const unsigned first = list->_VtxCurrentIdx;
	for (int i = 0; i < count; i++)
	{
		const ImVec2 at = line[static_cast<size_t>(i)], before = line[static_cast<size_t>(std::max(0, i - 1))],
					 after = line[static_cast<size_t>(std::min(count - 1, i + 1))];
		const float length = std::max(DistanceOf(before, after), 0.001f);
		const ImVec2 aside(-(after.y - before.y) / length, (after.x - before.x) / length);
		const ImU32 color = Mixed(from, to, static_cast<float>(i) / static_cast<float>(count - 1)),
					none = color & ~IM_COL32_A_MASK;
		for (const auto& [away, ink] : {std::pair(-half - 1, none), {-half, color}, {half, color}, {half + 1, none}})
			list->PrimWriteVtx({at.x + aside.x * away, at.y + aside.y * away}, white, ink);
		if (i + 1 == count)
			break;
		for (unsigned k = 0; k < 3; k++)
		{
			const unsigned here = first + static_cast<unsigned>(i) * 4 + k, next = here + 4;
			for (const unsigned corner : {here, here + 1, next + 1, here, next + 1, next})
				list->PrimWriteIdx(static_cast<ImDrawIdx>(corner));
		}
	}
}

} // namespace

float ZoomStep(float zoom, int by)
{
	const auto closest = std::ranges::min_element(s_Zooms, {}, [&](float one) { return std::abs(one - zoom); });
	int at = static_cast<int>(closest - std::begin(s_Zooms));
	if (by > 0 && *closest > zoom + 0.001f)
		by--;
	if (by < 0 && *closest < zoom - 0.001f)
		by++;
	at = std::clamp(at + by, 0, static_cast<int>(std::size(s_Zooms)) - 1);
	return s_Zooms[at];
}

float ZoomThatFits(float zoom)
{
	float fits = s_Zooms[0];
	for (const float one : s_Zooms)
		if (one <= std::min(zoom, 1.0f))
			fits = one;
	return fits;
}

void DrawDots(ImDrawList* list, const Paper& paper, float step)
{
	step = std::max(5.0f, step);
	while (step * paper.Unit < Pixels(13))
		step *= 2;
	const float size = std::max(1.0f, std::floor(ThemeScale() * 1.25f));
	const ImVec2 end = paper.ToPaper(paper.High);
	const auto isFifth = [&](float at) { return std::fmod(std::abs(std::round(at / step)), 5.0f) == 0; };
	for (float y = std::ceil(paper.Corner.y / step) * step; y < end.y; y += step)
		for (float x = std::ceil(paper.Corner.x / step) * step; x < end.x; x += step)
		{
			const ImVec2 at = paper.ToScreen(x, y), low(std::floor(at.x), std::floor(at.y));
			list->AddRectFilled(low, {low.x + size, low.y + size},
				isFifth(x) && isFifth(y) ? IM_COL32(84, 88, 94, 255) : IM_COL32(48, 51, 54, 255));
		}
}

void DrawBox(ImDrawList* list, ImVec2 a, ImVec2 b)
{
	const ImVec2 low = ImMin(a, b), high = ImMax(a, b);
	list->AddRectFilled(low, high, Fade(s_Colors.Accent, 0.12f));
	list->AddRect(low, high, s_Colors.Accent, 0, 1);
}

float DistanceOf(ImVec2 a, ImVec2 b)
{
	return std::hypot(a.x - b.x, a.y - b.y);
}

std::span<const ImVec2> WireLine(ImVec2 from, ImVec2 to, float unit)
{
	static std::vector<ImVec2> points; // Used again, for there are hundreds of wires in every picture.
	points.clear();
	const float across = std::abs(to.x - from.x), distance = DistanceOf(from, to),
				reach = std::max(std::min(across * 0.5f, 150 * unit), std::min(46 * unit, distance * 0.45f));
	const int count = std::clamp(static_cast<int>(distance / 9), 10, 56);
	for (int i = 0; i <= count; i++)
		points.push_back(ImBezierCubicCalc(from, {from.x + reach, from.y}, {to.x - reach, to.y}, to,
			static_cast<float>(i) / static_cast<float>(count)));
	return points;
}

float DistanceTo(std::span<const ImVec2> line, ImVec2 point)
{
	float closest = FLT_MAX;
	for (size_t i = 0; i + 1 < line.size(); i++)
		closest = std::min(closest, DistanceOf(point, ImLineClosestPoint(line[i], line[i + 1], point)));
	return closest;
}

float EntersBox(std::span<const ImVec2> line, ImVec2 low, ImVec2 high)
{
	float nearest = -1;
	for (size_t i = 0; i + 1 < line.size(); i++)
	{
		const ImVec2 at = line[i], way(line[i + 1].x - at.x, line[i + 1].y - at.y);
		float begin = 0, end = 1; // Between them this piece is inside.
		const auto cut = [&](float from, float along, float least, float most)
		{
			if (std::abs(along) < 1e-5f)
				return from >= least && from <= most;
			const float one = (least - from) / along, other = (most - from) / along;
			begin = std::max(begin, std::min(one, other));
			end = std::min(end, std::max(one, other));
			return begin <= end;
		};
		if (!cut(at.x, way.x, low.x, high.x) || !cut(at.y, way.y, low.y, high.y))
			continue;
		const float distance = DistanceOf(low, {at.x + way.x * begin, at.y + way.y * begin});
		if (nearest < 0 || distance < nearest)
			nearest = distance;
	}
	return nearest;
}

bool AreCrossing(std::span<const ImVec2> line, std::span<const ImVec2> other)
{
	for (size_t i = 0; i + 1 < line.size(); i++)
		for (size_t k = 0; k + 1 < other.size(); k++)
			if (AreCrossing(line[i], line[i + 1], other[k], other[k + 1]))
				return true;
	return false;
}

void DrawWire(
	ImDrawList* list, std::span<const ImVec2> line, ImU32 from, ImU32 to, float unit, bool isBright, float points)
{
	constexpr ImU32 shade = IM_COL32(8, 8, 9, 170);
	const float width = std::max(1.5f, points * unit);
	const auto lit = [&](ImU32 color) { return isBright ? Mixed(color, s_Colors.Bright, 0.45f) : color; };
	DrawStrip(list, line, shade, shade, width + std::max(1.5f, 2.2f * unit));
	DrawStrip(list, line, lit(from), lit(to), width);
}

void DrawSocket(ImDrawList* list, ImVec2 at, float radius, float unit, ImU32 color, bool isHot)
{
	list->AddCircleFilled(at, radius + 1, IM_COL32(8, 8, 9, 255));
	list->AddCircleFilled(at, isHot ? radius + unit : radius, isHot ? Mixed(color, s_Colors.Bright, 0.35f) : color);
	if (isHot)
		list->AddCircle(at, radius + 2 * unit, s_Colors.Bright, 0, std::max(1.0f, 1.5f * unit));
}

void DrawNodePlate(ImDrawList* list, ImVec2 low, ImVec2 high, float title, float unit, ImU32 tint, bool isFolded)
{
	const float rounding = s_NodeRounding * unit;
	list->AddRectFilled({low.x - 1, low.y}, {high.x + 1, high.y + 2}, IM_COL32(0, 0, 0, 70), rounding + 1);
	list->AddRectFilled(low, high, s_NodeBody, rounding);
	list->AddRectFilled(
		low, {high.x, low.y + title}, tint, rounding, isFolded ? ImDrawFlags_RoundAll : ImDrawFlags_RoundTop);
}

bool DrawMinimap(
	const Paper& paper, std::span<const MapBox> boxes, bool isBusy, ImVec2& corner, ImVec4& place, float below)
{
	ImVec2 least(FLT_MAX, FLT_MAX), most(-FLT_MAX, -FLT_MAX);
	for (const MapBox& box : boxes)
	{
		least = ImMin(least, box.Low);
		most = ImMax(most, box.High);
	}
	constexpr float around = 40;
	const ImVec2 size(Pixels(176), Pixels(104)), high(paper.High.x - Pixels(10), paper.High.y - Pixels(10) - below),
		low(high.x - size.x, high.y - size.y);
	const float scale = std::min(
		(size.x - Pixels(8)) / (most.x - least.x + 2 * around), (size.y - Pixels(8)) / (most.y - least.y + 2 * around));
	const ImVec2 origin(
		(low.x + high.x) / 2 - (least.x + most.x) / 2 * scale, (low.y + high.y) / 2 - (least.y + most.y) / 2 * scale);
	const auto onMap = [&](ImVec2 at) { return ImVec2(origin.x + at.x * scale, origin.y + at.y * scale); };

	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRectFilled(low, high, IM_COL32(14, 15, 16, 225), Pixels(5));
	list->PushClipRect(low, high, true);
	for (const MapBox& box : boxes)
	{
		const ImVec2 from = onMap(box.Low), to = onMap(box.High);
		list->AddRectFilled(from, {std::max(from.x + 2, to.x), std::max(from.y + 2, to.y)}, box.Color, Pixels(2));
	}
	const ImVec2 end = paper.ToPaper(paper.High), from = onMap(paper.Corner), to = onMap(end);
	list->AddRectFilled(from, to, IM_COL32(255, 255, 255, 14));
	list->AddRect(from, to, IM_COL32(255, 255, 255, 110), Pixels(2), 1);
	list->PopClipRect();
	list->AddRect(low, high, s_Colors.Edge, Pixels(5), 1);
	place = {low.x, low.y, high.x, high.y};

	ImGui::SetCursorScreenPos(low);
	ImGui::InvisibleButton("minimap", size);
	if (!ImGui::IsItemActive() || isBusy)
		return false;
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	corner = {(mouse.x - origin.x) / scale - (end.x - paper.Corner.x) / 2,
		(mouse.y - origin.y) / scale - (end.y - paper.Corner.y) / 2};
	return true;
}

} // namespace Engine::Editor::Ui
