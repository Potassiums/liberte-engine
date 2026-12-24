#include "Editor/Window/Canvas.h"

#include "Editor/Window/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

void CanvasView::Pick(uint32_t id, bool isMore)
{
	const auto at = std::ranges::find(Picked, id);
	if (isMore && at != Picked.end())
	{
		Picked.erase(at);
		if (Active == id)
			Active = Picked.empty() ? 0 : Picked.back();
		return;
	}
	if (!isMore)
		Picked.clear();
	if (id)
		Picked.push_back(id);
	Active = id;
}

void CanvasView::PickAll(std::vector<uint32_t> ids)
{
	Picked = std::move(ids);
	if (!IsPicked(Active))
		Active = Picked.empty() ? 0 : Picked.back();
}

void Canvas::Settle(ImVec2 size)
{
	CanvasView& view = View();
	m_Paper.Low = ImGui::GetWindowPos();
	m_Paper.High = {m_Paper.Low.x + size.x, m_Paper.Low.y + size.y};
	if (view.IsFramed && m_Size.x > 0)
	{
		view.Corner.x += (m_Size.x - size.x) / 2 / (view.Zoom * ThemeScale());
		view.Corner.y += (m_Size.y - size.y) / 2 / (view.Zoom * ThemeScale());
	}
	m_Size = size;
	if (!view.IsFramed && size.x > Pixels(80) && size.y > Pixels(60))
	{
		Frame(true);
		view.IsFramed = true;
	}
	Follow();
}

void Canvas::Follow()
{
	const CanvasView& view = View();
	m_Paper.Corner = view.Corner;
	m_Paper.Unit = view.Zoom * ThemeScale();
}

void Canvas::FrameBox(vec2 low, vec2 high)
{
	if (high.x < low.x)
		return;
	CanvasView& view = View();
	const vec2 room = (ToVec(m_Paper.High) - ToVec(m_Paper.Low)) / ThemeScale(), size = high - low,
			   middle = (low + high) / 2.0f;
	view.Zoom = ZoomThatFits(std::min((room.x - 48) / size.x, (room.y - 64) / size.y));
	// A little lower than the middle, because of the line at the top that says what it is.
	view.Corner = {middle.x - room.x / view.Zoom / 2, middle.y - (room.y + 20) / view.Zoom / 2};
	m_Workspace.StayAwake();
}

void Canvas::ZoomTo(float zoom, ImVec2 still)
{
	CanvasView& view = View();
	const ImVec2 at = m_Paper.ToPaper(still);
	const float unit = zoom * ThemeScale();
	view.Zoom = zoom;
	view.Corner = {at.x - (still.x - m_Paper.Low.x) / unit, at.y - (still.y - m_Paper.Low.y) / unit};
	m_Workspace.StayAwake();
}

void Canvas::PanBy(ImVec2 pixels)
{
	CanvasView& view = View();
	view.Corner.x -= pixels.x / m_Paper.Unit;
	view.Corner.y -= pixels.y / m_Paper.Unit;
}

void Canvas::PanAtEdge()
{
	if (ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High, false))
		return;
	const ImGuiIO& io = ImGui::GetIO();
	const float most = Pixels(60), speed = 12 * io.DeltaTime;
	const auto beyond = [&](float at, float low, float high)
	{ return std::clamp(std::clamp(at, low, high) - at, -most, most) * speed; };
	PanBy({beyond(io.MousePos.x, m_Paper.Low.x, m_Paper.High.x), beyond(io.MousePos.y, m_Paper.Low.y, m_Paper.High.y)});
}

bool Canvas::IsUnderMouse() const
{
	return ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High) &&
		   ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
		   std::ranges::none_of(m_OnTop,
			   [](const ImVec4& place) { return ImGui::IsMouseHoveringRect({place.x, place.y}, {place.z, place.w}); });
}

vec2 Canvas::KeptInside(vec2 at, vec2 size) const
{
	const ImVec2 low = m_Paper.ToPaper({m_Paper.Low.x + Pixels(12), m_Paper.Low.y + Pixels(34)}),
				 high = m_Paper.ToPaper({m_Paper.High.x - Pixels(12), m_Paper.High.y - Pixels(12)});
	return glm::round(glm::max(ToVec(low), glm::min(at, ToVec(high) - size)));
}

// --- the header ---

float Canvas::ToolsWidth(bool hasSizes, bool hasStep)
{
	return (hasSizes ? 2 * Pixels(28) + Pixels(54) + Pixels(10) : 0) + 3 * Pixels(28) + (hasStep ? Pixels(58) : 0) +
		   Pixels(10);
}

void Canvas::DrawCanvasTools(float& x, float y, bool hasSizes, bool hasStep)
{
	CanvasSettings& settings = m_Workspace.Settings().Canvas;
	const float each = Pixels(28);
	const auto button = [&](const char* id, Icon icon, bool isOn, bool isQuiet, const char* hint, float wide)
	{
		ImGui::SetCursorScreenPos({x, y});
		x += wide;
		return Button(id, icon, {.IsOn = isOn, .IsQuiet = isQuiet, .Width = wide - Pixels(2)}, hint);
	};
	if (hasSizes)
	{
		const float zoom = View().Zoom;
		if (button("##smaller nodes", Icon::Minus, false, false, "Smaller", each))
			ZoomTo(ZoomStep(zoom, -1), Middle());
		if (button(std::format("{:.0f} %###plain nodes", zoom * 100).c_str(), Icon::None, false, false,
				"How large the nodes are. A click: 100 %", Pixels(54)))
			ZoomTo(1, Middle());
		if (button("##larger nodes", Icon::Plus, false, false, "Larger", each))
			ZoomTo(ZoomStep(zoom, 1), Middle());
		x += Pixels(10);
	}
	if (button("##node grid", Icon::Grid, settings.Grid, true, "Show the grid", each))
		settings.Grid = !settings.Grid;
	if (button("##node snap", Icon::Magnet, settings.Snap, false,
			settings.Snap ? "Nodes stop on the grid\nHold Ctrl while dragging to move them freely"
						  : "Nodes move freely\nHold Ctrl while dragging to stop on the grid",
			each))
		settings.Snap = !settings.Snap;
	if (hasStep)
	{
		double value = double(settings.Step);
		ImGui::SetCursorScreenPos({x + Pixels(2), y});
		if (NumberField("##node step", value, {.Low = 5, .High = 100, .Step = 0.5, .HasBar = false, .IsWhole = true},
				Pixels(58) - Pixels(6)))
			settings.Step = float(value);
		Hint("How far the lines of the grid are apart");
		x += Pixels(58);
	}
	x += Pixels(10);
	if (button("##minimap", Icon::Map, settings.Minimap, true, "Show the minimap", each))
		settings.Minimap = !settings.Minimap;
}

void Canvas::DrawCanvasMenu(bool hasPicked)
{
	CanvasSettings& settings = m_Workspace.Settings().Canvas;
	if (MenuItem("Frame All", Icon::FrameAll, "Home"))
		Frame(true);
	if (MenuItem("Frame Selected", Icon::Target, "F", false, hasPicked))
		Frame(false);
	ImGui::Separator();
	const auto turn = [](const char* name, Icon icon, bool& isOn)
	{
		if (MenuItem(name, icon, nullptr, isOn))
			isOn = !isOn;
	};
	turn("Grid", Icon::Grid, settings.Grid);
	turn("Snap to Grid", Icon::Magnet, settings.Snap);
	turn("Minimap", Icon::Map, settings.Minimap);
}

} // namespace Engine::Editor::Ui
