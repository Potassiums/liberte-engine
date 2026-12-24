// What lies on the canvas of the Animation Graph, for the one that has the mouse and the keys: NodeCanvas.
#include "Editor/Window/Animation/GraphPanel.h"
#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

void GraphPanel::Gather(std::vector<Node>& nodes, std::vector<Wire>& wires)
{
	static_assert(s_TitleHeight == s_GraphTitleHeight);
	const AnimationGraph& graph = m_Desk.Graph;
	m_Drawn.clear();
	for (const GraphNode& node : graph.Nodes)
	{
		if (node.State != m_Desk.Sheet())
			continue;
		const Drawn& drawn =
			m_Drawn.emplace_back(Drawn{node.Id, ShapeOf(graph, node), InputsOf(node), SortOf(graph, node)});
		Node& out = nodes.emplace_back(Node{node.Id, node.Position, drawn.Shape.Size, {}});
		if (drawn.Gives && !node.IsFolded)
			out.Sockets.push_back({0, true, GraphShape::YOfOutput()});
		for (const GraphRow& row : drawn.Shape.Rows)
			if (row.Is == GraphRow::What::Input && drawn.Inputs[row.Index].HasPin)
				out.Sockets.push_back({row.Index, false, drawn.Shape.YOfInput(row.Index)});
			else if (row.Is == GraphRow::What::More)
				out.Sockets.push_back({drawn.Inputs.size(), false, row.Y + row.Height / 2});
	}
	for (const GraphWire& wire : graph.Wires)
		if (const Drawn* to = FindDrawn(wire.To))
		{
			const auto input = std::ranges::find(to->Inputs, wire.Input, &GraphSocket::Name) - to->Inputs.begin();
			wires.push_back({{wire.From, 0, true}, {wire.To, static_cast<size_t>(input), false}});
		}
}

const GraphPanel::Drawn* GraphPanel::FindDrawn(uint32_t node) const
{
	const auto found = std::ranges::find(m_Drawn, node, &Drawn::Id);
	return found == m_Drawn.end() ? nullptr : &*found;
}

GraphSort GraphPanel::SortOfEnd(const NodeEnd& end) const
{
	const Drawn* drawn = FindDrawn(end.Node);
	if (!drawn || !end.Socket)
		return GraphSort::Pose;
	if (end.IsOutput)
		return drawn->Gives.value_or(GraphSort::Pose);
	return *end.Socket < drawn->Inputs.size() ? drawn->Inputs[*end.Socket].Sort : GraphSort::Pose;
}

GraphWire GraphPanel::OfGraph(const Wire& wire) const
{
	return {wire.From.Node, wire.To.Node, FindDrawn(wire.To.Node)->Inputs[*wire.To.Socket].Name};
}

std::string GraphPanel::NameOfEnd(const NodeEnd& end) const
{
	const std::string node = NameOf(*m_Desk.Graph.Find(end.Node));
	const Drawn& drawn = *FindDrawn(end.Node);
	return end.IsOutput || *end.Socket >= drawn.Inputs.size()
			   ? node
			   : std::format("{}: {}", node, drawn.Inputs[*end.Socket].Title);
}

ImU32 GraphPanel::ColorOnMap(uint32_t node) const
{
	return Mixed(s_GraphPlate, s_Colors.Bright, 0.12f + 0.45f * std::sqrt(WeightOf(node)));
}

// --- what becomes of it ---

void GraphPanel::Place(uint32_t id, vec2 at)
{
	if (GraphNode* node = m_Desk.Graph.Find(id))
		node->Position = at;
}

bool GraphPanel::CanGoBetween(uint32_t id, const Wire& wire) const
{
	const std::optional<GraphSort> gives = FindDrawn(id)->Gives;
	return gives == GraphSort::Pose && SortOfEnd(wire.From) == GraphSort::Pose && FindFit(id, wire.From);
}

void GraphPanel::PutBetween(uint32_t id, const Wire& wire)
{
	const std::string input = FindDrawn(id)->Inputs[*FindFit(id, wire.From)].Name;
	const GraphWire old = OfGraph(wire);
	MakeRoom(id, wire);
	static_cast<void>(m_Desk.Graph.Connect({old.From, id, input}));
	static_cast<void>(m_Desk.Graph.Connect({id, old.To, old.Input}));
}

bool GraphPanel::CanJoin(const NodeEnd& output, const NodeEnd& input) const
{
	return (SortOfEnd(output) == GraphSort::Pose) == (SortOfEnd(input) == GraphSort::Pose) &&
		   !m_Desk.Graph.Leads(input.Node, output.Node);
}

std::optional<size_t> GraphPanel::FitOf(const GraphNode& node, GraphSort sort) const
{
	const std::vector<GraphSocket> inputs = InputsOf(node);
	for (const bool isPicky : {true, false})
		for (size_t i = 0; i < inputs.size(); i++)
			if (inputs[i].HasPin && (inputs[i].Sort == GraphSort::Pose) == (sort == GraphSort::Pose) &&
				(!isPicky || inputs[i].Sort == sort) && !m_Desk.Graph.WireInto(node.Id, inputs[i].Name))
				return i;
	return {};
}

std::optional<size_t> GraphPanel::FindFit(uint32_t id, const NodeEnd& loose) const
{
	const GraphNode& node = *m_Desk.Graph.Find(id);
	const Drawn& drawn = *FindDrawn(id);
	const GraphSort sort = SortOfEnd(loose);
	if (!loose.IsOutput)
		return drawn.Gives && (drawn.Gives == GraphSort::Pose) == (sort == GraphSort::Pose) ? std::optional<size_t>(0)
																							: std::nullopt;
	if (const std::optional<size_t> free = FitOf(node, sort))
		return free;
	const GraphNodeInfo& info = InfoOf(node.Kind); // One pose more.
	return sort == GraphSort::Pose && (info.HasPoints || info.HasCount) &&
				   CountPoses(node) < AnimationGraph::s_MostPoints
			   ? std::optional(drawn.Inputs.size())
			   : std::nullopt;
}

void GraphPanel::Join(const NodeEnd& output, const NodeEnd& input, const std::optional<Wire>& instead)
{
	m_Desk.Connect(output.Node, input, instead ? std::optional(OfGraph(*instead)) : std::nullopt);
}

void GraphPanel::Separate(const Wire& wire)
{
	const GraphWire old = OfGraph(wire);
	m_Desk.Graph.Disconnect(old.To, old.Input);
}

bool GraphPanel::CanDuplicate() const
{
	return std::ranges::any_of(View().Picked,
		[&](uint32_t id)
		{
			const GraphNode* node = m_Desk.Graph.Find(id);
			return node && node->Kind != GraphNodeKind::Output;
		});
}

void GraphPanel::Remove(bool joinsWires)
{
	const size_t before = m_Drawn.size();
	m_Desk.Graph.Remove(std::vector(View().Picked), joinsWires);
	const auto now = static_cast<size_t>(std::ranges::count(m_Desk.Graph.Nodes, m_Desk.Sheet(), &GraphNode::State));
	if (now < before)
		m_Desk.Commit(before - now == 1 ? "Delete node" : "Delete nodes");
}

void GraphPanel::Paste(vec2 at)
{
	const std::vector<uint32_t> made = m_Desk.Paste(at, false);
	if (made.empty())
		return;
	View().PickAll(made);
	m_Desk.Commit(made.size() == 1 ? "Paste node" : "Paste nodes");
}

void GraphPanel::Fold()
{
	const GraphNode* lead = m_Desk.Graph.Find(View().Active);
	if (!lead)
		return;
	const bool isFolded = !lead->IsFolded;
	for (const uint32_t id : View().Picked)
		if (GraphNode* node = m_Desk.Graph.Find(id))
			node->IsFolded = isFolded;
	m_Desk.Commit(isFolded ? "Fold nodes" : "Unfold nodes");
}

bool GraphPanel::OpenNode(uint32_t id)
{
	const GraphNode& node = *m_Desk.Graph.Find(id);
	if (node.Kind == GraphNodeKind::StateMachine)
	{
		m_Desk.OpenPart(id);
		return true;
	}
	if (node.Kind != GraphNodeKind::Clip)
		return false;
	if (m_Workspace.Edited.Assets().Find(node.Clip))
	{
		m_Characters.Open(node.Clip);
		m_Workspace.Show(PanelId::Timeline);
		return true;
	}
	if (m_Workspace.IsEditing()) // There is none to be opened: which should it be?
	{
		m_MenuNode = id;
		Open(Menu::Clips, ImGui::GetIO().MousePos);
	}
	return true;
}

void GraphPanel::CommitFields()
{
	if (const auto input = std::exchange(m_InputToRemove, {}))
	{
		m_Desk.Graph.RemoveInput(input->first, input->second);
		m_Changed = "Remove an input";
		m_IsChangeDone = true;
	}
	if (m_Changed || m_IsChangeDone)
		m_Desk.Commit(m_Changed.value_or("Change node"), m_IsChangeDone);
	m_Changed.reset();
	m_IsChangeDone = false;
}

// --- what is dragged onto it ---

vec2 GraphPanel::PlaceOfNew(const GraphNode& node) const
{
	const GraphShape shape = ShapeOf(m_Desk.Graph, node);
	if (m_PutFor) // The end of its wire comes to where that was let go.
		return m_PutFor.IsOutput
				   ? glm::round(m_PutAt - vec2(0, shape.YOfInput(FitOf(node, SortOfEnd(m_PutFor)).value_or(0))))
				   : glm::round(m_PutAt - vec2(shape.Size.x, GraphShape::YOfOutput()));
	const CanvasSettings& settings = m_Workspace.Settings().Canvas;
	return KeptInside(settings.Snap ? glm::round(m_PutAt / settings.Step) * settings.Step : m_PutAt, shape.Size);
}

void GraphPanel::FindLanding(AssetId clip, const std::string& parameter)
{
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const NodeEnd over = EndAt(mouse);
	const GraphNode* node = m_Desk.Graph.Find(over.Node);
	Landing to;
	if (clip && node && node->Kind == GraphNodeKind::Clip) // That one plays it then.
	{
		to.On = {node->Id, {}, false};
		m_Landing = to;
		return;
	}
	GraphNode made = MakeGraphNode(clip ? GraphNodeKind::Clip : GraphNodeKind::Parameter);
	made.Clip = clip;
	made.Parameter = parameter;
	const bool isPose = static_cast<bool>(clip);
	m_PutFor = {};
	m_PutAt = ToVec(m_Paper.ToPaper(mouse)) - vec2(50, s_TitleHeight / 2);
	if (over.Socket && !over.IsOutput && (SortOfEnd(over) == GraphSort::Pose) == isPose)
	{
		const ImVec2 at = m_Paper.ToPaper(PlaceOf(over));
		m_PutFor = to.On = over;
		m_PutAt = {at.x - 60, at.y};
	}
	to.At = PlaceOfNew(made);
	to.Size = ShapeOf(m_Desk.Graph, made).Size;
	m_Landing = to;
}

void GraphPanel::AcceptDrop() // A clip out of the Content Browser or the Timeline, or one of the parameters.
{
	const ImGuiPayload* dragged = ImGui::GetDragDropPayload();
	const bool isAsset = dragged && dragged->IsDataType(s_AssetPayload),
			   isParameter = dragged && dragged->IsDataType(s_ParameterPayload);
	if (!m_Workspace.IsEditing() || (!isAsset && !isParameter))
		return;
	AssetId clip;
	std::string parameter;
	if (isParameter)
		parameter.assign(static_cast<const char*>(dragged->Data), static_cast<size_t>(dragged->DataSize));
	else
	{
		clip = *static_cast<const AssetId*>(dragged->Data);
		const AssetEntry* entry = m_Workspace.Edited.Assets().Find(clip);
		if (!entry || entry->Kind != Animation::s_AssetKind)
		{
			if (ImGui::AcceptDragDropPayload(s_AssetPayload))
				m_Workspace.Say("Only animations can be put here", LogLevel::Warning);
			return;
		}
	}
	FindLanding(clip, parameter);
	const ImGuiPayload* taken =
		ImGui::AcceptDragDropPayload(isAsset ? s_AssetPayload : s_ParameterPayload, ImGuiDragDropFlags_AcceptPeekOnly);
	if (!taken || !taken->IsDelivery())
		return;
	const Landing to = *std::exchange(m_Landing, {});
	if (to.On && !to.On.Socket)
		SetClip(to.On.Node, clip);
	else if (clip)
		AddClip(clip);
	else
		AddParameterNode(parameter);
}

// --- what is seen beside the nodes ---

void GraphPanel::DrawWireOf(const Wire& wire, std::span<const ImVec2> line, bool isBright)
{
	const Drawn& to = *FindDrawn(wire.To.Node);
	const bool isPose = SortOfEnd(wire.From) == GraphSort::Pose;
	const float weight = WeightOf(to.Id);
	// The more of it is seen, the brighter.
	const float share =
		!isPose ? (weight > 0 ? 0.8f : 0.25f) : weight * ShareOf(*m_Desk.Graph.Find(to.Id), to.Inputs, *wire.To.Socket);
	const ImU32 color = Mixed(s_CanvasGround, ColorOfEnd(wire.From), isBright ? 1 : 0.26f + 0.74f * std::sqrt(share));
	DrawWire(ImGui::GetWindowDrawList(), line, color, color, m_Paper.Unit, isBright, isPose ? 3.4f : 2.0f);
}

void GraphPanel::DrawSocketHint(const NodeEnd& end) const
{
	const Drawn& drawn = *FindDrawn(end.Node);
	const bool isMore = !end.IsOutput && *end.Socket >= drawn.Inputs.size();
	ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
	if (ImGui::IsAnyMouseDown() || !ImGui::BeginTooltip())
		return;
	const GraphSort sort = SortOfEnd(end);
	const std::string name = end.IsOutput ? NameOf(*m_Desk.Graph.Find(end.Node))
							 : isMore     ? "New input"
										  : drawn.Inputs[*end.Socket].Title;
	const char* note = end.IsOutput || isMore ? "" : drawn.Inputs[*end.Socket].Note;
	ImGui::PushTextWrapPos(Pixels(320));
	ImGui::TextUnformatted(name.c_str());
	ImGui::SameLine(0, Pixels(8));
	ImGui::PushStyleColor(ImGuiCol_Text, ColorOf(sort));
	ImGui::TextUnformatted(sort == GraphSort::Pose ? "Pose" : sort == GraphSort::Number ? "Number" : "On or off");
	ImGui::PopStyleColor();
	if (*note)
		ImGui::TextDisabled("%s", note);
	ImGui::PopTextWrapPos();
	ImGui::EndTooltip();
}

void GraphPanel::DrawOnTop()
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float unit = m_Paper.Unit, rounding = s_NodeRounding * unit;
	if (m_Landing && m_Landing->On && !m_Landing->On.Socket) // A ring round the node that takes it.
	{
		const auto node = std::ranges::find(m_Nodes, m_Landing->On.Node, &Node::Id);
		const vec2 end = node->Position + node->Size;
		const ImVec2 low = m_Paper.ToScreen(node->Position.x, node->Position.y), high = m_Paper.ToScreen(end.x, end.y);
		list->AddRect({low.x - Pixels(3), low.y - Pixels(3)}, {high.x + Pixels(3), high.y + Pixels(3)},
			s_Colors.AccentHot, rounding + Pixels(3), Pixels(2));
	}
	else if (m_Landing) // The outline of the one it becomes, with its wire.
	{
		const vec2 end = m_Landing->At + m_Landing->Size;
		const ImVec2 low = m_Paper.ToScreen(m_Landing->At.x, m_Landing->At.y), high = m_Paper.ToScreen(end.x, end.y);
		if (m_Landing->On)
			DrawWire(list, WireLine({high.x, low.y + s_TitleHeight / 2 * unit}, PlaceOf(m_Landing->On), unit),
				s_Colors.AccentHot, s_Colors.AccentHot, unit, false, 2);
		list->AddRectFilled(low, high, Fade(s_Colors.Accent, 0.16f), rounding);
		list->AddRect(low, high, s_Colors.AccentHot, rounding, Pixels(2));
		NamePlace({(low.x + high.x) / 2, (low.y + high.y) / 2}, "outline");
	}
	DrawOnSheet(m_Paper.Low, m_Paper.High, m_OnTop);
}

} // namespace Engine::Editor::Ui
