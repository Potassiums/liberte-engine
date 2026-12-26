#include "Editor/Window/Animation/GraphPanel.h"

#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

GraphNode MakeParameterNode(const std::string& parameter)
{
	GraphNode node = MakeGraphNode(GraphNodeKind::Parameter);
	node.Parameter = parameter;
	return node;
}

} // namespace

GraphPanel::GraphPanel(const Parts& parts)
	: GraphFrame(parts, PanelId::AnimationGraph, &GraphSettings::GraphSide, "the graph"),
	  NodeCanvas(parts.Shared, PanelId::AnimationGraph)
{
}

void GraphPanel::Restart()
{
	Reset();
	m_Changed.reset();
	m_IsChangeDone = false;
	m_InputToRemove.reset();
}

void GraphPanel::DrawSheet(ImVec2 size)
{
	m_Landing.reset();
	DrawNodes(size, std::format("{} {}", m_Desk.Id().ToText(), m_Desk.Sheet())); // Numbers of nodes return.
}

std::optional<uint32_t> GraphPanel::Above() const
{
	const GraphState* state = m_Desk.Graph.FindState(m_Desk.Sheet());
	return state ? std::optional(state->Machine) : std::nullopt;
}

void GraphPanel::ArrangeSheet()
{
	ArrangeNodes(m_Desk.Graph, m_Desk.Sheet());
	m_Desk.Commit("Arrange nodes");
	Frame(true);
}

// --- new nodes ---

void GraphPanel::AddFromHeader(ImVec2 at)
{
	m_PutFor = {};
	m_PutAt = ToVec(m_Paper.ToPaper({Middle().x - Pixels(90), Middle().y - Pixels(60)}));
	Open(Menu::Add, at);
}

bool GraphPanel::FitsPut(GraphNodeKind kind) const
{
	if (kind == GraphNodeKind::Output || kind == GraphNodeKind::Parameter)
		return false;
	if (!m_PutFor)
		return true;
	const GraphSort sort = SortOfEnd(m_PutFor);
	const GraphNode node = MakeGraphNode(kind);
	if (!m_PutFor.IsOutput)
		return Fits(*SortOf(m_Desk.Graph, node), sort);
	return std::ranges::any_of(
		InputsOf(node), [&](const GraphSocket& input) { return input.HasPin && Fits(sort, input.Sort); });
}

void GraphPanel::AddNode(GraphNode node, const std::string& label)
{
	node.Id = m_Desk.Graph.FreeId();
	node.State = m_Desk.Sheet();
	node.Position = PlaceOfNew(node);
	const uint32_t id = node.Id;
	const NodeEnd end = std::exchange(m_PutFor, {});
	const std::optional<size_t> input = end.IsOutput ? FitOf(node, SortOfEnd(end)) : std::nullopt;
	m_Desk.Graph.Nodes.push_back(std::move(node));
	View().Pick(id);
	if (end && !end.IsOutput)
	{
		m_Desk.Connect(id, end, {}, label);
		return;
	}
	if (input)
		static_cast<void>(m_Desk.Graph.Connect({end.Node, id, InputsOf(*m_Desk.Graph.Find(id))[*input].Name}));
	m_Desk.Commit(label);
}

void GraphPanel::AddNode(GraphNodeKind kind)
{
	AddNode(MakeGraphNode(kind), std::format("Add {}", InfoOf(kind).Title));
}

void GraphPanel::AddClip(AssetId clip)
{
	GraphNode node = MakeGraphNode(GraphNodeKind::Clip);
	node.Clip = clip;
	AddNode(std::move(node), std::format("Add {}", m_Desk.NameOfClip(clip)));
	m_Workspace.NoteUse(clip);
}

void GraphPanel::AddParameterNode(const std::string& parameter)
{
	AddNode(MakeParameterNode(parameter), std::format("Add {}", parameter));
}

void GraphPanel::AddNewParameter()
{
	const GraphNode* node = m_Desk.Graph.Find(m_PutFor.Node);
	const Drawn* drawn = FindDrawn(m_PutFor.Node);
	if (!node || !drawn || *m_PutFor.Socket >= drawn->Inputs.size())
		return;
	const GraphSocket& input = drawn->Inputs[*m_PutFor.Socket];
	GraphParameter made{.Name = m_Desk.Graph.FreeParameterName(input.Name),
		.Kind = input.Sort == GraphSort::Number        ? ParameterKind::Number
				: input.Sort == GraphSort::Vec3        ? ParameterKind::Vec3
				: input.Sort == GraphSort::Quat        ? ParameterKind::Quat
				: node->Kind == GraphNodeKind::OneShot ? ParameterKind::Trigger
													   : ParameterKind::Switch};
	if (made.Kind == ParameterKind::Vec3)
		made.StartVec3 = Vec3Of(*node, input.Name);
	else if (made.Kind == ParameterKind::Quat)
		made.StartQuat = QuatOf(*node, input.Name);
	else if (made.Kind != ParameterKind::Trigger)
		made.Start = NumberOf(*node, input.Name);
	if (InfoOf(node->Kind).HasPoints && !node->Points.empty()) // As far as its poses lie.
	{
		const int axis = input.Name == "Y" ? 1 : 0;
		float low = node->Points[0][axis], high = low;
		for (const vec2 point : node->Points)
		{
			low = std::min(low, point[axis]);
			high = std::max(high, point[axis]);
		}
		made.Min = low;
		made.Max = high;
		made.Start = made.HasLimits() ? std::clamp(made.Start, low, high) : made.Start;
	}
	const std::string name = made.Name;
	m_Desk.Graph.Parameters.push_back(std::move(made));
	AddParameterNode(name);
}

void GraphPanel::SetClip(uint32_t id, AssetId clip)
{
	m_Desk.Graph.Find(id)->Clip = clip;
	m_Desk.Commit(std::format("Change the clip to {}", m_Desk.NameOfClip(clip)));
	m_Workspace.NoteUse(clip);
}

// --- the menus ---

void GraphPanel::Open(Menu menu, ImVec2 at)
{
	m_ToOpen = menu;
	m_MenuAt = at;
}

void GraphPanel::DrawPopups()
{
	constexpr std::array ids = {"", "add to graph", "graph node", "rename graph node", "graph choices", "joint of node",
		"clip of node", "clip to add"};
	if (const Menu menu = std::exchange(m_ToOpen, Menu::None); menu != Menu::None && m_Desk.HasGraph())
	{
		if (menu == Menu::Node || menu == Menu::Rename)
			m_MenuNode = View().Active;
		if (const GraphNode* node = m_Desk.Graph.Find(m_MenuNode); node && menu == Menu::Rename)
		{
			m_NewName = TitleOf(*node);
			m_MenuAt = m_Paper.ToScreen(node->Position.x, node->Position.y);
		}
		m_Words.clear();
		ImGui::OpenPopup(ids[static_cast<size_t>(menu)]);
	}
	const auto draw = [&](Menu menu, const auto& fill)
	{
		if (!BeginPopupMenu(ids[static_cast<size_t>(menu)], m_MenuAt))
			return;
		const bool needsNode = menu != Menu::Add && menu != Menu::NewClip;
		if (m_Desk.HasGraph() && (!needsNode || m_Desk.Graph.Find(m_MenuNode)))
			fill();
		else
			ImGui::CloseCurrentPopup();
		EndPopupMenu();
	};
	draw(Menu::Add, [&] { DrawAddMenu(); });
	draw(Menu::Node, [&] { DrawNodeMenu(); });
	draw(Menu::Rename, [&] { DrawRenameField(); });
	draw(Menu::Choices, [&] { DrawChoices(); });
	draw(Menu::Joints,
		[&]
		{
			GraphNode& node = *m_Desk.Graph.Find(m_MenuNode);
			const std::optional<std::string> joint = DrawJointChoices(m_Characters, node.Joint, m_Words);
			if (!joint)
				return;
			node.Joint = *joint;
			m_Desk.Commit(std::format("Change {}: Joint", NameOf(node)));
		});
	draw(Menu::Clips,
		[&]
		{
			if (const auto clip = DrawClipChoices(m_Characters, m_Desk.Graph.Find(m_MenuNode)->Clip, m_Words))
				SetClip(m_MenuNode, *clip);
		});
	draw(Menu::NewClip,
		[&]
		{
			if (const auto clip = DrawClipChoices(m_Characters, {}, m_Words))
				AddClip(*clip);
		});
}

void GraphPanel::DrawParameterChoices(bool hasNew)
{
	const std::vector<GraphParameter> all = m_Desk.Graph.Parameters; // Adding one of them may change the list.
	const auto fits = [&](const GraphParameter& parameter)
	{ return !m_PutFor || m_PutFor.IsOutput || Fits(SortOf(parameter.Kind), SortOfEnd(m_PutFor)); };
	for (const GraphParameter& parameter : all)
		if (fits(parameter) && MenuItem((parameter.Name + "###use " + parameter.Name).c_str(), IconOf(parameter.Kind)))
			AddParameterNode(parameter.Name);
	if (!hasNew)
		return;
	if (!all.empty())
		ImGui::Separator();
	const auto add = [&](const char* title, const char* name, ParameterKind kind)
	{
		if (!MenuItem(title, IconOf(kind)))
			return;
		const std::string made = m_Desk.Graph.FreeParameterName(name);
		m_Desk.Graph.Parameters.push_back({.Name = made, .Kind = kind});
		AddParameterNode(made);
	};
	add("New Number", "Number", ParameterKind::Number);
	add("New Switch", "Switch", ParameterKind::Switch);
	add("New Trigger", "Trigger", ParameterKind::Trigger);
	add("New Vec3", "Vec3", ParameterKind::Vec3);
	add("New Quat", "Quat", ParameterKind::Quat);
}

void GraphPanel::DrawAddMenu()
{
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	SearchField("find graph node", "Search nodes and clips...", m_Words, Pixels(236));
	ImGui::Dummy({0, Pixels(2)});
	if (m_PutFor && !FindDrawn(m_PutFor.Node))
		m_PutFor = {};
	const GraphSort sort = m_PutFor ? SortOfEnd(m_PutFor) : GraphSort::Pose;
	const bool wantsValue = m_PutFor && !m_PutFor.IsOutput && sort != GraphSort::Pose,
			   canBeValue = !m_PutFor || wantsValue, canBeClip = !m_PutFor || (!m_PutFor.IsOutput && !wantsValue);
	const auto kind = [&](GraphNodeKind one, bool isFirst)
	{
		const GraphNodeInfo& info = InfoOf(one);
		const bool isClip = one == GraphNodeKind::Clip;
		const bool isPicked =
			MenuItem(isClip ? "Clip..." : info.Title.c_str(), IconOf(one), isFirst ? "Enter" : nullptr);
		Hint(info.Note);
		if (!isPicked && !(isFirst && ImGui::IsKeyPressed(ImGuiKey_Enter, false)))
			return;
		if (isClip)
			Open(Menu::NewClip, m_MenuAt);
		else
			AddNode(one);
		ImGui::CloseCurrentPopup();
	};
	const auto forKinds = [&](const auto& use)
	{
		for (size_t i = 0; i < static_cast<size_t>(GraphNodeKind::Count); i++)
			if (const auto one = static_cast<GraphNodeKind>(i); FitsPut(one))
				use(one);
	};
	if (!m_Words.empty())
	{
		DrawFoundNodes(canBeValue, canBeClip);
		return;
	}
	if (wantsValue)
	{
		const Drawn& drawn = *FindDrawn(m_PutFor.Node);
		const std::string name = m_Desk.Graph.FreeParameterName(drawn.Inputs[*m_PutFor.Socket].Name);
		if (MenuItem(std::format("New Parameter {}###new parameter", name).c_str(), Icon::Plus))
			AddNewParameter();
		Hint("It begins with the value that is there now");
		if (FitsPut(GraphNodeKind::Expression))
			kind(GraphNodeKind::Expression, false);
		if (std::ranges::any_of(m_Desk.Graph.Parameters,
				[&](const GraphParameter& parameter) { return Fits(SortOf(parameter.Kind), sort); }))
		{
			MenuHeading("Parameters");
			DrawParameterChoices(false);
		}
		return;
	}
	for (const GraphFamily family : {GraphFamily::Pose, GraphFamily::Blend, GraphFamily::Value})
	{
		bool hasHeading = false;
		const auto head = [&]
		{
			if (!std::exchange(hasHeading, true))
				MenuHeading(TitleOf(family));
		};
		if (family == GraphFamily::Value && canBeValue)
		{
			head();
			if (BeginMenu("Parameter", IconOf(GraphNodeKind::Parameter)))
			{
				DrawParameterChoices(true);
				EndMenu();
			}
		}
		forKinds(
			[&](GraphNodeKind one)
			{
				if (InfoOf(one).Family != family)
					return;
				head();
				kind(one, false);
			});
	}
}

void GraphPanel::DrawFoundNodes(bool hasParameters, bool hasClips)
{
	bool isFirst = true;
	const auto entry = [&](const std::string& label, Icon icon, const char* note, const auto& take)
	{
		const bool isLead = std::exchange(isFirst, false),
				   isPicked = MenuItem(label.c_str(), icon, isLead ? "Enter" : nullptr);
		if (*note)
			Hint(note);
		if (!isPicked && !(isLead && ImGui::IsKeyPressed(ImGuiKey_Enter, false)))
			return;
		take();
		ImGui::CloseCurrentPopup();
	};
	for (size_t i = 0; i < static_cast<size_t>(GraphNodeKind::Count); i++)
	{
		const auto kind = static_cast<GraphNodeKind>(i);
		const GraphNodeInfo& info = InfoOf(kind);
		if (FitsPut(kind) && HasWords(std::format("{} {}", info.Title, TitleOf(info.Family)), m_Words))
			entry(info.Title, IconOf(kind), info.Note,
				[&]
				{
					if (kind == GraphNodeKind::Clip)
						Open(Menu::NewClip, m_MenuAt);
					else
						AddNode(kind);
				});
	}
	if (hasParameters)
		for (const GraphParameter& parameter : std::vector(m_Desk.Graph.Parameters))
			if (HasWords(parameter.Name, m_Words) && (!m_PutFor || Fits(SortOf(parameter.Kind), SortOfEnd(m_PutFor))))
				entry(parameter.Name + "###use " + parameter.Name, IconOf(parameter.Kind), "A parameter",
					[&] { AddParameterNode(parameter.Name); });
	size_t count = 0;
	if (hasClips)
		for (const AnimationDesk::ClipGroup& group : m_Characters.Clips())
			for (const AnimationDesk::Listed& clip : group.Clips)
				if (HasWords(clip.Name, m_Words) && count++ < 12)
					entry(std::format("{}###add clip {}", clip.Name, clip.Asset.ToText()), Icon::Animation, "",
						[&] { AddClip(clip.Asset); });
	if (isFirst)
		ImGui::TextDisabled("Nothing is called that");
}

void GraphPanel::DrawNodeMenu()
{
	const GraphNode node = *m_Desk.Graph.Find(m_MenuNode); // What is done here may move them.
	const bool canEdit = m_Workspace.IsEditing(), canChange = canEdit && CanDuplicate();
	if (node.Kind == GraphNodeKind::Clip)
	{
		if (MenuItem("Open in the Timeline", Icon::Animation, "Double-click", false, bool(node.Clip)))
			OpenNode(node.Id);
		if (MenuItem("Another Clip...", Icon::List, nullptr, false, canEdit))
			Open(Menu::Clips, m_MenuAt);
		ImGui::Separator();
	}
	if (node.Kind == GraphNodeKind::StateMachine)
	{
		if (MenuItem("Open Its States", Icon::States, "Double-click"))
			OpenNode(node.Id);
		ImGui::Separator();
	}
	if (MenuItem("Rename", Icon::Rename, "F2", false, canEdit))
		Open(Menu::Rename, {});
	if (MenuItem("Duplicate", Icon::Duplicate, "Shift+D", false, canChange))
	{
		Duplicate();
		BeginGrab(true);
	}
	if (MenuItem("Copy", Icon::Copy, "Ctrl+C", false, CanDuplicate()))
		Copy();
	if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, canEdit && m_Desk.CanPaste()))
		Paste(m_PutAt);
	ImGui::Separator();
	if (MenuItem("Fold", Icon::Right, "H", node.IsFolded, canEdit))
		Fold();
	if (MenuItem("Arrange", Icon::Arrange, nullptr, false, canEdit && View().Picked.size() > 1))
	{
		ArrangeNodes(m_Desk.Graph, m_Desk.Sheet(), View().Picked);
		m_Desk.Commit("Arrange nodes");
	}
	ImGui::Separator();
	if (MenuItem("Delete", Icon::Trash, "Del", false, canChange))
		Remove(false);
	if (MenuItem("Delete and Join Wires", Icon::None, "Ctrl+X", false, canChange))
		Remove(true);
}

void GraphPanel::DrawRenameField()
{
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	ImGui::SetNextItemWidth(Pixels(200));
	if (!ImGui::InputText(
			"##graph node name", &m_NewName, ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue))
		return;
	ImGui::CloseCurrentPopup();
	GraphNode& node = *m_Desk.Graph.Find(m_MenuNode);
	if (m_NewName == TitleOf(node))
		return;
	if (node.Kind == GraphNodeKind::Parameter && node.Label.empty() && m_Desk.Graph.FindParameter(node.Parameter))
	{
		m_Desk.SetParameter(node.Parameter, Json::MakeObject({{"NewName", m_NewName}}),
			std::format("Rename {} to {}", node.Parameter, m_NewName));
		return;
	}
	node.Label = m_NewName == InfoOf(node.Kind).Title ? "" : m_NewName;
	m_Desk.Commit("Rename node");
}

void GraphPanel::DrawChoices()
{
	GraphNode* node = m_Desk.Graph.Find(m_MenuNode);
	const std::vector<GraphChoice>& choices = InfoOf(node->Kind).Choices;
	if (m_MenuChoice >= choices.size())
		return;
	const GraphChoice& choice = choices[m_MenuChoice];
	const std::string now = ChosenOf(*node, m_MenuChoice);
	MenuHeading(choice.Title.c_str());
	for (size_t i = 0; i < choice.Titles.size(); i++)
		if (MenuItem(choice.Titles[i].c_str(), Icon::None, nullptr, choice.Names[i] == now))
		{
			node = m_Desk.Graph.Find(m_MenuNode);
			node->Values.Set(choice.Name, choice.Names[i]);
			m_Desk.Commit(std::format("Change {}: {}", NameOf(*node), choice.Title));
		}
}

} // namespace Engine::Editor::Ui
