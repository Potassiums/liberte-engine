// What can be set of the node that is chosen, below the character: the same as in the node itself, and in words.
#include "Editor/Window/Animation/GraphPanel.h"
#include "Editor/Window/ItemBook.h"
#include "Engine/Animation/TwoBoneIK.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

std::string GraphPanel::LimbOf(const GraphNode& node) const
{
	const Skeleton* bones = m_Characters.Bones().get();
	const int start = node.Kind == GraphNodeKind::TwoBoneIK && bones ? bones->Find(node.Joint) : -1;
	if (start < 0)
		return {};
	const std::optional<std::array<int, 3>> limb = LimbFrom(*bones, start);
	if (!limb)
		return "It has no two joints below it, one after the other, so nothing is moved";
	const auto nameOf = [&](size_t part) { return bones->Joints[static_cast<size_t>((*limb)[part])].Name; };
	return std::format("It bends at {}, and {} is its end", nameOf(1), nameOf(2));
}

void GraphPanel::DrawDetails(float width)
{
	// A click on another node ends what was being typed, and that arrives here a picture later: so the one it belongs
	// to stays that long.
	if (ImGui::GetCurrentContext()->InputTextDeactivatedState.ID == 0)
		m_AtSide = View().Active;
	GraphNode* node = m_Desk.Graph.Find(m_AtSide);
	if (!node || node->State != m_Desk.Sheet())
	{
		DrawHelp({{"Shift+A", "adds a node"}, {"Drop here", "clips and parameters"}, {"Drag a socket", "draws a wire"},
					 {"Ctrl+right-drag", "cuts wires"}, {"Double-click", "opens states or a clip"}},
			width);
		return;
	}
	const GraphNodeInfo& info = InfoOf(node->Kind);
	const float share = WeightOf(node->Id);
	const bool isEmpty = node->Kind == GraphNodeKind::Output && !Into(*node, "Pose");
	ImGui::PushID(static_cast<int>(node->Id));
	DrawDetailsHead(IconOf(node->Kind), NameOf(*node),
		info.Family == GraphFamily::Value ? "" : PercentText(isEmpty ? 0 : share), width);
	DrawWords(info.Note, s_Colors.Dim, width);
	if (const std::string* problem = m_Desk.ProblemOf(node->Id); problem && node->Kind != GraphNodeKind::Expression)
		DrawWords(Sentence(*problem), s_Colors.Warning, width);

	const std::string name = "side";
	const auto next = [&](float lines)
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float height = lines * Pixels(27);
		ImGui::Dummy({width, height});
		ImGui::SetCursorScreenPos({at.x, at.y + height});
		return RowPlace{at.x, width, at.y, height, at.y};
	};
	const auto draw = [&](int id, const auto& fill, float lines = 1)
	{
		const RowPlace place = next(lines);
		const ImVec2 after = ImGui::GetCursorScreenPos();
		ImGui::PushID(id);
		fill(place);
		ImGui::PopID();
		ImGui::SetCursorScreenPos(after);
	};
	if (node->Kind == GraphNodeKind::Clip)
	{
		draw(1, [&](const RowPlace& place) { DrawClipField(*node, name, place); });
		if (const auto clip = m_Desk.ClipOf(node->Clip))
			DrawWords(std::format("It is {:.2f} seconds long", clip->Seconds), s_Colors.Dim, width);
	}
	if (info.HasJoint())
		draw(8, [&](const RowPlace& place) { DrawJointField(*node, name, place); });
	if (const std::string limb = LimbOf(*node); !limb.empty())
		DrawWords(limb, s_Colors.Dim, width);
	if (node->Kind == GraphNodeKind::Parameter)
		draw(2, [&](const RowPlace& place) { DrawParameter(*node, name + ".Now", place); });
	if (node->Kind == GraphNodeKind::Expression)
	{
		draw(3, [&](const RowPlace& place) { DrawCode(*node, name, place); });
		const Result<float> now = m_Desk.Work(node->Code);
		if (!now && !node->Code.empty())
			DrawWords(Sentence(now.GetError().Message), s_Colors.Bad, width);
		else
			draw(4, [&](const RowPlace& place) { DrawResult(*node, place); });
	}
	for (size_t i = 0; i < info.Choices.size(); i++)
		draw(10 + static_cast<int>(i), [&](const RowPlace& place) { DrawChoice(*node, i, name, place); });
	const std::vector<GraphSocket> inputs = InputsOf(*node);
	const size_t numbered = CountPoses(*node);
	for (size_t i = numbered; i < inputs.size(); i++)
		if (inputs[i].Sort != GraphSort::Pose)
			draw(
				20 + static_cast<int>(i), [&](const RowPlace& place) { DrawInput(*node, inputs, i, name, place); },
				IsThreeNumbers(inputs[i].Sort) && !Into(*node, inputs[i].Name) ? 2.0f : 1.0f);
	for (size_t i = 0; i < numbered; i++)
		draw(50 + static_cast<int>(i),
			[&](RowPlace place)
			{
				const float each = Pixels(22);
				ImGui::SetCursorScreenPos({place.Left + place.Width - each, place.FieldTop});
				if (Button("##remove input", Icon::Close,
						{.IsEnabled = m_Workspace.IsEditing() && numbered > 1, .Width = each, .IconSize = 11},
						"Take this input away"))
					m_InputToRemove = {node->Id, i};
				NameItem(ImGui::GetItemID(), std::format("remove input {}", i + 1).c_str());
				place.Width -= each + Pixels(4);
				place.Height = FieldHeight();
				DrawPose(*node, inputs, i, name, place);
			});
	if (numbered > 0 && numbered < AnimationGraph::s_MostPoints)
		draw(6,
			[&](const RowPlace& place)
			{
				ImGui::SetCursorScreenPos({place.Left, place.FieldTop});
				if (Button("New Input", Icon::Plus,
						{.IsEnabled = m_Workspace.IsEditing(), .IsFlat = false, .IconSize = 12}, "One more pose") &&
					m_Desk.AddInput(node->Id))
					Note(*node, "one more input", {.IsChanged = true, .IsDone = true});
			});
	if (node->Kind == GraphNodeKind::StateMachine)
		draw(7,
			[&](const RowPlace& place)
			{
				ImGui::SetCursorScreenPos({place.Left, place.FieldTop});
				if (Button("Open Its States", Icon::States, {.IsFlat = false}, "In the State Machine", "Double-click"))
					m_Desk.OpenPart(node->Id);
			});
	ImGui::Dummy({0, 0});
	ImGui::PopID();
	CommitFields();
}

} // namespace Engine::Editor::Ui
