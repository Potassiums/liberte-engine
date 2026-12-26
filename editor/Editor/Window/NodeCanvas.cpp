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

const NodeCanvas::Wire* NodeCanvas::WireFor(uint32_t node, ImVec2 low, ImVec2 high) const
{
	const Wire* best = nullptr;
	float nearest = std::numeric_limits<float>::max();
	for (const Wire& wire : m_Wires)
		if (const float distance = EntersBox(LineOf(wire), low, high);
			distance >= 0 && distance < nearest && CanGoBetween(node, wire))
		{
			nearest = distance;
			best = &wire;
		}
	return best;
}

std::optional<NodeEnd> NodeCanvas::AimedAt() const
{
	const NodeEnd to = m_Act == Act::Wire ? EndAt(ImGui::GetIO().MousePos) : NodeEnd();
	const bool isOther = to.Socket && to.IsOutput != m_Loose.IsOutput;
	return isOther && (m_Loose.IsOutput ? CanJoin(m_Loose, to) : CanJoin(to, m_Loose)) ? std::optional(to)
																					   : std::nullopt;
}

void NodeCanvas::Frame(bool isAll)
{
	std::vector<Node> nodes; // As they are after whatever was done to them just now.
	std::vector<Wire> wires;
	Gather(nodes, wires);
	vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
	std::vector<Part> parts;
	for (const Node& node : nodes)
		if (isAll || View().IsPicked(node.Id))
		{
			parts.push_back({node.Position, node.Position + node.Size});
			low = glm::min(low, parts.back().Low);
			high = glm::max(high, parts.back().High);
		}
	FrameBox(low, high, parts);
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

void NodeCanvas::DrawNodes(ImVec2 size, const std::string& key)
{
	m_Key = key;
	DrawCanvas(size);
}

void NodeCanvas::Aim(bool isFree)
{
	m_Over = isFree ? EndAt(ImGui::GetIO().MousePos) : NodeEnd();
}

void NodeCanvas::DrawThings()
{
	if (!Find(m_Over.Node)) // It was deleted just now.
		m_Over = {};
	DrawWires();
	ImGui::PushID(m_Key.c_str());
	{
		// Only the uppermost node under the pointer may light up, and none while something is dragged. Menus that one
		// of them has opened are other windows.
		ImGuiContext& context = *ImGui::GetCurrentContext();
		ImGuiWindow* hovered = context.HoveredWindow;
		const Zoomed zoomed(View().Zoom);
		for (size_t i = 0; i < m_Nodes.size(); i++)
		{
			const bool isIt = m_Act == Act::None && m_Over.Node == m_Nodes[i].Id && !m_Over.Socket && IsUnderMouse();
			if (!isIt && hovered == ImGui::GetCurrentWindow())
				context.HoveredWindow = nullptr;
			DrawNode(i);
			context.HoveredWindow = hovered;
		}
	}
	ImGui::PopID();
	CommitFields(); // After all of them were drawn, since the nodes are other ones then.
}

void NodeCanvas::DrawHint()
{
	if (m_Act == Act::None && m_Over.Socket && ImGui::IsWindowHovered())
		DrawSocketHint(m_Over);
}

// --- the mouse ---

std::optional<vec2> NodeCanvas::PositionOf(uint32_t id) const
{
	const Node* node = Find(id);
	return node ? std::optional(node->Position) : std::nullopt;
}

Canvas::Act NodeCanvas::Press(ImVec2 at)
{
	CanvasView& view = View();
	m_Over = EndAt(ImGui::GetIO().MousePos);
	m_Pressed = m_Over.Node;
	m_Taken.reset();
	m_Between.reset();
	if (m_Over.Socket)
	{
		m_Loose = m_Over;
		if (!m_Over.IsOutput) // A wire that is there comes off, and hangs on its other end.
			if (const Wire* wire = WireInto(m_Over))
			{
				m_Taken = *wire;
				m_Loose = wire->From;
			}
		return Act::Wire;
	}
	if (!m_Over)
		return Act::Box;
	if (!m_IsMore && ImGui::IsMouseDoubleClicked(0))
	{
		if (OpenNode(m_Over.Node))
			return Act::None;
		if (at.y < Find(m_Over.Node)->Position.y + s_TitleHeight)
		{
			view.Pick(m_Over.Node);
			OpenRename();
			return Act::None;
		}
	}
	Raise(m_Over.Node);
	return Act::Press;
}

void NodeCanvas::WhileMoved(vec2 by)
{
	// One that hangs on nothing, over a wire: it would go in between.
	m_Between.reset();
	const uint32_t id = m_Starts[0].first;
	const auto isOfIt = [&](const Wire& wire) { return wire.From.Node == id || wire.To.Node == id; };
	const Node* node = Find(id);
	if (!node || m_Starts.size() != 1 || std::ranges::any_of(m_Wires, isOfIt))
		return;
	const vec2 low = glm::round(m_Starts[0].second + by), high = low + node->Size;
	if (const Wire* wire = WireFor(id, m_Paper.ToScreen(low.x, low.y), m_Paper.ToScreen(high.x, high.y)))
		m_Between = *wire;
}

void NodeCanvas::EndMove(std::span<const uint32_t> ids, bool hasMoved, bool isCopied, bool isTakenBack)
{
	const std::optional<Wire> between = std::exchange(m_Between, {});
	if (between && !isTakenBack)
	{
		PutBetween(ids[0], *between);
		Commit("Put a node into a wire");
	}
	else if (isCopied)
		Commit(ids.size() == 1 ? "Duplicate node" : "Duplicate nodes");
	else if (hasMoved)
		Commit(ids.size() == 1 ? "Move node" : "Move nodes");
}

void NodeCanvas::PickInBox(vec2 low, vec2 high)
{
	for (const Node& node : m_Nodes)
	{
		const vec2 end = node.Position + node.Size;
		if (node.Position.x < high.x && end.x > low.x && node.Position.y < high.y && end.y > low.y &&
			!View().IsPicked(node.Id))
			View().Pick(node.Id, true);
	}
}

void NodeCanvas::CutAlong(std::span<const ImVec2> line)
{
	std::vector<Wire> cut;
	for (const Wire& wire : m_Wires)
		if (AreCrossing(LineOf(wire), line))
			cut.push_back(wire);
	for (const Wire& wire : cut)
		Separate(wire);
	if (!cut.empty())
		Commit(cut.size() == 1 ? "Cut a wire" : "Cut wires");
}

void NodeCanvas::OpenMenuFor(ImVec2 at)
{
	m_PutFor = {};
	const NodeEnd end = EndAt(at);
	if (!end)
	{
		if (m_Workspace.IsEditing())
			OpenAddMenu(at);
		return;
	}
	if (View().IsPicked(end.Node))
		View().Active = end.Node;
	else
		View().Pick(end.Node);
	OpenNodeMenu(at);
}

void NodeCanvas::MakeRoom(uint32_t id, const Wire& wire)
{
	constexpr float gap = 40;
	const Node &node = *Find(id), &from = *Find(wire.From.Node), &to = *Find(wire.To.Node);
	const float left = std::max(node.Position.x, from.Position.x + from.Size.x + gap),
				by = std::ceil(left + node.Size.x + gap - to.Position.x);
	Place(id, {left, node.Position.y});
	if (by <= 0)
		return;
	std::vector<uint32_t> after{to.Id}; // And all that comes of it.
	for (size_t i = 0; i < after.size(); i++)
		for (const Wire& other : m_Wires)
			if (other.From.Node == after[i] && std::ranges::find(after, other.To.Node) == after.end())
				after.push_back(other.To.Node);
	for (const uint32_t one : after)
		Place(one, Find(one)->Position + vec2(by, 0));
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
	if (!to && !m_Taken && m_Workspace.IsEditing() && DistanceOf(mouse, m_FromScreen) > Pixels(12) &&
		ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High, false))
	{
		m_PutFor = m_Loose;
		m_PutAt = ToVec(m_Paper.ToPaper(mouse));
		OpenNodesMenu(mouse);
	}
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

std::vector<MapBox> NodeCanvas::BoxesOnMap()
{
	std::vector<MapBox> boxes;
	for (const Node& node : m_Nodes)
	{
		const vec2 end = node.Position + node.Size;
		const bool isPicked = View().IsPicked(node.Id);
		boxes.push_back({{node.Position.x, node.Position.y}, {end.x, end.y},
			Mixed(ColorOnMap(node.Id), s_Colors.Bright, isPicked ? 0.45f : 0.12f)});
	}
	return boxes;
}

} // namespace Engine::Editor::Ui
