#include "Editor/Window/Canvas.h"

#include "Editor/Window/ItemBook.h"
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
	if (std::exchange(view.WantsPicked, false))
		Frame(false);
	Follow();
}

void Canvas::Follow()
{
	const CanvasView& view = View();
	m_Paper.Corner = view.Corner;
	m_Paper.Unit = view.Zoom * ThemeScale();
}

void Canvas::FrameBox(vec2 low, vec2 high, const std::vector<Part>& parts)
{
	if (high.x < low.x)
		return;
	CanvasView& view = View();
	const vec2 size = high - low, middle = (low + high) / 2.0f;
	vec2 room = (ToVec(m_Paper.High) - ToVec(m_Paper.Low)) / ThemeScale();
	room.y -= CoveredBelow() / ThemeScale();
	const auto frame = [&](float left) // So much is kept clear there.
	{
		view.Zoom = FittingZoom(std::min((room.x - left - 48) / size.x, (room.y - 64) / size.y));
		// A little lower than the middle, because of the line at the top that says what it is.
		view.Corner = {middle.x - (room.x + left) / view.Zoom / 2, middle.y - (room.y + 20) / view.Zoom / 2};
		Follow();
	};
	frame(0);
	const std::optional<ImVec4> covered = CoveredAtLeft();
	const auto isBelow = [&](const Part& part)
	{
		const ImVec2 from = m_Paper.ToScreen(part.Low.x, part.Low.y), to = m_Paper.ToScreen(part.High.x, part.High.y);
		return from.x < covered->z && to.x > covered->x && from.y < covered->w && to.y > covered->y;
	};
	if (covered && std::ranges::any_of(parts, isBelow))
		if (const float left = (covered->z - m_Paper.Low.x) / ThemeScale(); room.x - left > 300)
			frame(left);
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

// --- the canvas ---

void Canvas::DrawCanvas(ImVec2 size)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_CanvasGround);
	const bool isSeen = ImGui::BeginChild("nodes", size, 0,
		ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove |
			ImGuiWindowFlags_NoNav);
	ImGui::PopStyleColor();
	if (!isSeen)
	{
		ImGui::EndChild();
		return;
	}
	const ImGuiIO& io = ImGui::GetIO();
	ImDrawList* list = ImGui::GetWindowDrawList();
	Settle(size);
	Measure();

	ImGui::SetCursorScreenPos(m_Paper.Low);
	ImGui::SetNextItemAllowOverlap();
	ImGui::InvisibleButton("canvas", size);
	NameItem(ImGui::GetItemID(), "canvas");
	const bool isPressed = ImGui::IsItemActivated() && ImGui::IsMouseClicked(0);
	if (ImGui::BeginDragDropTarget())
	{
		AcceptDrop();
		ImGui::EndDragDropTarget();
		Measure();
	}
	// What lies on top keeps the pointer to itself. What was pressed stays until it is let go.
	if (m_Act != Act::Press)
		Aim(m_Act == Act::None && IsUnderMouse());
	if (io.MouseWheel != 0 && m_Act != Act::Box && ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High) &&
		ImGui::IsWindowHovered())
		ZoomTo(NextZoom(View().Zoom, io.MouseWheel > 0 ? 1 : -1), io.MousePos);
	const bool wasBusy = IsBusy(); // The Esc that ends something ends only that.
	UseMouse(isPressed);
	if (!wasBusy)
		UseKeys();
	Measure();

	DrawGround();
	DrawThings();
	if (m_Act == Act::Box)
		DrawBox(list, m_Paper.ToScreen(m_From.x, m_From.y), io.MousePos);
	if (m_Act == Act::Cut && m_Cut.size() > 1)
		list->AddPolyline(m_Cut.data(), int(m_Cut.size()), s_Colors.Bad, Pixels(2));
	m_OnTop.clear();
	if (m_Workspace.Settings().Canvas.Minimap && HasRoomForMap() && NeedsMap())
	{
		ImVec4 place{};
		// What lies at the lower edge lies in its middle, so beside it there is room if it is not narrow.
		DrawMinimap(m_Paper, BoxesOnMap(), IsBusy(), View().Corner, place, m_Size.x < Pixels(800) ? CoveredBelow() : 0);
		m_OnTop.push_back(place);
	}
	DrawOnTop();
	if (m_Act == Act::Wire || m_Act == Act::Box || m_Act == Act::Move || m_Act == Act::Own)
		PanAtEdge();
	DrawHint();
	ImGui::EndChild();
	if (IsBusy())
		m_Workspace.StayAwake();
}

void Canvas::DrawGround()
{
	if (const CanvasSettings& settings = m_Workspace.Settings().Canvas; settings.Grid)
		DrawDots(ImGui::GetWindowDrawList(), m_Paper, settings.Step);
}

void Canvas::Reset()
{
	m_Act = Act::None;
	m_Starts.clear();
	m_IsCopied = false;
}

// --- the mouse ---

void Canvas::BeginMove()
{
	const CanvasView& view = View();
	m_Starts.clear();
	for (const uint32_t id : view.Picked)
		if (const std::optional<vec2> at = PositionOf(id); at && id != view.Active)
			m_Starts.push_back({id, *at});
	if (const std::optional<vec2> at = PositionOf(view.Active))
		m_Starts.push_back({view.Active, *at});
}

void Canvas::BeginGrab(bool isCopied)
{
	m_IsCopied = isCopied;
	m_Starts.clear();
	m_Act = Act::Grab;
}

void Canvas::MoveBy(vec2 by)
{
	if (m_Starts.empty())
		return;
	const CanvasSettings& settings = m_Workspace.Settings().Canvas;
	if (settings.Snap != ImGui::GetIO().KeyCtrl) // The one taken hold of stands on the grid, the others go with it.
	{
		const vec2 lead = m_Starts.back().second;
		by = glm::round((lead + by) / settings.Step) * settings.Step - lead;
	}
	for (const auto& [id, start] : m_Starts)
		Place(id, glm::round(start + by));
	WhileMoved(by);
}

void Canvas::Drop(bool isTakenBack)
{
	m_Act = Act::None;
	bool hasMoved = false;
	std::vector<uint32_t> ids;
	for (const auto& [id, start] : std::exchange(m_Starts, {}))
	{
		if (isTakenBack)
			Place(id, start);
		hasMoved |= PositionOf(id) != start;
		ids.push_back(id);
	}
	const bool isCopied = std::exchange(m_IsCopied, false);
	if (!ids.empty())
		EndMove(ids, hasMoved && !isTakenBack, isCopied, isTakenBack);
}

void Canvas::UseMouse(bool isPressed)
{
	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos, at = m_Paper.ToPaper(mouse);
	const vec2 by(at.x - m_From.x, at.y - m_From.y);
	CanvasView& view = View();
	const bool isEscape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);

	// The middle button, or the right one when it is dragged, moves the paper. Ctrl and the right one cut wires. A
	// right click opens a menu.
	const bool isInside = ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High) && ImGui::IsWindowHovered();
	if (isInside && m_Act == Act::None && (ImGui::IsMouseClicked(1) || ImGui::IsMouseClicked(2)))
	{
		m_Button = ImGui::IsMouseClicked(2) ? 2 : 1;
		m_Act = m_Button == 1 && io.KeyCtrl && CanCut() ? Act::Cut : Act::Pan;
		m_HasGone = m_Button == 2;
		m_FromScreen = mouse;
		m_Cut.assign(1, mouse);
		ImGui::SetWindowFocus();
		return;
	}
	switch (m_Act)
	{
	case Act::None:
		if (!isPressed)
			break;
		m_From = at;
		m_FromScreen = mouse;
		m_IsMore = io.KeyShift || io.KeyCtrl;
		m_Act = Press(at);
		if (m_Act == Act::Box && !m_IsMore)
			view.Pick(0);
		if (m_Act != Act::Press)
			break;
		m_WasPicked = view.IsPicked(m_Pressed);
		if (m_WasPicked)
			view.Active = m_Pressed;
		else
			view.Pick(m_Pressed, m_IsMore);
		break;
	case Act::Press:
		if (!ImGui::IsMouseDown(0))
		{
			if (m_WasPicked) // A click on one of several: only that one, or no longer that one. A drag moves them all.
				view.Pick(m_Pressed, m_IsMore);
			m_Act = Act::None;
		}
		else if (DistanceOf(mouse, m_FromScreen) > Pixels(3))
		{
			if (BeginsWire())
				m_Act = Act::Wire;
			else if (view.IsPicked(m_Pressed) && PositionOf(m_Pressed))
			{
				BeginMove();
				m_IsCopied = false;
				m_Act = Act::Move;
				MoveBy(by);
			}
		}
		break;
	case Act::Move:
		if (isEscape)
			Drop(true);
		else
		{
			MoveBy(by);
			if (!ImGui::IsMouseDown(0))
			{
				Measure();
				Drop(false);
			}
		}
		break;
	case Act::Grab:
		if (m_Starts.empty())
		{
			BeginMove();
			m_From = at;
			if (m_Starts.empty()) // Nothing that can be moved.
				m_Act = Act::None;
			break;
		}
		if (isEscape || ImGui::IsMouseClicked(1))
			Drop(true);
		else
		{
			MoveBy(by);
			if (ImGui::IsMouseClicked(0) || ImGui::IsKeyPressed(ImGuiKey_Enter, false))
			{
				Measure();
				Drop(false);
			}
		}
		break;
	case Act::Box:
		if (ImGui::IsMouseDown(0) && !isEscape)
			break;
		m_Act = Act::None;
		if (!isEscape && DistanceOf(mouse, m_FromScreen) > Pixels(3))
			PickInBox(glm::min(ToVec(m_From), ToVec(at)), glm::max(ToVec(m_From), ToVec(at)));
		break;
	case Act::Wire:
		if (isEscape)
			m_Act = Act::None;
		else if (!ImGui::IsMouseDown(0))
		{
			m_Act = Act::None;
			DropWire();
		}
		break;
	case Act::Pan:
		m_HasGone |= DistanceOf(mouse, m_FromScreen) > Pixels(4);
		if (m_HasGone)
		{
			PanBy(io.MouseDelta);
			ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
		}
		if (ImGui::IsMouseDown(m_Button))
			break;
		m_Act = Act::None;
		if (m_HasGone)
			break;
		m_PutAt = ToVec(at);
		OpenMenuFor(mouse);
		break;
	case Act::Cut:
		if (DistanceOf(mouse, m_Cut.back()) > Pixels(3))
			m_Cut.push_back(mouse);
		if (ImGui::IsMouseDown(1) && !isEscape)
			break;
		m_Act = Act::None;
		if (!isEscape)
			CutAlong(m_Cut);
		break;
	case Act::Own:
	{
		const bool isOver = isEscape || !ImGui::IsMouseDown(0);
		if (isOver)
			m_Act = Act::None;
		Pull(at, isOver, isEscape);
		break;
	}
	}
}

// --- the keys ---

void Canvas::UseKeys()
{
	const ImGuiIO& io = ImGui::GetIO();
	if (m_Workspace.InUse != m_Panel || m_Workspace.HasGameInput || io.WantTextInput || IsBusy() ||
		ImGui::IsMouseDown(0) || IsMenuOpening() ||
		ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		return;
	const auto isPressed = [](ImGuiKeyChord keys) { return ImGui::IsKeyChordPressed(keys); };
	const bool isAny = !View().Picked.empty();
	const bool isInside = ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High);
	if (isPressed(ImGuiKey_Home) && !IsListInUse())
		Frame(true);
	else if (isPressed(ImGuiKey_F))
		Frame(!isAny);
	else if (isPressed(ImGuiKey_A) || isPressed(ImGuiMod_Ctrl | ImGuiKey_A))
		PickAll();
	else if (isPressed(ImGuiMod_Alt | ImGuiKey_A) || (isPressed(ImGuiKey_Escape) && !PutToolAway()))
		View().Pick(0);
	else if (isPressed(ImGuiMod_Ctrl | ImGuiKey_C))
		Copy();
	else if (m_Workspace.IsEditing())
	{
		if (isPressed(ImGuiMod_Shift | ImGuiKey_A))
		{
			const ImVec2 at = isInside ? io.MousePos : ImVec2(Middle().x - Pixels(110), m_Paper.Low.y + Pixels(20));
			m_PutAt = ToVec(m_Paper.ToPaper(at));
			OpenAddMenu(at);
		}
		else if (isPressed(ImGuiKey_Delete) || isPressed(ImGuiKey_X))
			Remove(false);
		else if (isPressed(ImGuiMod_Ctrl | ImGuiKey_X))
			Remove(true);
		else if ((isPressed(ImGuiMod_Shift | ImGuiKey_D) || isPressed(ImGuiMod_Ctrl | ImGuiKey_D)) && CanDuplicate())
		{
			Duplicate();
			if (GrabsCopies())
				BeginGrab(true);
		}
		else if (isPressed(ImGuiKey_G) && isAny)
			BeginGrab(false);
		else if (isPressed(ImGuiKey_H))
			Fold();
		else if (isPressed(ImGuiKey_F2) && View().Active)
			OpenRename();
		else if (isPressed(ImGuiMod_Ctrl | ImGuiKey_V))
			Paste(ToVec(m_Paper.ToPaper(isInside ? io.MousePos : Middle())));
	}
	UseOwnKeys();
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
