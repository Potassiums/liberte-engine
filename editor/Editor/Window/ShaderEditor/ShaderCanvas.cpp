// What lies on the canvas of the Shader Editor, for the one that has the mouse and the keys: NodeCanvas.
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/ShaderEditor/ShaderPanel.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

void ShaderPanel::Gather(std::vector<Node>& nodes, std::vector<Wire>& wires)
{
	static_assert(s_TitleHeight == s_NodeTitleHeight);
	const ShaderGraph& graph = m_Desk.Graph;
	m_Shapes.clear();
	for (const ShaderNode& node : graph.Nodes)
	{
		const NodeShape& shape = m_Shapes.emplace_back(ShapeOf(graph, node));
		Node& out = nodes.emplace_back(Node{node.Id, node.Position, shape.Size, {}});
		for (const NodeRow& row : shape.Rows)
			if (const bool isOutput = row.Is == NodeRow::What::Output;
				isOutput || (row.Is == NodeRow::What::Input && InfoOf(node.Kind).Inputs[row.Index].HasPin))
				out.Sockets.push_back(
					{row.Index, isOutput, isOutput ? shape.YOfOutput(row.Index) : shape.YOfInput(row.Index)});
	}
	for (const ShaderWire& wire : graph.Wires)
		wires.push_back({{wire.From, InfoOf(graph.Find(wire.From)->Kind).FindOutput(wire.Output), true},
			{wire.To, InfoOf(graph.Find(wire.To)->Kind).FindInput(wire.Input), false}});
}

ShaderWire ShaderPanel::OfGraph(const Wire& wire) const
{
	return {wire.From.Node, m_Desk.SocketOf(wire.From).Name, wire.To.Node, m_Desk.SocketOf(wire.To).Name};
}

std::string ShaderPanel::NameOfEnd(const NodeEnd& end) const
{
	return std::format("{}: {}", TitleOf(*m_Desk.Graph.Find(end.Node)), m_Desk.SocketOf(end).Title);
}

ImU32 ShaderPanel::ColorOnMap(uint32_t node) const
{
	return ColorOf(InfoOf(m_Desk.Graph.Find(node)->Kind).Family);
}

void ShaderPanel::Place(uint32_t id, vec2 at)
{
	if (ShaderNode* node = m_Desk.Graph.Find(id))
		node->Position = at;
}

bool ShaderPanel::CanGoBetween(uint32_t node, const Wire&) const
{
	const ShaderNodeInfo& info = InfoOf(m_Desk.Graph.Find(node)->Kind);
	return FittingSocket(info.Inputs, ShaderSort::Color) && !info.Outputs.empty();
}

void ShaderPanel::PutBetween(uint32_t node, const Wire& wire)
{
	MakeRoom(node, wire);
	m_Desk.PutBetween(node, OfGraph(wire));
}

std::optional<size_t> ShaderPanel::FindFit(uint32_t id, const NodeEnd& loose) const
{
	const ShaderSort sort = m_Desk.SocketOf(loose).Sort;
	const ShaderNode& node = *m_Desk.Graph.Find(id);
	const ShaderNodeInfo& info = InfoOf(node.Kind);
	if (!loose.IsOutput)
		return FittingSocket(info.Outputs, sort);
	for (const bool isPicky : {true, false})
		for (size_t i = 0; i < info.Inputs.size(); i++)
			if (const ShaderSocket& input = info.Inputs[i]; input.HasPin && UsesInput(node, i) &&
															!m_Desk.Graph.WireInto(id, input.Name) &&
															(!isPicky || input.Sort == sort))
				return i;
	return {};
}

void ShaderPanel::Join(const NodeEnd& output, const NodeEnd& input, const std::optional<Wire>& instead)
{
	m_Desk.Connect(output, input, instead ? std::optional(OfGraph(*instead)) : std::nullopt);
}

void ShaderPanel::Separate(const Wire& wire)
{
	m_Desk.Graph.Disconnect(wire.To.Node, m_Desk.SocketOf(wire.To).Name);
}

void ShaderPanel::CommitFields()
{
	if (m_Changed || m_IsChangeDone)
		m_Desk.Commit(m_Changed.value_or("Change node"), m_IsChangeDone);
	m_Changed.reset();
	m_IsChangeDone = false;
}

void ShaderPanel::AcceptDrop() // A texture out of the Content Browser.
{
	const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(s_AssetPayload);
	if (!payload)
		return;
	const AssetId id = *static_cast<const AssetId*>(payload->Data);
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(id);
	if (!entry || entry->Kind != "Texture")
	{
		m_Workspace.Say("Only textures can be put here", LogLevel::Warning);
		return;
	}
	m_PutAt = ToVec(m_Paper.ToPaper(ImGui::GetIO().MousePos));
	m_PutFor = {};
	AddNode(ShaderNodeKind::ImageTexture, id);
}

void ShaderPanel::UseOwnKeys()
{
	if (m_Workspace.IsEditing() && ImGui::IsKeyChordPressed(ImGuiKey_M))
		m_Desk.Turn("Mute", &ShaderNode::IsMuted);
}

// --- what is seen beside the nodes ---

void ShaderPanel::DrawWireOf(const Wire& wire, std::span<const ImVec2> line, bool isBright)
{
	const float opacity = m_Desk.Graph.Find(wire.From.Node)->IsMuted ? 0.45f : 1.0f;
	DrawWire(ImGui::GetWindowDrawList(), line, Fade(ColorOfEnd(wire.From), opacity), Fade(ColorOfEnd(wire.To), opacity),
		m_Paper.Unit, isBright);
}

void ShaderPanel::DrawSocketHint(const NodeEnd& end) const
{
	const ShaderSocket& socket = m_Desk.SocketOf(end);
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

void ShaderPanel::DrawOnTop()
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
		NamePlace({x + width / 2, y + line / 2}, ("path " + std::string(text)).c_str());
		x += width + Pixels(7);
		if (isLast)
			return;
		DrawIcon(list, Icon::Right, {x, std::floor(y + (line - Pixels(9)) / 2)}, Pixels(9), s_Colors.Faint);
		x += Pixels(16);
	};
	const World& world = m_Workspace.Edited.Shown();
	if (const Entity entity = world.Find(m_Desk.Object()); entity != Entity::None)
		draw(Icon::Cube, world.NameOf(entity), false);
	if (m_Desk.IsDraft())
		draw(Icon::Sphere, m_Desk.Material() ? m_Desk.NameOf(m_Desk.Material()) : "New Material", true);
	else
	{
		if (m_Desk.Material())
			draw(Icon::Sphere, m_Desk.NameOf(m_Desk.Material()), false);
		draw(Icon::Nodes, m_Desk.NameOf(m_Desk.Shader()), true);
	}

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
	m_OnTop.push_back({low.x, low.y, high.x, high.y});
	ImGui::SetCursorScreenPos(low);
	if (ImGui::InvisibleButton("shader error", {width, height}) && m_Desk.Graph.Find(problem.Node))
	{
		m_Desk.Now().Pick(problem.Node);
		Frame(false);
	}
	NameItem(ImGui::GetItemID(), "shader error");
	Hint(problem.Message);
}

} // namespace Engine::Editor::Ui
