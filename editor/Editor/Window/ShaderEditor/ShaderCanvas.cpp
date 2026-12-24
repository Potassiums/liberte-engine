// The canvas of the Shader Editor: where its nodes are, their wires, and what the mouse and the keys do with them.
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/ShaderEditor/ShaderPanel.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

vec2 ToVec(ImVec2 at)
{
	return {at.x, at.y};
}

bool IsInside(ImVec2 point, ImVec2 low, ImVec2 high)
{
	return point.x >= low.x && point.x < high.x && point.y >= low.y && point.y < high.y;
}

} // namespace

// --- where things are ---

void ShaderPanel::Measure()
{
	const ShaderDesk::View& view = m_Desk.Now();
	m_Paper.Corner = view.Corner;
	m_Paper.Unit = view.Zoom * ThemeScale();
	m_Shapes.clear();
	for (const ShaderNode& node : m_Desk.Graph.Nodes)
		m_Shapes.push_back(ShapeOf(m_Desk.Graph, node));
}

ImVec2 ShaderPanel::PlaceOf(const NodeEnd& end) const
{
	const std::vector<ShaderNode>& nodes = m_Desk.Graph.Nodes;
	const size_t index = static_cast<size_t>(std::ranges::find(nodes, end.Node, &ShaderNode::Id) - nodes.begin());
	if (index >= m_Shapes.size() || !end.Socket)
		return {};
	const NodeShape& shape = m_Shapes[index];
	const vec2 at = nodes[index].Position;
	return m_Paper.ToScreen(at.x + (end.IsOutput ? shape.Size.x : 0),
		at.y + (end.IsOutput ? shape.YOfOutput(*end.Socket) : shape.YOfInput(*end.Socket)));
}

NodeEnd ShaderPanel::EndAt(ImVec2 point) const
{
	const float reach = std::max(Pixels(7), 9 * m_Paper.Unit);
	for (size_t i = m_Shapes.size(); i-- > 0;)
	{
		const ShaderNode& node = m_Desk.Graph.Nodes[i];
		const NodeShape& shape = m_Shapes[i];
		const ImVec2 low = m_Paper.ToScreen(node.Position.x, node.Position.y),
					 high = m_Paper.ToScreen(node.Position.x + shape.Size.x, node.Position.y + shape.Size.y);
		if (!IsInside(point, {low.x - reach, low.y - reach}, {high.x + reach, high.y + reach}))
			continue;
		NodeEnd best;
		float nearest = reach;
		for (const NodeRow& row : shape.Rows)
		{
			const bool isOutput = row.Is == NodeRow::What::Output;
			if (!isOutput && (row.Is != NodeRow::What::Input || !InfoOf(node.Kind).Inputs[row.Index].HasPin))
				continue;
			const NodeEnd end{node.Id, row.Index, isOutput};
			if (const float distance = DistanceOf(point, PlaceOf(end)); distance < nearest)
			{
				nearest = distance;
				best = end;
			}
		}
		if (best)
			return best;
		if (IsInside(point, low, high))
			return {node.Id, {}, false};
	}
	return {};
}

std::span<const ImVec2> ShaderPanel::LineOf(const ShaderWire& wire) const
{
	const ShaderNode &from = *m_Desk.Graph.Find(wire.From), &to = *m_Desk.Graph.Find(wire.To);
	return WireLine(PlaceOf({wire.From, InfoOf(from.Kind).FindOutput(wire.Output), true}),
		PlaceOf({wire.To, InfoOf(to.Kind).FindInput(wire.Input), false}), m_Paper.Unit);
}

const ShaderWire* ShaderPanel::WireUnder(ImVec2 low, ImVec2 high) const
{
	const ShaderWire* best = nullptr;
	float nearest = std::numeric_limits<float>::max();
	for (const ShaderWire& wire : m_Desk.Graph.Wires)
		if (const float distance = EntersBox(LineOf(wire), low, high); distance >= 0 && distance < nearest)
		{
			nearest = distance;
			best = &wire;
		}
	return best;
}

void ShaderPanel::Frame(bool isAll)
{
	vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
	for (const ShaderNode& node : m_Desk.Graph.Nodes)
		if (isAll || m_Desk.IsPicked(node.Id))
		{
			low = glm::min(low, node.Position);
			high = glm::max(high, node.Position + ShapeOf(m_Desk.Graph, node).Size);
		}
	if (high.x < low.x)
		return;
	ShaderDesk::View& view = m_Desk.Now();
	const vec2 room = (ToVec(m_Paper.High) - ToVec(m_Paper.Low)) / ThemeScale(), size = high - low,
			   middle = (low + high) / 2.0f;
	view.Zoom = ZoomThatFits(std::min((room.x - 48) / size.x, (room.y - 64) / size.y));
	// A little lower than the middle, because of the line at the top that says whose nodes they are.
	view.Corner = {middle.x - room.x / view.Zoom / 2, middle.y - (room.y + 20) / view.Zoom / 2};
	m_Workspace.StayAwake();
}

void ShaderPanel::ZoomTo(float zoom, ImVec2 still)
{
	if (!m_Desk.HasNodes())
		return;
	ShaderDesk::View& view = m_Desk.Now();
	const ImVec2 at = m_Paper.ToPaper(still);
	const float unit = zoom * ThemeScale();
	view.Zoom = zoom;
	view.Corner = {at.x - (still.x - m_Paper.Low.x) / unit, at.y - (still.y - m_Paper.Low.y) / unit};
	m_Workspace.StayAwake();
}

// --- the canvas ---

void ShaderPanel::DrawCanvas(ImVec2 size)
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
	ShaderDesk::View& view = m_Desk.Now();
	m_Paper.Low = ImGui::GetWindowPos();
	m_Paper.High = {m_Paper.Low.x + size.x, m_Paper.Low.y + size.y};
	if (view.IsFramed && m_Size.x > 0) // What was in the middle stays there when the panel becomes another size.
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
	Measure();

	ImGui::SetCursorScreenPos(m_Paper.Low);
	ImGui::SetNextItemAllowOverlap();
	ImGui::InvisibleButton("canvas", size);
	NameItem(ImGui::GetItemID(), "canvas");
	const bool isPressed = ImGui::IsItemActivated() && ImGui::IsMouseClicked(0);
	if (ImGui::BeginDragDropTarget()) // A texture out of the Content Browser.
	{
		if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(s_AssetPayload))
		{
			const AssetId id = *static_cast<const AssetId*>(payload->Data);
			const AssetEntry* entry = m_Workspace.Edited.Assets().Find(id);
			if (entry && entry->Kind == "Texture")
			{
				m_PutAt = ToVec(m_Paper.ToPaper(io.MousePos));
				m_PutFor = {};
				AddNode(ShaderNodeKind::ImageTexture, id);
				Measure();
			}
			else
				m_Workspace.Say("Only textures can be put here", LogLevel::Warning);
		}
		ImGui::EndDragDropTarget();
	}
	const bool isInside = ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High) && ImGui::IsWindowHovered();
	// What lies on top of the nodes keeps the pointer to itself. What was pressed stays until it is let go.
	const bool isCovered = std::ranges::any_of(m_OnTop,
		[&](const ImVec4& place) { return ImGui::IsMouseHoveringRect({place.x, place.y}, {place.z, place.w}); });
	if (m_Act != Act::Press)
		m_Over = m_Act == Act::None && !isCovered && ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High) &&
						 ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
					 ? EndAt(io.MousePos)
					 : NodeEnd();
	if (isInside && io.MouseWheel != 0 && m_Act != Act::Box)
		ZoomTo(ZoomStep(view.Zoom, io.MouseWheel > 0 ? 1 : -1), io.MousePos);
	const bool wasBusy = m_Act != Act::None; // The Esc that ends something ends only that.
	UseMouse(isPressed);
	if (!wasBusy)
		UseKeys();
	if (!m_Desk.Graph.Find(m_Over.Node)) // It was deleted just now.
		m_Over = {};
	Measure();

	if (settings.Grid)
		DrawDots(list, m_Paper, settings.Step);
	DrawWires();
	m_Changed.reset();
	ImGui::PushID(m_Desk.Shader().ToText().c_str()); // The nodes of two shaders have the same numbers.
	{
		// Only the uppermost node under the pointer may light up, and none while something is dragged. Menus that one
		// of them has opened are other windows.
		ImGuiContext& context = *ImGui::GetCurrentContext();
		ImGuiWindow* hovered = context.HoveredWindow;
		const Zoomed zoomed(view.Zoom);
		for (size_t i = 0; i < m_Desk.Graph.Nodes.size() && i < m_Shapes.size(); i++)
		{
			const bool isFree =
				m_Act == Act::None && m_Over.Node == m_Desk.Graph.Nodes[i].Id && !m_Over.Socket && !isCovered;
			if (!isFree && hovered == ImGui::GetCurrentWindow())
				context.HoveredWindow = nullptr;
			DrawNode(i);
			context.HoveredWindow = hovered;
		}
	}
	ImGui::PopID();
	if (m_Changed || m_IsChangeDone) // After all of them were drawn, since the nodes are other ones then.
		m_Desk.Commit(m_Changed.value_or("Change node"), m_IsChangeDone);
	m_IsChangeDone = false;

	if (m_Act == Act::Box)
		DrawBox(list, m_Paper.ToScreen(m_From.x, m_From.y), io.MousePos);
	if (m_Act == Act::Cut && m_Cut.size() > 1)
		list->AddPolyline(m_Cut.data(), int(m_Cut.size()), s_Colors.Bad, Pixels(2));
	m_OnTop = {};
	if (settings.Minimap && size.x > Pixels(420) && size.y > Pixels(200))
		DrawMap();
	DrawRemarks();
	PanAtEdge();
	if (isInside && m_Act == Act::None && m_Over.Socket)
		DrawSocketHint();
	ImGui::EndChild();
}

void ShaderPanel::PanAtEdge()
{
	if ((m_Act != Act::Wire && m_Act != Act::Box && m_Act != Act::Move) ||
		ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High, false))
		return;
	const ImGuiIO& io = ImGui::GetIO();
	const float most = Pixels(60), speed = 12 * io.DeltaTime / m_Paper.Unit;
	const auto beyond = [&](float at, float low, float high)
	{ return std::clamp(at - std::clamp(at, low, high), -most, most) * speed; };
	ImVec2& corner = m_Desk.Now().Corner;
	corner.x += beyond(io.MousePos.x, m_Paper.Low.x, m_Paper.High.x);
	corner.y += beyond(io.MousePos.y, m_Paper.Low.y, m_Paper.High.y);
}

// --- the mouse ---

void ShaderPanel::BeginMove()
{
	const ShaderDesk::View& view = m_Desk.Now();
	m_Starts.clear();
	for (const uint32_t id : view.Picked)
		if (const ShaderNode* node = m_Desk.Graph.Find(id); node && id != view.Active)
			m_Starts.push_back({id, node->Position});
	if (const ShaderNode* node = m_Desk.Graph.Find(view.Active))
		m_Starts.push_back({view.Active, node->Position});
}

void ShaderPanel::MoveBy(vec2 by)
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
		if (ShaderNode* node = m_Desk.Graph.Find(id))
			node->Position = glm::round(start + by);

	// One that hangs on nothing, over a wire: it would go in between.
	m_Between.reset();
	const uint32_t id = m_Starts[0].first;
	const auto isOfIt = [&](const ShaderWire& wire) { return wire.From == id || wire.To == id; };
	if (m_Starts.size() != 1 || std::ranges::any_of(m_Desk.Graph.Wires, isOfIt))
		return;
	const std::vector<ShaderNode>& nodes = m_Desk.Graph.Nodes;
	const size_t index = static_cast<size_t>(std::ranges::find(nodes, id, &ShaderNode::Id) - nodes.begin());
	if (index >= m_Shapes.size())
		return;
	const ShaderNode& node = nodes[index];
	const ShaderNodeInfo& info = InfoOf(node.Kind);
	if (!FittingSocket(info.Inputs, ShaderSort::Color) || info.Outputs.empty())
		return;
	const vec2 end = node.Position + m_Shapes[index].Size;
	if (const ShaderWire* wire =
			WireUnder(m_Paper.ToScreen(node.Position.x, node.Position.y), m_Paper.ToScreen(end.x, end.y)))
		m_Between = *wire;
}

void ShaderPanel::EndMove(bool isTakenBack)
{
	m_Act = Act::None;
	bool hasMoved = false;
	for (const auto& [id, start] : m_Starts)
		if (ShaderNode* node = m_Desk.Graph.Find(id))
		{
			if (isTakenBack)
				node->Position = start;
			hasMoved |= node->Position != start;
		}
	const bool isCopied = std::exchange(m_IsCopied, false);
	const std::optional<ShaderWire> between = std::exchange(m_Between, {});
	if (between && !isTakenBack)
	{
		m_Desk.PutBetween(m_Starts[0].first, *between);
		m_Desk.Commit("Put a node into a wire");
	}
	else if (isCopied)
		m_Desk.Commit(m_Starts.size() == 1 ? "Duplicate node" : "Duplicate nodes");
	else if (hasMoved)
		m_Desk.Commit(m_Starts.size() == 1 ? "Move node" : "Move nodes");
	m_Starts.clear();
}

void ShaderPanel::UseMouse(bool isPressed)
{
	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 mouse = io.MousePos, at = m_Paper.ToPaper(mouse);
	const vec2 by(at.x - m_From.x, at.y - m_From.y);
	ShaderDesk::View& view = m_Desk.Now();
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
		if (!isPressed)
			break;
		m_Over = EndAt(mouse);
		m_From = at;
		m_FromScreen = mouse;
		m_IsMore = io.KeyShift || io.KeyCtrl;
		if (m_Over.Socket)
		{
			m_Loose = m_Over;
			m_Taken.reset();
			if (!m_Over.IsOutput) // A wire that is there comes off, and hangs on its other end.
				if (const ShaderWire* wire = m_Desk.Graph.WireInto(m_Over.Node, m_Desk.SocketOf(m_Over).Name))
				{
					m_Taken = *wire;
					const ShaderNodeInfo& info = InfoOf(m_Desk.Graph.Find(wire->From)->Kind);
					m_Loose = {wire->From, info.FindOutput(wire->Output), true};
				}
			m_Act = Act::Wire;
		}
		else if (m_Over && !m_IsMore && ImGui::IsMouseDoubleClicked(0) &&
				 at.y < m_Desk.Graph.Find(m_Over.Node)->Position.y + s_NodeTitleHeight)
		{
			m_Desk.Pick(m_Over.Node);
			Open(Menu::Rename, {});
		}
		else if (m_Over)
		{
			m_WasPicked = m_Desk.IsPicked(m_Over.Node);
			if (m_IsMore || !m_WasPicked)
				m_Desk.Pick(m_Over.Node, m_IsMore);
			else
				view.Active = m_Over.Node;
			m_Desk.Raise(m_Over.Node);
			m_Act = Act::Press;
		}
		else
		{
			if (!m_IsMore)
				m_Desk.Pick(0);
			m_Act = Act::Box;
		}
		break;
	case Act::Press:
		if (!ImGui::IsMouseDown(0))
		{
			if (m_WasPicked && !m_IsMore) // A click on one of several: only that one.
				m_Desk.Pick(m_Over.Node);
			m_Act = Act::None;
		}
		else if (DistanceOf(mouse, m_FromScreen) > Pixels(3) && m_Desk.IsPicked(m_Over.Node))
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
				EndMove(false);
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
				EndMove(false);
		}
		break;
	case Act::Box:
	{
		if (ImGui::IsMouseDown(0))
			break;
		m_Act = Act::None;
		if (DistanceOf(mouse, m_FromScreen) <= Pixels(3))
			break;
		const vec2 low = glm::min(ToVec(m_From), ToVec(at)), high = glm::max(ToVec(m_From), ToVec(at));
		for (size_t i = 0; i < m_Shapes.size(); i++)
		{
			const ShaderNode& node = m_Desk.Graph.Nodes[i];
			const vec2 end = node.Position + m_Shapes[i].Size;
			if (node.Position.x < high.x && end.x > low.x && node.Position.y < high.y && end.y > low.y &&
				!m_Desk.IsPicked(node.Id))
				m_Desk.Pick(node.Id, true);
		}
		break;
	}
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
			view.Corner.x -= io.MouseDelta.x / m_Paper.Unit;
			view.Corner.y -= io.MouseDelta.y / m_Paper.Unit;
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
			if (m_Desk.IsPicked(end.Node))
				view.Active = end.Node;
			else
				m_Desk.Pick(end.Node);
			Open(Menu::Node, mouse);
		}
		else
			Open(Menu::Add, mouse);
		break;
	case Act::Cut:
	{
		if (DistanceOf(mouse, m_Cut.back()) > Pixels(3))
			m_Cut.push_back(mouse);
		if (ImGui::IsMouseDown(1))
			break;
		m_Act = Act::None;
		std::vector<ShaderWire> cut;
		for (const ShaderWire& wire : m_Desk.Graph.Wires)
			if (AreCrossing(LineOf(wire), m_Cut))
				cut.push_back(wire);
		for (const ShaderWire& wire : cut)
			m_Desk.Graph.Disconnect(wire.To, wire.Input);
		if (!cut.empty())
			m_Desk.Commit(cut.size() == 1 ? "Cut a wire" : "Cut wires");
		break;
	}
	}
}

void ShaderPanel::DropWire()
{
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const ShaderNode* from = m_Desk.Graph.Find(m_Loose.Node);
	if (!from)
		return;
	const ShaderSort sort = m_Desk.SocketOf(m_Loose).Sort;
	NodeEnd to = EndAt(mouse);
	if (to && !to.Socket &&
		to.Node != m_Loose.Node) // On the node itself: where it fits, first of all where it is free.
	{
		const ShaderNode& node = *m_Desk.Graph.Find(to.Node);
		const ShaderNodeInfo& info = InfoOf(node.Kind);
		to.IsOutput = !m_Loose.IsOutput;
		if (to.IsOutput)
			to.Socket = FittingSocket(info.Outputs, sort);
		else
			for (const bool isPicky : {true, false})
				for (size_t i = 0; i < info.Inputs.size() && !to.Socket; i++)
					if (const ShaderSocket& input = info.Inputs[i]; input.HasPin && UsesInput(node, i) &&
																	!m_Desk.Graph.WireInto(node.Id, input.Name) &&
																	(!isPicky || input.Sort == sort))
						to.Socket = i;
	}
	if (to.Socket && to.IsOutput != m_Loose.IsOutput)
	{
		const NodeEnd &output = m_Loose.IsOutput ? m_Loose : to, &input = m_Loose.IsOutput ? to : m_Loose;
		const bool isBack = m_Taken && m_Taken->To == input.Node && m_Taken->Input == m_Desk.SocketOf(input).Name;
		if (!isBack)
			m_Desk.Connect(output, input, m_Taken);
		return;
	}
	if (m_Taken && !to)
	{
		const ShaderNode& node = *m_Desk.Graph.Find(m_Taken->To);
		const ShaderNodeInfo& info = InfoOf(node.Kind);
		const std::string label =
			std::format("Disconnect {}: {}", TitleOf(node), info.Inputs[*info.FindInput(m_Taken->Input)].Title);
		m_Desk.Graph.Disconnect(m_Taken->To, m_Taken->Input);
		m_Desk.Commit(label);
		return;
	}
	// In the open: there comes a new node for it.
	if (!to && !m_Taken && DistanceOf(mouse, m_FromScreen) > Pixels(12) &&
		ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High, false))
	{
		m_PutFor = m_Loose;
		m_PutAt = ToVec(m_Paper.ToPaper(mouse));
		Open(Menu::Add, mouse);
	}
}

// --- the keys ---

void ShaderPanel::UseKeys()
{
	const ImGuiIO& io = ImGui::GetIO();
	if (m_Workspace.InUse != PanelId::ShaderEditor || m_Workspace.HasGameInput || io.WantTextInput ||
		m_Act != Act::None || ImGui::IsMouseDown(0) || m_ToOpen != Menu::None ||
		ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		return;
	const auto isPressed = [](ImGuiKeyChord keys) { return ImGui::IsKeyChordPressed(keys); };
	ShaderDesk::View& view = m_Desk.Now();
	const bool isAny = !view.Picked.empty(), canEdit = m_Workspace.IsEditing();
	const bool isInside = ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High);
	const ImVec2 middle{(m_Paper.Low.x + m_Paper.High.x) / 2, (m_Paper.Low.y + m_Paper.High.y) / 2};
	if (isPressed(ImGuiKey_Home))
		Frame(true);
	else if (isPressed(ImGuiKey_F))
		Frame(!isAny);
	else if (isPressed(ImGuiKey_A) || isPressed(ImGuiMod_Ctrl | ImGuiKey_A))
		m_Desk.PickAll();
	else if (isPressed(ImGuiMod_Alt | ImGuiKey_A) || isPressed(ImGuiKey_Escape))
		m_Desk.Pick(0);
	else if (isPressed(ImGuiMod_Ctrl | ImGuiKey_C))
		m_Desk.CopyPicked();
	else if (!canEdit)
		return;
	else if (isPressed(ImGuiMod_Shift | ImGuiKey_A))
	{
		Open(Menu::Add, isInside ? io.MousePos : ImVec2(middle.x - Pixels(110), m_Paper.Low.y + Pixels(20)));
		m_PutFor = {};
		m_PutAt = ToVec(m_Paper.ToPaper(m_MenuAt));
	}
	else if (isPressed(ImGuiKey_Delete) || isPressed(ImGuiKey_X))
		m_Desk.RemovePicked(false);
	else if (isPressed(ImGuiMod_Ctrl | ImGuiKey_X))
		m_Desk.RemovePicked(true);
	else if ((isPressed(ImGuiMod_Shift | ImGuiKey_D) || isPressed(ImGuiMod_Ctrl | ImGuiKey_D)) &&
			 m_Desk.CanPickedBeCopied())
	{
		m_Desk.DuplicatePicked();
		m_IsCopied = true;
		m_Starts.clear();
		m_Act = Act::Grab;
	}
	else if (isPressed(ImGuiKey_G) && isAny)
	{
		m_IsCopied = false;
		m_Starts.clear();
		m_Act = Act::Grab;
	}
	else if (isPressed(ImGuiKey_M))
		m_Desk.Turn("Mute", &ShaderNode::IsMuted);
	else if (isPressed(ImGuiKey_H))
		m_Desk.Turn("Fold", &ShaderNode::IsFolded);
	else if (isPressed(ImGuiKey_F2) && view.Active)
		Open(Menu::Rename, {});
	else if (isPressed(ImGuiMod_Ctrl | ImGuiKey_V))
		m_Desk.Paste(ToVec(m_Paper.ToPaper(isInside ? io.MousePos : middle)));
}

// --- what is seen of it, but the nodes ---

void ShaderPanel::DrawWires()
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ShaderGraph& graph = m_Desk.Graph;
	for (const ShaderWire& wire : graph.Wires)
	{
		if (m_Act == Act::Wire && m_Taken == wire)
			continue;
		const ShaderNode &from = *graph.Find(wire.From), &to = *graph.Find(wire.To);
		const ShaderNodeInfo &source = InfoOf(from.Kind), &goal = InfoOf(to.Kind);
		const size_t output = *source.FindOutput(wire.Output), input = *goal.FindInput(wire.Input);
		const bool isOver = m_Over == NodeEnd{wire.From, output, true} || m_Over == NodeEnd{wire.To, input, false};
		const float opacity = from.IsMuted ? 0.45f : 1.0f;
		DrawWire(list, LineOf(wire), Fade(ColorOf(source.Outputs[output].Sort), opacity),
			Fade(ColorOf(goal.Inputs[input].Sort), opacity), m_Paper.Unit,
			m_Between == wire || (m_Act == Act::None && isOver));
	}
	if (m_Act != Act::Wire || !graph.Find(m_Loose.Node))
		return;
	ImVec2 end = ImGui::GetIO().MousePos;
	const ImU32 color = ColorOf(m_Desk.SocketOf(m_Loose).Sort);
	ImU32 other = color;
	if (const NodeEnd to = EndAt(end); to.Socket && to.IsOutput != m_Loose.IsOutput) // It jumps to where it would go.
	{
		end = PlaceOf(to);
		other = ColorOf(m_Desk.SocketOf(to).Sort);
	}
	const ImVec2 start = PlaceOf(m_Loose);
	if (m_Loose.IsOutput)
		DrawWire(list, WireLine(start, end, m_Paper.Unit), color, other, m_Paper.Unit, true);
	else
		DrawWire(list, WireLine(end, start, m_Paper.Unit), other, color, m_Paper.Unit, true);
	list->AddCircleFilled(end, std::max(Pixels(3), 4.5f * m_Paper.Unit), other);
}

void ShaderPanel::DrawMap()
{
	std::vector<MapBox> boxes;
	for (size_t i = 0; i < m_Shapes.size() && i < m_Desk.Graph.Nodes.size(); i++)
	{
		const ShaderNode& node = m_Desk.Graph.Nodes[i];
		const vec2 end = node.Position + m_Shapes[i].Size;
		boxes.push_back({{node.Position.x, node.Position.y}, {end.x, end.y},
			Mixed(ColorOf(InfoOf(node.Kind).Family), s_Colors.Bright, m_Desk.IsPicked(node.Id) ? 0.45f : 0.12f)});
	}
	DrawMinimap(m_Paper, boxes, m_Act != Act::None, m_Desk.Now().Corner, m_OnTop[0]);
}

void ShaderPanel::DrawSocketHint()
{
	const ShaderSocket& socket = m_Desk.SocketOf(m_Over);
	ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
	if (ImGui::IsAnyMouseDown() || !ImGui::BeginTooltip())
		return;
	ImGui::PushTextWrapPos(Pixels(320));
	ImGui::TextUnformatted(socket.Title.c_str());
	ImGui::SameLine(0, Pixels(8));
	ImGui::PushStyleColor(ImGuiCol_Text, ColorOf(socket.Sort));
	ImGui::TextUnformatted(socket.Sort == ShaderSort::Color    ? "Colour"
						   : socket.Sort == ShaderSort::Vector ? "Vector"
															   : "Value");
	ImGui::PopStyleColor();
	if (*socket.Note)
		ImGui::TextDisabled("%s", socket.Note);
	ImGui::PopTextWrapPos();
	ImGui::EndTooltip();
}

void ShaderPanel::DrawRemarks()
{
	// Whose nodes these are: the entity's, the material's.
	ImDrawList* list = ImGui::GetWindowDrawList();
	float x = m_Paper.Low.x + Pixels(12);
	const float y = m_Paper.Low.y + Pixels(6), line = Pixels(24), glyph = Pixels(14), end = m_Paper.High.x;
	const auto draw = [&](Icon icon, std::string_view text, bool isLast)
	{
		if (x > end - Pixels(60))
			return;
		DrawIcon(list, icon, {x, std::floor(y + (line - glyph) / 2)}, glyph, s_Colors.Dim);
		x += glyph + Pixels(5);
		const float width = std::min(TextWidth(text), end - Pixels(20) - x);
		TextIn(list, {x, y}, {x + width + 1, y + line}, text, isLast ? s_Colors.Text : s_Colors.Dim);
		x += width + Pixels(7);
		if (isLast)
			return;
		DrawIcon(list, Icon::Right, {x, std::floor(y + (line - Pixels(9)) / 2)}, Pixels(9), s_Colors.Faint);
		x += Pixels(16);
	};
	const World& world = m_Workspace.Edited.Shown();
	if (const Entity entity = world.Find(m_Desk.Object()); entity != Entity::None)
		draw(Icon::Cube, world.NameOf(entity), false);
	if (m_Desk.Material())
		draw(Icon::Sphere, m_Desk.NameOf(m_Desk.Material()), false);
	draw(Icon::Nodes, m_Desk.NameOf(m_Desk.Shader()), true);

	// How far it is. Most are there before anybody could read that they are being made.
	const bool isMaking = m_Report.Is == CompiledShaders::State::Making, isWrong = !m_Report.Problems.empty();
	const double now = ImGui::GetTime();
	if (!isMaking)
		m_MakingSince = now;
	else
		m_Workspace.StayAwake();
	if (isMaking ? now - m_MakingSince < 0.35 : !isWrong)
		return;
	const ShaderProblem problem = isMaking ? ShaderProblem() : m_Report.Problems.front();
	const std::string text = isMaking ? "Making the shader" : problem.Message.substr(0, problem.Message.find('\n'));
	const float height = Pixels(26), width = std::min(TextWidth(text) + Pixels(42), end - m_Paper.Low.x - Pixels(220));
	if (width < Pixels(60))
		return;
	const ImVec2 low{m_Paper.Low.x + Pixels(10), m_Paper.High.y - height - Pixels(10)},
		high{low.x + width, low.y + height};
	list->AddRectFilled(low, high, s_Colors.Popup, Pixels(4));
	list->AddRect(low, high, isMaking ? s_Colors.Edge : Fade(s_Colors.Bad, 0.8f), Pixels(4));
	DrawIcon(list, isMaking ? Icon::Clock : Icon::Error, {low.x + Pixels(9), std::floor((low.y + high.y - glyph) / 2)},
		glyph, isMaking ? s_Colors.Dim : s_Colors.Bad);
	TextIn(list, {low.x + Pixels(30), low.y}, {high.x - Pixels(8), high.y}, text,
		isMaking ? s_Colors.Text : s_Colors.Bright);
	if (isMaking)
		return;
	m_OnTop[1] = {low.x, low.y, high.x, high.y};
	ImGui::SetCursorScreenPos(low);
	if (ImGui::InvisibleButton("shader error", {width, height}) && m_Desk.Graph.Find(problem.Node))
	{
		m_Desk.Pick(problem.Node);
		Frame(false);
	}
	NameItem(ImGui::GetItemID(), "shader error");
	Hint(problem.Message);
}

} // namespace Engine::Editor::Ui
