#include "Editor/Window/GizmoLook.h"

#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Widgets.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float Pi = std::numbers::pi_v<float>;
// Shares of the handles' length.
constexpr float HeadFrom = 0.8f, HeadWidth = 0.062f, CubeHalf = 0.05f, MiddleHalf = 0.068f;
constexpr ImU32 Shadow = IM_COL32(0, 0, 0, 165); // Around everything, so that it is seen on its own colour too.
constexpr const char* s_AxisNames[] = {"X", "Y", "Z"};

ImU32 Darker(ImU32 color, float share)
{
	return (Mixed(color, IM_COL32(0, 0, 0, 255), share) & ~IM_COL32_A_MASK) | (color & IM_COL32_A_MASK);
}

ImU32 Lighter(ImU32 color, float share)
{
	return (Mixed(color, IM_COL32_WHITE, share) & ~IM_COL32_A_MASK) | (color & IM_COL32_A_MASK);
}

// The smallest outline around the points, clockwise on the screen as Dear ImGui wants it.
std::vector<ImVec2> HullOf(std::vector<ImVec2> points)
{
	std::ranges::sort(points, [](ImVec2 a, ImVec2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
	const auto turn = [](ImVec2 a, ImVec2 b, ImVec2 c)
	{ return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
	std::vector<ImVec2> hull;
	for (int half = 0; half < 2; half++)
	{
		const size_t start = hull.size();
		for (const ImVec2& point : points)
		{
			while (hull.size() >= start + 2 && turn(hull[hull.size() - 2], hull.back(), point) <= 0)
				hull.pop_back();
			hull.push_back(point);
		}
		if (!hull.empty())
			hull.pop_back();
		std::ranges::reverse(points);
	}
	return hull;
}

void FillHull(ImDrawList* list, const std::vector<ImVec2>& points, ImU32 color)
{
	if (const std::vector<ImVec2> hull = HullOf(points); hull.size() > 2)
		list->AddConvexPolyFilled(hull.data(), int(hull.size()), color);
}

// Without its soft edge: for sides that meet inside a shape that has one.
void FillSide(ImDrawList* list, const std::vector<ImVec2>& points, ImU32 color)
{
	const ImDrawFlags before = list->Flags;
	list->Flags &= ~ImDrawFlags_AAFill;
	FillHull(list, points, color);
	list->Flags = before;
}

class Painter
{
public:
	Painter(ImDrawList* list, const GizmoStand& stand, const ViewPicture& picture, const GizmoShow& show)
		: m_List(list),
		  m_Stand(stand),
		  m_Picture(picture),
		  m_Show(show),
		  m_Held(show.Drag ? show.Drag->Part() : GizmoPart::None),
		  m_Lit(show.Drag ? m_Held : show.Hot)
	{
	}

	std::optional<ImVec2> PointOf(vec3 place) const
	{
		const std::optional<vec2> point = m_Picture.PointOf(place);
		if (!point)
			return {};
		return ImVec2(m_Show.Corner.x + point->x, m_Show.Corner.y + point->y);
	}

	void DrawArrows() const;
	void DrawRings() const;
	void DrawCubes() const;
	void DrawTrail() const; // Where it came from, and the line it is moved along.

private:
	static GizmoPart PartOf(int axis, bool isSquare = false)
	{
		return static_cast<GizmoPart>(axis + (isSquare ? 4 : 1));
	}
	float ShownOf(GizmoPart part) const { return m_Stand.Shown[static_cast<size_t>(part)]; }
	vec3 AxisAt(int axis) const { return m_Stand.Place.Axes[static_cast<size_t>(axis)]; }
	vec3 Along(int axis, float share) const { return m_Stand.Place.At + AxisAt(axis) * (m_Stand.Size * share); }
	bool IsAway(GizmoPart part) const { return m_Held != GizmoPart::None && part != m_Held; } // Another one is pulled.
	ImU32 ColorOf(GizmoPart part, float strength = 1) const
	{
		const int number = static_cast<int>(part) - 1;
		ImU32 color = part == GizmoPart::All ? IM_COL32(225, 228, 232, 255) : s_Colors.Axis(number % 3);
		if (part == m_Lit)
			color = part == GizmoPart::All ? IM_COL32_WHITE : Lighter(color, 0.35f);
		return Fade(color, strength * (IsAway(part) ? 0.3f : 1));
	}
	// The axes, from the one that points away from the eye to the one that points at it.
	std::array<int, 3> FromBehind() const
	{
		const vec3 toEye = m_Picture.ToEye(m_Stand.Place.At);
		std::array order{0, 1, 2};
		std::ranges::sort(order, {}, [&](int axis) { return glm::dot(AxisAt(axis), toEye); });
		return order;
	}
	void DrawHead(int axis, ImU32 color, float strength) const;
	void DrawCube(vec3 middle, float half, ImU32 color, float strength) const;
	void DrawArc(const GizmoStand& stand, int axis, float from, float to, ImU32 color, float width, bool isWhole) const;
	void DrawSlice(int axis) const;

	ImDrawList* m_List;
	const GizmoStand& m_Stand;
	const ViewPicture& m_Picture;
	const GizmoShow& m_Show;
	GizmoPart m_Held;
	GizmoPart m_Lit;
};

// A cone: its outline, its open end where that is seen, and the side the light is on.
void Painter::DrawHead(int axis, ImU32 color, float strength) const
{
	const std::optional<ImVec2> tip = PointOf(Along(axis, 1));
	if (!tip)
		return;
	const vec3 toEye = m_Picture.ToEye(m_Stand.Place.At);
	const vec3 light = glm::normalize(toEye + vec3(-0.3f, 0.9f, 0.1f));
	const float width = HeadWidth * (PartOf(axis) == m_Lit ? 1.18f : 1.0f);
	std::vector<ImVec2> all{*tip}, end, lit{*tip};
	for (int i = 0; i < 24; i++)
	{
		const vec3 out = m_Stand.RingAt(axis, float(i) * Pi / 12);
		const std::optional<ImVec2> at = PointOf(Along(axis, HeadFrom) + out * (m_Stand.Size * width));
		if (!at)
			continue;
		all.push_back(*at);
		end.push_back(*at);
		if (glm::dot(out, light) > 0.35f)
			lit.push_back(*at);
	}
	const std::vector<ImVec2> outline = HullOf(all);
	if (outline.size() > 2)
		m_List->AddPolyline(outline.data(), int(outline.size()), Fade(Shadow, strength), Pixels(2), ImDrawFlags_Closed);
	FillHull(m_List, all, color);
	if (lit.size() > 2)
		FillSide(m_List, lit, Lighter(color, 0.2f));
	if (glm::dot(-AxisAt(axis), m_Picture.ToEye(Along(axis, HeadFrom))) > 0)
		FillHull(m_List, end, Darker(color, 0.35f));
}

void Painter::DrawArrows() const
{
	for (int i = 0; i < 3; i++) // The squares first: they lie below the arrows.
	{
		const GizmoPart part = PartOf(i, true);
		const float strength = ShownOf(part);
		if (strength < 0.02f)
			continue;
		std::vector<ImVec2> corners;
		for (const vec3& corner : m_Stand.Square(i))
			if (const std::optional<ImVec2> at = PointOf(corner))
				corners.push_back(*at);
		if (corners.size() < 4)
			continue;
		FillHull(m_List, corners, ColorOf(part, strength * (part == m_Lit ? 0.62f : 0.34f)));
		m_List->AddPolyline(corners.data(), 4, ColorOf(part, strength * 0.95f), Pixels(1.5f), ImDrawFlags_Closed);
	}
	for (const int i : FromBehind())
	{
		const GizmoPart part = PartOf(i);
		const float strength = ShownOf(part);
		const std::optional<ImVec2> from = PointOf(Along(i, GizmoStand::ArrowFrom)),
									to = PointOf(Along(i, HeadFrom + 0.02f));
		if (strength < 0.02f || !from || !to)
			continue;
		const float width = Pixels(part == m_Lit ? 4.2f : 3.2f), shadow = strength * (IsAway(part) ? 0.4f : 1);
		m_List->AddLine(*from, *to, Fade(Shadow, shadow), width + Pixels(2));
		m_List->AddLine(*from, *to, ColorOf(part, strength), width);
		DrawHead(i, ColorOf(part, strength), shadow);
	}
	const std::optional<ImVec2> middle = PointOf(m_Stand.Place.At);
	if (ShownOf(GizmoPart::All) > 0.5f && middle)
	{
		const float radius = Pixels(m_Lit == GizmoPart::All ? 6.0f : 4.6f);
		m_List->AddCircleFilled(*middle, radius + Pixels(1), Shadow);
		m_List->AddCircleFilled(*middle, radius, ColorOf(GizmoPart::All));
	}
}

void Painter::DrawArc(
	const GizmoStand& stand, int axis, float from, float to, ImU32 color, float width, bool isWhole) const
{
	const int parts = std::max(8, int(std::ceil(std::abs(to - from) / (2 * Pi) * 128)));
	std::vector<ImVec2> line;
	const auto flush = [&]
	{
		if (line.size() > 1)
			m_List->AddPolyline(line.data(), int(line.size()), color, width);
		line.clear();
	};
	for (int i = 0; i <= parts; i++)
	{
		const float angle = from + (to - from) * float(i) / float(parts);
		std::optional<ImVec2> at;
		if (isWhole || stand.IsRingSeen(axis, angle, m_Picture))
			at = PointOf(stand.Place.At + stand.RingAt(axis, angle) * (stand.Size * GizmoStand::Ring));
		if (at)
			line.push_back(*at);
		else
			flush();
	}
	flush();
}

void Painter::DrawRings() const
{
	std::array order{0, 1, 2};
	std::ranges::stable_sort(order, {}, [&](int axis) { return PartOf(axis) == m_Lit; });
	const vec3 toEye = m_Picture.ToEye(m_Stand.Place.At);
	for (const int i : order) // The far side.
		if (ShownOf(PartOf(i)) > 0 && m_Held == GizmoPart::None)
			DrawArc(m_Stand, i, 0, 2 * Pi, ColorOf(PartOf(i), 0.2f), Pixels(1.2f), true);
	for (const int i : order)
	{
		const GizmoPart part = PartOf(i);
		if (ShownOf(part) <= 0)
			continue;
		const float width = Pixels(part == m_Lit ? 4.2f : 3.0f);
		// Begun on the far side, so that the near half is one line.
		const float start =
			std::atan2(glm::dot(toEye, m_Stand.RingAt(i, Pi / 2)), glm::dot(toEye, m_Stand.RingAt(i, 0))) + Pi;
		const bool isWhole = m_Held == part;
		DrawArc(m_Stand, i, start, start + 2 * Pi, Fade(Shadow, IsAway(part) ? 0.4f : 1), width + Pixels(2), isWhole);
		DrawArc(m_Stand, i, start, start + 2 * Pi, ColorOf(part), width, isWhole);
	}
	if (m_Held >= GizmoPart::X && m_Held <= GizmoPart::Z)
		DrawSlice(static_cast<int>(m_Held) - 1);
}

// How far it is turned, from where it was grabbed. Counted along the axes it had then.
void Painter::DrawSlice(int axis) const
{
	const std::optional<ImVec2> middle = PointOf(m_Stand.Place.At);
	if (!middle)
		return;
	const GizmoStand& then = m_Show.Drag->Began();
	const float grabbed = m_Show.Drag->GrabbedAngle(), turned = glm::radians(m_Show.Drag->Change().Turn);
	const auto at = [&](float angle, float share)
	{ return PointOf(m_Stand.Place.At + then.RingAt(axis, angle) * (m_Stand.Size * share)); };
	if (m_Show.Step >= 5)
		for (int i = 0; i < int(360 / m_Show.Step + 0.5f); i++)
		{
			const float turn = float(i) * m_Show.Step, angle = grabbed + glm::radians(turn);
			const bool isMain = std::abs(std::remainder(turn, 45.0f)) < 0.01f;
			const std::optional<ImVec2> from = at(angle, GizmoStand::Ring + 0.035f),
										to = at(angle, GizmoStand::Ring + (isMain ? 0.13f : 0.085f));
			if (!from || !to)
				continue;
			m_List->AddLine(*from, *to, Shadow, Pixels(3.2f));
			m_List->AddLine(*from, *to, Fade(IM_COL32_WHITE, 0.9f), Pixels(1.5f));
		}
	const ImU32 color = Fade(Lighter(s_Colors.Axis(axis), 0.35f), 0.24f);
	const float slice = std::clamp(turned, -2 * Pi, 2 * Pi);
	const int parts = std::max(2, int(std::ceil(std::abs(slice) / (2 * Pi) * 96)));
	const ImDrawFlags before = m_List->Flags;
	m_List->Flags &= ~ImDrawFlags_AAFill; // So that the pieces meet without a seam.
	for (int i = 0; i < parts && slice != 0; i++)
	{
		const std::optional<ImVec2> a = at(grabbed + slice * float(i) / float(parts), GizmoStand::Ring),
									b = at(grabbed + slice * float(i + 1) / float(parts), GizmoStand::Ring);
		if (a && b)
			m_List->AddTriangleFilled(*middle, *a, *b, color);
	}
	m_List->Flags = before;
	if (const std::optional<ImVec2> from = at(grabbed, GizmoStand::Ring))
		m_List->AddLine(*middle, *from, Fade(IM_COL32_WHITE, 0.6f), Pixels(1.2f));
	if (const std::optional<ImVec2> to = at(grabbed + turned, GizmoStand::Ring))
	{
		m_List->AddLine(*middle, *to, IM_COL32_WHITE, Pixels(1.8f));
		m_List->AddCircleFilled(*to, Pixels(4), IM_COL32_WHITE);
	}
}

void Painter::DrawCube(vec3 middle, float half, ImU32 color, float strength) const
{
	std::vector<ImVec2> corners;
	for (int k = 0; k < 8; k++)
	{
		vec3 corner = middle;
		for (int axis = 0; axis < 3; axis++)
			corner += AxisAt(axis) * ((k >> axis & 1 ? half : -half) * m_Stand.Size);
		if (const std::optional<ImVec2> at = PointOf(corner))
			corners.push_back(*at);
	}
	if (corners.size() < 8)
		return;
	const std::vector<ImVec2> outline = HullOf(corners);
	if (outline.size() < 3)
		return;
	m_List->AddPolyline(outline.data(), int(outline.size()), Fade(Shadow, strength), Pixels(2.5f), ImDrawFlags_Closed);
	FillHull(m_List, corners, color);
	for (int axis = 0; axis < 3; axis++) // The three sides that are seen.
	{
		const bool isPositive = glm::dot(AxisAt(axis), m_Picture.ToEye(middle)) > 0;
		const vec3 out = AxisAt(axis) * (isPositive ? 1.0f : -1.0f);
		std::vector<ImVec2> side;
		for (int k = 0; k < 8; k++)
			if ((k >> axis & 1) == int(isPositive))
				side.push_back(corners[size_t(k)]);
		const float light = 0.75f * out.y - 0.3f * out.x;
		FillSide(m_List, side, light > 0 ? Lighter(color, light * 0.4f) : Darker(color, -light * 0.45f + 0.08f));
	}
}

void Painter::DrawCubes() const
{
	const std::array<int, 3> order = FromBehind();
	// If all three point at the eye they lie in front of the middle.
	const bool isMiddleFirst = glm::dot(AxisAt(order[0]), m_Picture.ToEye(m_Stand.Place.At)) >= 0;
	const auto drawMiddle = [&]
	{
		if (ShownOf(GizmoPart::All) > 0.5f)
			DrawCube(m_Stand.Place.At, MiddleHalf * (m_Lit == GizmoPart::All ? 1.2f : 1.0f), ColorOf(GizmoPart::All),
				IsAway(GizmoPart::All) ? 0.4f : 1);
	};
	if (isMiddleFirst)
		drawMiddle();
	const bool isAll = m_Held == GizmoPart::All;
	for (const int i : order)
	{
		const GizmoPart part = PartOf(i);
		const float strength = ShownOf(part);
		if (strength < 0.02f)
			continue;
		// They go along with the pointer.
		const float times = m_Held == part || isAll ? std::clamp(m_Show.Drag->Change().Scale[i], 0.15f, 4.0f) : 1;
		const vec3 end = Along(i, GizmoStand::CubeAt * times);
		const std::optional<ImVec2> from = PointOf(Along(i, MiddleHalf + 0.02f)), to = PointOf(end);
		if (!from || !to)
			continue;
		const ImU32 color = isAll ? Fade(s_Colors.Axis(i), strength) : ColorOf(part, strength);
		const float shadow = strength * (IsAway(part) && !isAll ? 0.4f : 1),
					width = Pixels(part == m_Lit ? 4.2f : 3.2f);
		m_List->AddLine(*from, *to, Fade(Shadow, shadow), width + Pixels(2));
		m_List->AddLine(*from, *to, color, width);
		DrawCube(end, CubeHalf * (part == m_Lit ? 1.2f : 1.0f), color, shadow);
	}
	if (!isMiddleFirst)
		drawMiddle();
}

void Painter::DrawTrail() const
{
	const GizmoStand& began = m_Show.Drag->Began();
	const vec3 start = began.Place.At;
	const std::optional<ImVec2> from = PointOf(start), to = PointOf(m_Stand.Place.At);
	if (!from)
		return;
	if (m_Held >= GizmoPart::X && m_Held <= GizmoPart::Z)
	{
		const int axis = static_cast<int>(m_Held) - 1;
		for (const float way : {1.0f, -1.0f})
		{
			// As far as it can be seen: cut where it passes the eye.
			float reach = m_Stand.Size * 400;
			const auto end = [&]
			{ return PointOf(start + began.Place.Axes[static_cast<size_t>(axis)] * (way * reach)); };
			for (int i = 0; i < 24 && !end(); i++)
				reach *= 0.7f;
			if (const std::optional<ImVec2> last = end())
				m_List->AddLine(*from, *last, Fade(s_Colors.Axis(axis), 0.42f), Pixels(1.2f));
		}
	}
	if (!to)
		return;
	const vec2 way(to->x - from->x, to->y - from->y);
	const float length = glm::length(way);
	if (length < Pixels(6))
		return;
	const auto at = [&](float share) { return ImVec2(from->x + way.x * share, from->y + way.y * share); };
	for (float dash = 0; dash < std::min(length, 6000.0f); dash += Pixels(8))
		m_List->AddLine(at(dash / length), at(std::min(dash + Pixels(4), length) / length), Fade(IM_COL32_WHITE, 0.7f),
			Pixels(1.4f));
	m_List->AddCircle(*from, Pixels(4), Fade(IM_COL32_WHITE, 0.85f), 0, Pixels(1.4f));
}

const char* NameOfTool(GizmoTool tool)
{
	return tool == GizmoTool::Move ? "Move" : tool == GizmoTool::Rotate ? "Rotate" : "Scale";
}

} // namespace

void DrawGizmo(ImDrawList* list, const GizmoStand& stand, const ViewPicture& picture, const GizmoShow& show)
{
	const Painter painter(list, stand, picture, show);
	list->PushClipRect(show.Corner, {show.Corner.x + picture.Size.x, show.Corner.y + picture.Size.y}, true);
	if (show.Drag && stand.Tool == GizmoTool::Move)
		painter.DrawTrail();
	if (stand.Tool == GizmoTool::Move)
		painter.DrawArrows();
	else if (stand.Tool == GizmoTool::Rotate)
		painter.DrawRings();
	else
		painter.DrawCubes();
	list->PopClipRect();

	if (!GImGui->TestEngineHookItems)
		return;
	// For tests: each part by its name, as "Move X" or "Rotate Z", where it is best grabbed.
	constexpr const char* names[] = {"", "X", "Y", "Z", "YZ", "XZ", "XY", "All"};
	const vec3 toEye = picture.ToEye(stand.Place.At);
	for (int i = 1; i <= static_cast<int>(GizmoPart::All); i++)
	{
		if (stand.Shown[static_cast<size_t>(i)] < 0.5f)
			continue;
		vec3 place = stand.Place.At;
		if (stand.Tool == GizmoTool::Rotate)
		{
			const int axis = i - 1;
			// Nearest to the eye, but a little off the place where rings cross.
			const float angle =
				std::atan2(glm::dot(toEye, stand.RingAt(axis, Pi / 2)), glm::dot(toEye, stand.RingAt(axis, 0))) + 0.25f;
			place += stand.RingAt(axis, angle) * (stand.Size * GizmoStand::Ring);
		}
		else if (i <= 3)
			place += stand.Place.Axes[static_cast<size_t>(i - 1)] * (stand.Size * 0.88f);
		else if (i < static_cast<int>(GizmoPart::All))
		{
			const std::array<vec3, 4> square = stand.Square(i - 4);
			place = (square[0] + square[2]) * 0.5f;
		}
		const std::optional<ImVec2> at = painter.PointOf(place);
		if (!at)
			continue;
		const std::string name = std::format("{} {}", NameOfTool(stand.Tool), names[i]);
		const ImGuiID id = ImGui::GetID(name.c_str());
		const ImRect box(at->x - 3, at->y - 3, at->x + 3, at->y + 3);
		ImGuiContext& g = *ImGui::GetCurrentContext(); // The next line wants it.
		IMGUI_TEST_ENGINE_ITEM_ADD(id, box, nullptr);
		NameItem(id, name.c_str());
	}
}

void DrawGizmoReading(ImDrawList* list, const GizmoDrag& drag, const ViewPicture& picture, ImVec2 corner)
{
	struct Word
	{
		std::string Text;
		ImU32 Color;
	};
	std::vector<Word> words;
	const GizmoChange& change = drag.Change();
	const int part = static_cast<int>(drag.Part());
	const auto name = [&](int axis) { words.push_back({s_AxisNames[axis], Lighter(s_Colors.Axis(axis), 0.2f)}); };
	const auto value = [&](std::string text) { words.push_back({std::move(text), s_Colors.Bright}); };
	const auto rounded = [](float number, float least) { return std::abs(number) < least ? 0.0f : number; };
	if (drag.Began().Tool == GizmoTool::Move)
	{
		for (int axis = 0; axis < 3; axis++)
		{
			const bool isMoved = drag.Part() == GizmoPart::All || part == axis + 1 || (part > 3 && part != axis + 4);
			if (!isMoved)
				continue;
			name(axis);
			value(std::format("{:+.2f} m", rounded(change.Move[axis], 0.005f)));
		}
	}
	else if (drag.Began().Tool == GizmoTool::Rotate)
	{
		name(change.Axis);
		value(std::format("{:+.1f}\xC2\xB0", rounded(change.Turn, 0.05f)));
	}
	else
	{
		if (drag.Part() != GizmoPart::All)
			name(change.Axis);
		value(std::format("\xC3\x97 {:.2f}", change.Scale[change.Axis]));
	}

	PushFace(Face::Strong);
	const float gap = Pixels(6), pad = Pixels(10), height = Pixels(26);
	const auto after = [&](size_t i) { return i % 2 && i + 1 < words.size() ? gap * 2 : gap; };
	float width = pad * 2 - gap;
	for (size_t i = 0; i < words.size(); i++)
		width += TextWidth(words[i].Text) + after(i);
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const ImVec2 end(corner.x + picture.Size.x, corner.y + picture.Size.y);
	const std::optional<vec2> middle = picture.PointOf(drag.Place().At);
	// On the side of the pointer that is away from the handles, or it would lie on them; on the other where there is no
	// room.
	const auto beside = [](float at, float from, float size, float before, float behind, float least, float most)
	{
		const float later = at + behind, earlier = at - before - size;
		const bool isLater =
			at >= from ? later + size <= most || earlier < least : earlier < least && later + size <= most;
		return std::floor(std::clamp(isLater ? later : earlier, least, std::max(least, most - size)));
	};
	const ImVec2 from = middle ? ImVec2(corner.x + middle->x, corner.y + middle->y) : mouse;
	const ImVec2 low(beside(mouse.x, from.x, width, Pixels(14), Pixels(18), corner.x + Pixels(6), end.x - Pixels(6)),
		beside(mouse.y, from.y, height, Pixels(12), Pixels(20), corner.y + Pixels(38), end.y - Pixels(6)));
	const ImVec2 high(low.x + width, low.y + height);
	list->AddRectFilled(low, high, IM_COL32(17, 18, 20, 225), height / 2);
	list->AddRect(low, high, IM_COL32(255, 255, 255, 40), height / 2, 1.0f);
	float x = low.x + pad;
	for (size_t i = 0; i < words.size(); i++)
	{
		TextIn(list, {x, low.y}, high, words[i].Text, words[i].Color);
		x += TextWidth(words[i].Text) + after(i);
	}
	PopFace();
}

} // namespace Engine::Editor::Ui
