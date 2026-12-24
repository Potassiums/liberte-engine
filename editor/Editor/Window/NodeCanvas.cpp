#include "Editor/Window/NodeCanvas.h"

#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Engine::Editor::Ui
{

// --- where things are ---

void NodeCanvas::Measure()
{
	Follow();
	m_Nodes.clear();
	m_Wires.clear();
	Gather(m_Nodes, m_Wires);
}

const NodeCanvas::Node* NodeCanvas::Find(uint32_t id) const
{
	const auto found = std::ranges::find(m_Nodes, id, &Node::Id);
	return found == m_Nodes.end() ? nullptr : &*found;
}

ImVec2 NodeCanvas::PlaceOf(const NodeEnd& end) const
{
	const Node* node = Find(end.Node);
	if (!node || !end.Socket)
		return {};
	const auto socket = std::ranges::find_if(
		node->Sockets, [&](const Socket& one) { return one.Index == *end.Socket && one.IsOutput == end.IsOutput; });
	// Those of a folded node all end at its title.
	return m_Paper.ToScreen(node->Position.x + (end.IsOutput ? node->Size.x : 0),
		node->Position.y + (socket == node->Sockets.end() ? s_TitleHeight / 2 : socket->Y));
}

NodeEnd NodeCanvas::EndAt(ImVec2 point) const
{
	const float reach = std::max(Pixels(7), 9 * m_Paper.Unit);
	for (size_t i = m_Nodes.size(); i-- > 0;)
	{
		const Node& node = m_Nodes[i];
		const ImVec2 low = m_Paper.ToScreen(node.Position.x, node.Position.y),
					 high = m_Paper.ToScreen(node.Position.x + node.Size.x, node.Position.y + node.Size.y);
		if (!IsInside(point, {low.x - reach, low.y - reach}, {high.x + reach, high.y + reach}))
			continue;
		NodeEnd best;
		float nearest = reach;
		for (const Socket& socket : node.Sockets)
		{
			const ImVec2 at(socket.IsOutput ? high.x : low.x, low.y + socket.Y * m_Paper.Unit);
			if (const float distance = DistanceOf(point, at); distance < nearest)
			{
				nearest = distance;
				best = {node.Id, socket.Index, socket.IsOutput};
			}
		}
		if (best)
			return best;
		if (IsInside(point, low, high))
			return {node.Id, {}, false};
	}
	return {};
}

std::span<const ImVec2> NodeCanvas::LineOf(const Wire& wire) const
{
	return WireLine(PlaceOf(wire.From), PlaceOf(wire.To), m_Paper.Unit);
}

const NodeCanvas::Wire* NodeCanvas::WireInto(const NodeEnd& input) const
{
	const auto found = std::ranges::find(m_Wires, input, &Wire::To);
	return found == m_Wires.end() ? nullptr : &*found;
}

const NodeCanvas::Wire* NodeCanvas::WireUnder(ImVec2 low, ImVec2 high) const
{
	const Wire* best = nullptr;
	float nearest = std::numeric_limits<float>::max();
	for (const Wire& wire : m_Wires)
		if (const float distance = EntersBox(LineOf(wire), low, high); distance >= 0 && distance < nearest)
		{
			nearest = distance;
			best = &wire;
		}
	return best;
}

std::optional<NodeEnd> NodeCanvas::AimedAt() const
{
	const NodeEnd to = m_Act == Act::Wire ? EndAt(ImGui::GetIO().MousePos) : NodeEnd();
	return to.Socket && to.IsOutput != m_Loose.IsOutput ? std::optional(to) : std::nullopt;
}

void NodeCanvas::Frame(bool isAll)
{
	std::vector<Node> nodes; // As they are after whatever was done to them just now.
	std::vector<Wire> wires;
	Gather(nodes, wires);
	vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
	for (const Node& node : nodes)
		if (isAll || View().IsPicked(node.Id))
		{
			low = glm::min(low, node.Position);
			high = glm::max(high, node.Position + node.Size);
		}
	FrameBox(low, high);
}

void NodeCanvas::Reset()
{
	m_Act = Act::None;
	m_Starts.clear();
	m_Between.reset();
	m_Taken.reset();
	m_IsCopied = false;
	m_Over = {};
}

// --- which are meant ---

void NodeCanvas::PickAll()
{
	std::vector<uint32_t> ids;
	for (const Node& node : m_Nodes)
		ids.push_back(node.Id);
	View().PickAll(std::move(ids));
}

void NodeCanvas::PickOthers()
{
	std::vector<uint32_t> ids;
	for (const Node& node : m_Nodes)
		if (!View().IsPicked(node.Id))
			ids.push_back(node.Id);
	View().PickAll(std::move(ids));
}

void NodeCanvas::PickAlong(bool isForward)
{
	CanvasView& view = View();
	for (size_t i = 0; i < view.Picked.size(); i++)
		for (const Wire& wire : m_Wires)
			if ((isForward ? wire.From : wire.To).Node == view.Picked[i])
				if (const uint32_t other = (isForward ? wire.To : wire.From).Node; !view.IsPicked(other))
					view.Picked.push_back(other);
}

void NodeCanvas::DrawSelectMenu()
{
	const bool isAny = !View().Picked.empty();
	if (MenuItem("All", Icon::Select, "A"))
		PickAll();
	if (MenuItem("None", Icon::None, "Alt+A"))
		View().Pick(0);
	if (MenuItem("Invert"))
		PickOthers();
	ImGui::Separator();
	if (MenuItem("What Leads Here", Icon::Left, nullptr, false, isAny))
		PickAlong(false);
	if (MenuItem("Where It Leads", Icon::Right, nullptr, false, isAny))
		PickAlong(true);
}

// --- the canvas ---

void NodeCanvas::DrawCanvas(ImVec2 size, const std::string& key)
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
	const CanvasSettings& settings = m_Workspace.Settings().Canvas;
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
	// What lies on top of the nodes keeps the pointer to itself. What was pressed stays until it is let go.
	const bool isFree = IsUnderMouse();
	if (m_Act != Act::Press)
		m_Over = m_Act == Act::None && isFree ? EndAt(io.MousePos) : NodeEnd();
	if (io.MouseWheel != 0 && m_Act != Act::Box && ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High) &&
		ImGui::IsWindowHovered())
		ZoomTo(ZoomStep(View().Zoom, io.MouseWheel > 0 ? 1 : -1), io.MousePos);
	const bool wasBusy = IsBusy(); // The Esc that ends something ends only that.
	UseMouse(isPressed);
	if (!wasBusy)
		UseKeys();
	Measure();
	if (!Find(m_Over.Node)) // It was deleted just now.
		m_Over = {};

	if (settings.Grid)
		DrawDots(list, m_Paper, settings.Step);
	DrawWires();
	ImGui::PushID(key.c_str());
	{
		// Only the uppermost node under the pointer may light up, and none while something is dragged. Menus that one
		// of them has opened are other windows.
		ImGuiContext& context = *ImGui::GetCurrentContext();
		ImGuiWindow* hovered = context.HoveredWindow;
		const Zoomed zoomed(View().Zoom);
		for (size_t i = 0; i < m_Nodes.size(); i++)
		{
			const bool isIt = m_Act == Act::None && m_Over.Node == m_Nodes[i].Id && !m_Over.Socket && isFree;
			if (!isIt && hovered == ImGui::GetCurrentWindow())
				context.HoveredWindow = nullptr;
			DrawNode(i);
			context.HoveredWindow = hovered;
		}
	}
	ImGui::PopID();
	CommitFields(); // After all of them were drawn, since the nodes are other ones then.

	if (m_Act == Act::Box)
		DrawBox(list, m_Paper.ToScreen(m_From.x, m_From.y), io.MousePos);
	if (m_Act == Act::Cut && m_Cut.size() > 1)
		list->AddPolyline(m_Cut.data(), int(m_Cut.size()), s_Colors.Bad, Pixels(2));
	m_OnTop.clear();
	if (settings.Minimap && HasRoomForMap())
		DrawMap();
	DrawOnTop();
	if (m_Act == Act::Wire || m_Act == Act::Box || m_Act == Act::Move)
		PanAtEdge();
	if (m_Act == Act::None && m_Over.Socket && ImGui::IsWindowHovered())
		DrawSocketHint(m_Over);
	ImGui::EndChild();
	if (IsBusy())
		m_Workspace.StayAwake();
}

// --- the mouse ---

void NodeCanvas::BeginMove()
{
	const CanvasView& view = View();
	m_Starts.clear();
	for (const uint32_t id : view.Picked)
		if (const Node* node = Find(id); node && id != view.Active)
			m_Starts.push_back({id, node->Position});
	if (const Node* node = Find(view.Active))
		m_Starts.push_back({view.Active, node->Position});
}

void NodeCanvas::BeginGrab(bool isCopied)
{
	m_IsCopied = isCopied;
	m_Starts.clear();
	m_Act = Act::Grab;
}

void NodeCanvas::MoveBy(vec2 by)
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

	// One that hangs on nothing, over a wire: it would go in between.
	m_Between.reset();
	const uint32_t id = m_Starts[0].first;
	const auto isOfIt = [&](const Wire& wire) { return wire.From.Node == id || wire.To.Node == id; };
	const Node* node = Find(id);
	if (!node || m_Starts.size() != 1 || std::ranges::any_of(m_Wires, isOfIt) || !CanGoBetween(id))
		return;
	const vec2 low = glm::round(m_Starts[0].second + by), high = low + node->Size;
	if (const Wire* wire = WireUnder(m_Paper.ToScreen(low.x, low.y), m_Paper.ToScreen(high.x, high.y)))
		m_Between = *wire;
}

void NodeCanvas::EndMove(bool isTakenBack)
{
	m_Act = Act::None;
	bool hasMoved = false;
	const bool isCopied = std::exchange(m_IsCopied, false);
	const std::vector<std::pair<uint32_t, vec2>> starts = std::exchange(m_Starts, {});
	const std::optional<Wire> between = std::exchange(m_Between, {});
	for (const auto& [id, start] : starts)
	{
		if (isTakenBack)
			Place(id, start);
		else if (const Node* node = Find(id))
			hasMoved |= node->Position != start;
	}
	if (between && !isTakenBack)
	{
		PutBetween(starts[0].first, *between);
		Commit("Put a node into a wire");
	}
	else if (isCopied)
		Commit(starts.size() == 1 ? "Duplicate node" : "Duplicate nodes");
	else if (hasMoved)
		Commit(starts.size() == 1 ? "Move node" : "Move nodes");
}

void NodeCanvas::Press(ImVec2 at)
{
	const ImGuiIO& io = ImGui::GetIO();
	CanvasView& view = View();
	m_Over = EndAt(io.MousePos);
	m_From = at;
	m_FromScreen = io.MousePos;
	m_IsMore = io.KeyShift || io.KeyCtrl;
	if (m_Over.Socket)
	{
		m_Loose = m_Over;
		m_Taken.reset();
		if (!m_Over.IsOutput) // A wire that is there comes off, and hangs on its other end.
			if (const Wire* wire = WireInto(m_Over))
			{
				m_Taken = *wire;
				m_Loose = wire->From;
			}
		m_Act = Act::Wire;
		return;
	}
	if (!m_Over)
	{
		if (!m_IsMore)
			view.Pick(0);
		m_Act = Act::Box;
		return;
	}
	if (!m_IsMore && ImGui::IsMouseDoubleClicked(0))
	{
		if (at.y < Find(m_Over.Node)->Position.y + s_TitleHeight)
		{
			view.Pick(m_Over.Node);
			OpenRename();
			return;
		}
		if (OpenNode(m_Over.Node))
			return;
	}
	m_WasPicked = view.IsPicked(m_Over.Node);
	if (m_IsMore || !m_WasPicked)
		view.Pick(m_Over.Node, m_IsMore);
	else
		view.Active = m_Over.Node;
	Raise(m_Over.Node);
	m_Act = Act::Press;
}

void NodeCanvas::UseMouse(bool isPressed)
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
		m_Act = m_Button == 1 && io.KeyCtrl ? Act::Cut : Act::Pan;
		m_HasGone = m_Button == 2;
		m_FromScreen = mouse;
		m_Cut.assign(1, mouse);
		ImGui::SetWindowFocus();
		return;
	}
	switch (m_Act)
	{
	case Act::None:
		if (isPressed)
			Press(at);
		break;
	case Act::Press:
		if (!ImGui::IsMouseDown(0))
		{
			if (m_WasPicked && !m_IsMore) // A click on one of several: only that one.
				view.Pick(m_Over.Node);
			m_Act = Act::None;
		}
		else if (DistanceOf(mouse, m_FromScreen) > Pixels(3) && view.IsPicked(m_Over.Node))
		{
			BeginMove();
			m_IsCopied = false;
			m_Act = Act::Move;
			MoveBy(by);
		}
		break;
	case Act::Move:
		if (isEscape)
			EndMove(true);
		else
		{
			MoveBy(by);
			if (!ImGui::IsMouseDown(0))
			{
				Measure();
				EndMove(false);
			}
		}
		break;
	case Act::Grab:
		if (m_Starts.empty())
		{
			BeginMove();
			m_From = at;
			break;
		}
		if (isEscape || ImGui::IsMouseClicked(1))
			EndMove(true);
		else
		{
			MoveBy(by);
			if (ImGui::IsMouseClicked(0) || ImGui::IsKeyPressed(ImGuiKey_Enter, false))
			{
				Measure();
				EndMove(false);
			}
		}
		break;
	case Act::Box:
		if (ImGui::IsMouseDown(0))
			break;
		m_Act = Act::None;
		if (DistanceOf(mouse, m_FromScreen) > Pixels(3))
			PickInBox(at);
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
		m_PutFor = {};
		if (const NodeEnd end = EndAt(mouse))
		{
			if (view.IsPicked(end.Node))
				view.Active = end.Node;
			else
				view.Pick(end.Node);
			OpenNodeMenu(mouse);
		}
		else
			OpenAddMenu(mouse);
		break;
	case Act::Cut:
		if (DistanceOf(mouse, m_Cut.back()) > Pixels(3))
			m_Cut.push_back(mouse);
		if (ImGui::IsMouseDown(1))
			break;
		m_Act = Act::None;
		Cut();
		break;
	}
}

void NodeCanvas::PickInBox(ImVec2 at)
{
	const vec2 low = glm::min(ToVec(m_From), ToVec(at)), high = glm::max(ToVec(m_From), ToVec(at));
	for (const Node& node : m_Nodes)
	{
		const vec2 end = node.Position + node.Size;
		if (node.Position.x < high.x && end.x > low.x && node.Position.y < high.y && end.y > low.y &&
			!View().IsPicked(node.Id))
			View().Pick(node.Id, true);
	}
}

void NodeCanvas::Cut()
{
	std::vector<Wire> cut;
	for (const Wire& wire : m_Wires)
		if (AreCrossing(LineOf(wire), m_Cut))
			cut.push_back(wire);
	for (const Wire& wire : cut)
		Separate(wire);
	if (!cut.empty())
		Commit(cut.size() == 1 ? "Cut a wire" : "Cut wires");
}

void NodeCanvas::DropWire()
{
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	if (!Find(m_Loose.Node))
		return;
	NodeEnd to = EndAt(mouse);
	if (to && !to.Socket && to.Node != m_Loose.Node) // On the node itself: where it fits.
	{
		to.IsOutput = !m_Loose.IsOutput;
		to.Socket = FindFit(to.Node, m_Loose);
	}
	if (to.Socket && to.IsOutput != m_Loose.IsOutput)
	{
		const NodeEnd &output = m_Loose.IsOutput ? m_Loose : to, &input = m_Loose.IsOutput ? to : m_Loose;
		if (!m_Taken || m_Taken->To != input) // Else it is back where it was.
			Join(output, input, m_Taken);
		return;
	}
	if (m_Taken && !to)
	{
		const std::string label = "Disconnect " + NameOfEnd(m_Taken->To);
		Separate(*m_Taken);
		Commit(label);
		return;
	}
	// In the open: there comes a new node for it.
	if (!to && !m_Taken && DistanceOf(mouse, m_FromScreen) > Pixels(12) &&
		ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High, false))
	{
		m_PutFor = m_Loose;
		m_PutAt = ToVec(m_Paper.ToPaper(mouse));
		OpenAddMenu(mouse);
	}
}

// --- the keys ---

void NodeCanvas::UseKeys()
{
	const ImGuiIO& io = ImGui::GetIO();
	if (m_Workspace.InUse != m_Panel || m_Workspace.HasGameInput || io.WantTextInput || IsBusy() ||
		ImGui::IsMouseDown(0) || IsMenuOpening() ||
		ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		return;
	const auto isPressed = [](ImGuiKeyChord keys) { return ImGui::IsKeyChordPressed(keys); };
	const bool isAny = !View().Picked.empty();
	const bool isInside = ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High);
	if (isPressed(ImGuiKey_Home))
		Frame(true);
	else if (isPressed(ImGuiKey_F))
		Frame(!isAny);
	else if (isPressed(ImGuiKey_A) || isPressed(ImGuiMod_Ctrl | ImGuiKey_A))
		PickAll();
	else if (isPressed(ImGuiMod_Alt | ImGuiKey_A) || isPressed(ImGuiKey_Escape))
		View().Pick(0);
	else if (isPressed(ImGuiMod_Ctrl | ImGuiKey_C))
		Copy();
	else if (m_Workspace.IsEditing())
	{
		if (isPressed(ImGuiMod_Shift | ImGuiKey_A))
		{
			const ImVec2 at = isInside ? io.MousePos : ImVec2(Middle().x - Pixels(110), m_Paper.Low.y + Pixels(20));
			m_PutFor = {};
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

// --- what is seen of it, but the nodes ---

void NodeCanvas::DrawWireOf(const Wire& wire, std::span<const ImVec2> line, bool isBright)
{
	DrawWire(ImGui::GetWindowDrawList(), line, ColorOfEnd(wire.From), ColorOfEnd(wire.To), m_Paper.Unit, isBright);
}

void NodeCanvas::DrawWires()
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	for (const Wire& wire : m_Wires)
		if (m_Act != Act::Wire || m_Taken != wire)
			DrawWireOf(wire, LineOf(wire),
				m_Between == wire || (m_Act == Act::None && (m_Over == wire.From || m_Over == wire.To)));
	if (m_Act != Act::Wire || !Find(m_Loose.Node))
		return;
	const std::optional<NodeEnd> aimed = AimedAt(); // It jumps to where it would go.
	const ImVec2 start = PlaceOf(m_Loose), end = aimed ? PlaceOf(*aimed) : ImGui::GetIO().MousePos;
	const ImU32 color = ColorOfEnd(m_Loose), other = aimed ? ColorOfEnd(*aimed) : color;
	if (m_Loose.IsOutput)
		DrawWire(list, WireLine(start, end, m_Paper.Unit), color, other, m_Paper.Unit, true);
	else
		DrawWire(list, WireLine(end, start, m_Paper.Unit), other, color, m_Paper.Unit, true);
	list->AddCircleFilled(end, std::max(Pixels(3), 4.5f * m_Paper.Unit), other);
}

void NodeCanvas::DrawMap()
{
	std::vector<MapBox> boxes;
	for (const Node& node : m_Nodes)
	{
		const vec2 end = node.Position + node.Size;
		boxes.push_back({{node.Position.x, node.Position.y}, {end.x, end.y},
			Mixed(ColorOnMap(node.Id), s_Colors.Bright, View().IsPicked(node.Id) ? 0.45f : 0.12f)});
	}
	ImVec4 place{};
	DrawMinimap(m_Paper, boxes, IsBusy(), View().Corner, place);
	m_OnTop.push_back(place);
}

} // namespace Engine::Editor::Ui
