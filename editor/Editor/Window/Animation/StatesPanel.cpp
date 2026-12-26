#include "Editor/Window/Animation/StatesPanel.h"

#include "Editor/Animation/GraphShape.h"
#include "Editor/Window/Animation/GraphLook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

StatesPanel::StatesPanel(const Parts& parts)
	: GraphFrame(parts, PanelId::StateMachine, &GraphSettings::StatesSide, "an arrow, for its condition"),
	  Canvas(parts.Shared, PanelId::StateMachine)
{
}

void StatesPanel::Restart()
{
	Reset();
	m_Taken = 0;
	m_Over = {};
	if (!m_Desk.Graph.FindState(m_Renamed))
		m_Renamed = 0;
}

void StatesPanel::DrawNoSheet()
{
	EmptyNote(Icon::States, "There is no state machine in this graph",
		"It has states that follow each other by conditions, as standing, walking and falling do");
	const float width = Pixels(190);
	const ImVec2 at = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
	ImGui::SetCursorScreenPos({at.x + std::floor((size.x - width) / 2),
		at.y + std::min(std::floor(size.y / 2) + Pixels(44), size.y - Pixels(36))});
	if (!Button("New State Machine", Icon::Plus, {.IsEnabled = m_Shared.IsEditing(), .IsFlat = false, .Width = width},
			"A node of the graph, which goes to the Output if nothing does yet"))
		return;
	AnimationGraph& graph = m_Desk.Graph;
	const GraphNode output = *graph.OutputOf(0);
	GraphNode node = MakeGraphNode(GraphNodeKind::StateMachine, output.Position - vec2(300, 0));
	node.Id = graph.FreeId();
	const uint32_t id = node.Id;
	graph.Nodes.push_back(std::move(node));
	if (!graph.WireInto(output.Id, "Pose"))
		static_cast<void>(graph.Connect({id, output.Id, "Pose"}));
	if (m_Desk.Commit("Add State Machine"))
		m_Desk.OpenPart(id);
}

std::optional<uint32_t> StatesPanel::Above() const
{
	const GraphNode* machine = m_Desk.Graph.Find(m_Desk.Machine());
	return machine ? std::optional(machine->State) : std::nullopt;
}

void StatesPanel::ArrangeSheet()
{
	ArrangeStates(m_Desk.Graph, m_Desk.Machine());
	m_Desk.Commit("Arrange states");
	Frame(true);
}

// --- the menus ---

void StatesPanel::Open(Menu menu, ImVec2 at)
{
	m_ToOpen = menu;
	m_MenuAt = at;
}

void StatesPanel::AddFromHeader(ImVec2 at)
{
	m_PutAt = ToVec(m_Paper.ToPaper(Middle()));
	Open(Menu::Add, at);
}

void StatesPanel::DrawPopups()
{
	constexpr std::array ids = {"", "add state", "state", "transition", "clip of state", "clip to add"};
	if (const Menu menu = std::exchange(m_ToOpen, Menu::None); menu != Menu::None && HasSheet())
	{
		m_Words.clear();
		ImGui::OpenPopup(ids[static_cast<size_t>(menu)]);
	}
	const auto draw = [&](Menu menu, const auto& fill)
	{
		if (!BeginPopupMenu(ids[static_cast<size_t>(menu)], m_MenuAt))
			return;
		const bool isThere = menu == Menu::State        ? !PickedStates().empty()
							 : menu == Menu::Transition ? m_Desk.Graph.FindTransition(View().Active) != nullptr
							 : menu == Menu::Clips      ? m_Desk.Graph.FindState(m_MenuState) != nullptr
														: true;
		if (HasSheet() && isThere)
			fill();
		else
			ImGui::CloseCurrentPopup();
		EndPopupMenu();
	};
	draw(Menu::Add, [&] { DrawAddMenu(); });
	draw(Menu::State, [&] { DrawStateMenu(); });
	draw(Menu::Transition, [&] { DrawTransitionMenu(); });
	draw(Menu::Clips,
		[&]
		{
			const Playing playing = PlayingOf(m_MenuState);
			if (const auto clip = DrawClipChoices(m_Characters, playing.Only ? playing.Only->Clip : AssetId(), m_Words))
				GiveClip(m_MenuState, *clip);
		});
	draw(Menu::NewClip,
		[&]
		{
			if (const auto clip = DrawClipChoices(m_Characters, {}, m_Words))
				AddStateOf(*clip, m_PutAt);
		});
}

void StatesPanel::DrawAddMenu()
{
	const bool canEdit = m_Shared.IsEditing();
	if (MenuItem("New State", Icon::Plus, "Double-click", false, canEdit))
		AddState(m_PutAt);
	if (MenuItem("New State from a Clip...", Icon::Animation, nullptr, false, canEdit))
		Open(Menu::NewClip, m_MenuAt);
	if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, canEdit && m_Desk.CanPaste()))
		Paste(m_PutAt);
	ImGui::Separator();
	if (MenuItem("Arrange", Icon::Arrange, nullptr, false, canEdit && Machine().First))
		ArrangeSheet();
	if (MenuItem("Frame All", Icon::FrameAll, "Home"))
		Frame(true);
}

void StatesPanel::DrawStateMenu()
{
	const bool canEdit = m_Shared.IsEditing();
	if (const GraphState* state = m_Desk.Graph.FindState(View().Active))
	{
		const uint32_t id = state->Id;
		if (MenuItem("Go to This State Now", Icon::Play, nullptr, false, !m_Desk.IsInGame()))
			m_Desk.Ask(id);
		if (MenuItem("Begin Here", Icon::ToStart, nullptr, Machine().First == id, canEdit && Machine().First != id))
		{
			Machine().First = id;
			m_Desk.Commit("Begin in " + m_Desk.NameOfPart(id));
		}
		if (MenuItem("Open Its Graph", Icon::Nodes, "Double-click"))
			m_Desk.OpenPart(id);
		if (MenuItem("Choose Its Clip...", Icon::Animation, nullptr, false,
				canEdit && (PlayingOf(id).Only || PlayingOf(id).IsNothing)))
		{
			m_MenuState = id;
			Open(Menu::Clips, m_MenuAt);
		}
		ImGui::Separator();
		if (MenuItem("Rename", Icon::Rename, "F2", false, canEdit))
			OpenRename();
	}
	if (MenuItem("Duplicate", Icon::Duplicate, "Shift+D", false, canEdit))
	{
		Duplicate();
		BeginGrab(true);
	}
	if (MenuItem("Copy", Icon::Copy, "Ctrl+C"))
		Copy();
	ImGui::Separator();
	if (MenuItem("Delete", Icon::Trash, "Del", false, canEdit))
		Remove(false);
}

void StatesPanel::DrawTransitionMenu()
{
	const GraphTransition transition = *m_Desk.Graph.FindTransition(View().Active);
	const bool canEdit = m_Shared.IsEditing();
	if (MenuItem("Take It Now", Icon::Play, nullptr, false, !m_Desk.IsInGame()))
		m_Desk.Ask(transition.Id);
	if (MenuItem("Turn It Round", Icon::Flip, nullptr, false, canEdit && transition.From != 0))
		TurnRound(transition.Id);
	if (MenuItem("Off", Icon::None, "M", transition.IsOff, canEdit))
		TurnOff();
	ImGui::Separator();
	if (MenuItem("Delete", Icon::Trash, "Del", false, canEdit))
		Remove(false);
}

// --- what is done to the machine ---

std::vector<uint32_t> StatesPanel::PickedStates() const
{
	std::vector<uint32_t> states;
	for (const uint32_t id : View().Picked)
		if (m_Desk.Graph.FindState(id))
			states.push_back(id);
	return states;
}

StatesPanel::Playing StatesPanel::PlayingOf(uint32_t state) const
{
	Playing playing;
	const GraphNode* output = m_Desk.Graph.OutputOf(state);
	if (!output)
		return playing;
	const GraphWire* into = m_Desk.Graph.WireInto(output->Id, "Pose");
	playing.IsNothing = !into;
	bool hasMore = false;
	for (const GraphNode& node : m_Desk.Graph.Nodes)
	{
		if (node.State != state)
			continue;
		hasMore |= node.Kind == GraphNodeKind::StateMachine;
		if (node.Kind == GraphNodeKind::Clip && ++playing.Clips == 1)
			playing.Only = &node;
	}
	if (playing.Clips != 1 || hasMore || playing.IsNothing)
		playing.Only = nullptr;
	return playing;
}

uint32_t StatesPanel::MakeState(AssetId clip, vec2 middle)
{
	AnimationGraph& graph = m_Desk.Graph;
	const std::string name = graph.FreeStateName(m_Desk.Machine(), clip ? m_Desk.NameOfClip(clip) : "State");
	const vec2 size = SizeOfState(name), at = FreePlace(middle, size);
	const uint32_t id = graph.AddState(m_Desk.Machine(), name, at);
	if (clip)
		PutClip(id, clip);
	View().Pick(id);
	// The view goes to where all of it is seen, with the field for its name, which is wider when it is far away.
	const vec2 low = ToVec(m_Paper.ToScreen(at.x, at.y)), high = low + size * m_Paper.Unit,
			   beside(std::max(0.0f, (Pixels(140) - (high.x - low.x)) / 2), 0),
			   least = ToVec(m_Paper.Low) + vec2(Pixels(12), Pixels(38)),
			   most = ToVec(m_Paper.High) - vec2(Pixels(12), Pixels(12)),
			   by = glm::max(least - (low - beside), vec2(0)) + glm::min(most - (high + beside), vec2(0));
	View().Corner.x -= by.x / m_Paper.Unit;
	View().Corner.y -= by.y / m_Paper.Unit;
	return id;
}

void StatesPanel::AddState(vec2 middle)
{
	const uint32_t id = MakeState({}, middle);
	if (m_Desk.Commit("New state"))
	{
		View().Pick(id);
		OpenRename();
	}
}

void StatesPanel::AddStateOf(AssetId clip, vec2 middle)
{
	const uint32_t id = MakeState(clip, middle);
	m_Desk.Commit("New state " + m_Desk.NameOfPart(id));
	View().Pick(id);
	m_Shared.NoteUse(clip);
}

void StatesPanel::PutClip(uint32_t state, AssetId clip)
{
	AnimationGraph& graph = m_Desk.Graph;
	if (const GraphNode* only = PlayingOf(state).Only)
	{
		graph.Find(only->Id)->Clip = clip;
		return;
	}
	const GraphNode output = *graph.OutputOf(state);
	GraphNode node = MakeGraphNode(GraphNodeKind::Clip, output.Position - vec2(260, 0));
	node.Id = graph.FreeId();
	node.State = state;
	node.Clip = clip;
	const uint32_t id = node.Id;
	graph.Nodes.push_back(std::move(node));
	static_cast<void>(graph.Connect({id, output.Id, "Pose"}));
}

void StatesPanel::GiveClip(uint32_t state, AssetId clip)
{
	PutClip(state, clip);
	View().Pick(state);
	m_Desk.Commit(std::format("{} plays {}", m_Desk.NameOfPart(state), m_Desk.NameOfClip(clip)));
	m_Shared.NoteUse(clip);
}

void StatesPanel::RenameState(uint32_t id, const std::string& name)
{
	GraphState* state = m_Desk.Graph.FindState(id);
	if (!state || name.empty() || name == state->Name)
		return;
	const std::string before = std::exchange(state->Name, ""); // Its own name is not one that is taken.
	const std::string now = m_Desk.Graph.FreeStateName(state->Machine, name);
	state->Name = now;
	if (now != name)
		m_Shared.Say(std::format("There is a state {} already: this one is {}", name, now));
	m_Desk.Commit(std::format("Rename {} to {}", before, now));
}

void StatesPanel::AskForParameter(uint32_t id, const std::string& name)
{
	GraphTransition& transition = *m_Desk.Graph.FindTransition(id);
	const GraphParameter* parameter = m_Desk.Graph.FindParameter(name);
	if (parameter && IsThreeNumbers(SortOf(parameter->Kind)))
		return m_Shared.Say(std::format("{} is a {}: conditions ask for numbers and switches", parameter->Name,
								parameter->Kind == ParameterKind::Vec3 ? "Vec3" : "Quat"),
			LogLevel::Warning);
	const std::optional<std::string> condition =
		parameter ? AskForToo(m_Desk.Graph, transition.Condition, *parameter) : std::nullopt;
	if (!condition)
		return;
	transition.Condition = *condition;
	transition.Wait = TransitionWait::Condition;
	View().Pick(id);
	m_Desk.Commit(std::format("Change {}: condition", m_Desk.NameOfPart(id)));
}

void StatesPanel::TurnRound(uint32_t id)
{
	GraphTransition& transition = *m_Desk.Graph.FindTransition(id);
	if (!transition.From)
		return;
	std::swap(transition.From, transition.To);
	m_Desk.Commit("Turn round " + m_Desk.NameOfPart(id));
}

void StatesPanel::TurnOff()
{
	std::vector<GraphTransition*> all;
	for (const uint32_t id : View().Picked)
		if (GraphTransition* transition = m_Desk.Graph.FindTransition(id))
			all.push_back(transition);
	if (all.empty())
		return;
	const GraphTransition* lead = m_Desk.Graph.FindTransition(View().Active);
	const bool isOff = !(lead ? lead : all[0])->IsOff;
	for (GraphTransition* transition : all)
		transition->IsOff = isOff;
	m_Desk.Commit((isOff ? "Switch off " : "Switch on ") +
				  (all.size() == 1 ? m_Desk.NameOfPart(all[0]->Id) : std::string("transitions")));
}

} // namespace Engine::Editor::Ui
