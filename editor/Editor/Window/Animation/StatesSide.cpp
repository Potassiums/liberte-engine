// What can be set of the state or the arrow that is chosen, below the character.
#include "Editor/Window/Animation/StatesPanel.h"
#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

// Below each other: names at the left, and what is set of them at the right.
class Rows
{
public:
	explicit Rows(float width)
		: Width(width),
		  Names(Pixels(68))
	{
	}
	// The cursor is where the field goes then. Returns that place.
	ImVec2 Next(const char* name)
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		ImGui::Dummy({Width, Pixels(27)});
		m_After = {at.x, at.y + Pixels(27)};
		TextIn(ImGui::GetWindowDrawList(), at, {at.x + Names - Pixels(4), at.y + FieldHeight()}, name, s_Colors.Dim);
		ImGui::SetCursorScreenPos({at.x + Names, at.y});
		return {at.x + Names, at.y};
	}
	void End() const { ImGui::SetCursorScreenPos(m_After); }
	float Room() const { return Width - Names; }

	const float Width, Names; // Pixels.

private:
	ImVec2 m_After{};
};

// A box to tick, with words beside it that do the same.
bool TickRow(
	const std::string& name, const char* words, bool& isOn, float width, const char* note, const char* keys = nullptr)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	bool isChanged = CheckBox(("##" + name).c_str(), isOn);
	NameItem(ImGui::GetItemID(), name.c_str());
	Hint(note, keys);
	ImGui::SetCursorScreenPos({at.x + Pixels(24), at.y});
	if (ImGui::InvisibleButton((name + " words").c_str(), {width - Pixels(24), FieldHeight()}))
	{
		isOn = !isOn;
		isChanged = true;
	}
	Hint(note, keys);
	TextIn(ImGui::GetWindowDrawList(), {at.x + Pixels(25), at.y}, {at.x + width, at.y + FieldHeight()}, words,
		ImGui::IsItemHovered() ? s_Colors.Bright : s_Colors.Text);
	return isChanged;
}

struct Half
{
	const char* Name;
	const char* Note;
};
// One of two, side by side. True when it became the other one.
bool ChooseHalf(const char* id, const std::array<Half, 2>& halves, bool& isSecond, float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float first = std::floor(width / 2);
	bool isChanged = false;
	ImGui::PushID(id);
	for (const bool second : {false, true})
	{
		const Half& half = halves[second ? 1 : 0];
		ImGui::SetCursorScreenPos({at.x + (second ? first : 0), at.y});
		if (Button(half.Name, Icon::None,
				{.IsOn = isSecond == second,
					.IsFlat = false,
					.Width = second ? width - first : first,
					.Corners = second ? ImDrawFlags_RoundRight : ImDrawFlags_RoundLeft},
				half.Note) &&
			isSecond != second)
		{
			isSecond = second;
			isChanged = true;
		}
	}
	ImGui::PopID();
	return isChanged;
}

void DrawGroupHead(const char* name, float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRectFilled({at.x, at.y + Pixels(6)}, {at.x + width, at.y + Pixels(6) + 1}, s_Colors.Edge);
	TextIn(list, {at.x, at.y + Pixels(11)}, {at.x + width, at.y + Pixels(33)}, name, s_Colors.Dim);
	ImGui::Dummy({width, Pixels(35)});
	ImGui::SetCursorScreenPos({at.x, at.y + Pixels(35)});
}

} // namespace

bool StatesPanel::Holds(const GraphTransition& transition) const
{
	const GraphStay* now = StayNow();
	const Result<float> value = m_Desk.Work(transition.Condition, now ? now->Seconds : 0);
	return value && *value > 0.5f;
}

void StatesPanel::DrawDetails(float width)
{
	// As long as what was typed is on its way, the one that it belongs to stays.
	if (ImGui::GetCurrentContext()->InputTextDeactivatedState.ID == 0)
		m_AtSide = View().Active;
	const GraphState* state = m_Desk.Graph.FindState(m_AtSide);
	const GraphTransition* transition = m_Desk.Graph.FindTransition(m_AtSide);
	ImGui::PushID(static_cast<int>(m_AtSide));
	if (state && state->Machine == m_Desk.Machine())
		DrawStateDetails(m_AtSide, width);
	else if (transition && transition->Machine == m_Desk.Machine())
		DrawTransitionDetails(m_AtSide, width);
	else if (m_AtSide == s_AnyId)
		DrawAnyDetails(width);
	else if (m_AtSide == s_EntryId)
		DrawEntryDetails(width);
	else
		DrawHelpDetails(width);
	ImGui::Dummy({0, 0});
	ImGui::PopID();
}

// The name, with a button at its right that has the character go there.
bool StatesPanel::DrawHeadWithPlay(Icon icon, const std::string& name, const char* id, const char* note, float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float each = Pixels(26);
	const size_t others = View().Picked.size();
	DrawDetailsHead(
		icon, name, others > 1 ? std::format("and {} more", others - 1) : std::string(), width - each - Pixels(4));
	const ImVec2 after = ImGui::GetCursorScreenPos();
	ImGui::SetCursorScreenPos({at.x + width - each, at.y});
	const bool isPressed = Button(id, Icon::Play, {.IsEnabled = !m_Desk.IsInGame(), .Width = each}, note);
	ImGui::SetCursorScreenPos(after);
	return isPressed;
}

void StatesPanel::DrawStateDetails(uint32_t id, float width)
{
	const GraphState state = *m_Desk.Graph.FindState(id);
	const Playing playing = PlayingOf(id);
	const bool canEdit = m_Shared.IsEditing();
	if (DrawHeadWithPlay(Icon::States, state.Name, "##go to state", "Go to this state now", width))
		m_Desk.Ask(id);
	Rows rows(width);
	ImGui::BeginDisabled(!canEdit);
	rows.Next("Name");
	std::string name = state.Name;
	if (TextField("##state's name", name, rows.Room()).IsDone)
		RenameState(id, name);
	rows.End();

	const ImVec2 what = rows.Next("Plays");
	const float each = Pixels(28), field = rows.Room() - each - Pixels(4);
	if (playing.Only || playing.IsNothing)
	{
		const AssetId clip = playing.Only ? playing.Only->Clip : AssetId();
		const bool isMissing = clip && !m_Shared.Edited.Assets().Find(clip);
		if (ListField("state's clip", clip ? m_Desk.NameOfClip(clip) : "Choose a clip",
				{.Look = Icon::Animation, .IconColor = isMissing ? s_Colors.Bad : 0, .IsFaint = !clip}, field))
		{
			m_MenuState = id;
			Open(Menu::Clips, {what.x, what.y + FieldHeight() + Pixels(2)});
		}
		NameItem(ImGui::GetItemID(), "state's clip");
	}
	else
		TextIn(ImGui::GetWindowDrawList(), what, {what.x + field, what.y + FieldHeight()},
			playing.Clips == 1 ? "1 clip" : std::format("{} clips", playing.Clips), s_Colors.Text);
	ImGui::EndDisabled();
	ImGui::SetCursorScreenPos({what.x + field + Pixels(4), what.y});
	if (Button("##open its graph", Icon::Nodes, {.IsFlat = false, .Width = each}, "What it plays, as nodes",
			"Double-click"))
		m_Desk.OpenPart(id);
	rows.End();
	if (const std::string* problem = playing.Only ? m_Desk.ProblemOf(playing.Only->Id) : m_Desk.ProblemOf(id))
		DrawWords(Sentence(*problem), s_Colors.Warning, width);

	rows.Next("On entry");
	bool startsAgain = state.StartsAgain;
	ImGui::BeginDisabled(!canEdit);
	if (TickRow("starts anew", "It starts anew", startsAgain, rows.Room(),
			"On: each time it is entered it plays from the beginning\nOff: it goes on where it was left"))
	{
		m_Desk.Graph.FindState(id)->StartsAgain = startsAgain;
		m_Desk.Commit(state.Name + (startsAgain ? " starts anew" : " goes on where it was"));
	}
	ImGui::EndDisabled();
	rows.End();
	DrawGroupHead("Leads to", width);
	DrawLeads(id, "Nothing yet: drag from its edge to another state", width);
}

void StatesPanel::DrawLeads(uint32_t from, const char* none, float width)
{
	std::vector<const GraphTransition*> all;
	for (const GraphTransition& each : m_Desk.Graph.Transitions)
		if (each.Machine == m_Desk.Machine() && each.From == from)
			all.push_back(&each);
	std::ranges::stable_sort(all, {}, &GraphTransition::Priority);
	if (all.empty())
		DrawWords(none, s_Colors.Dim, width);
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float height = Pixels(26);
	uint32_t chosen = 0;
	for (const GraphTransition* each : all)
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const std::string to = m_Desk.NameOfPart(each->To);
		ImGui::PushID(static_cast<int>(each->Id));
		if (ImGui::InvisibleButton("leads", {width, height}))
			chosen = each->Id;
		NameItem(ImGui::GetItemID(), ("leads to " + to).c_str());
		const bool isHovered = ImGui::IsItemHovered();
		if (isHovered)
			list->AddRectFilled(at, {at.x + width, at.y + height}, s_Colors.Hover, Pixels(3));
		const ImU32 wrong = WrongOf(*each);
		DrawSign({std::floor(at.x + Pixels(10)), std::floor(at.y + height / 2)}, Pixels(8), *each, false, false);
		const float left = at.x + Pixels(25), words = std::min(TextWidth(to), width * 0.5f);
		bool isCut = TextIn(list, {left, at.y}, {left + words + 1, at.y + height}, to,
			each->IsOff ? s_Colors.Dim
			: isHovered ? s_Colors.Bright
						: s_Colors.Text);
		const std::string when = each->IsOff                              ? "off"
								 : each->Wait == TransitionWait::Finished ? "at the end"
								 : each->Condition.empty()                ? "no condition"
																		  : each->Condition;
		isCut |= TextIn(list, {left + words + Pixels(12), at.y}, {at.x + width - Pixels(4), at.y + height}, when,
			wrong ? wrong : s_Colors.Dim);
		if (isCut)
			Hint(to + "\n" + when);
		ImGui::PopID();
		ImGui::SetCursorScreenPos({at.x, at.y + height});
	}
	if (chosen)
		View().Pick(chosen);
}

void StatesPanel::DrawTransitionDetails(uint32_t id, float width)
{
	GraphTransition transition = *m_Desk.Graph.FindTransition(id);
	const std::string name = m_Desk.NameOfPart(id);
	std::string what;
	bool isDone = false;
	const auto note = [&](bool isAny, bool isOver, const char* part)
	{
		if (!isAny)
			return;
		what = std::format("Change {}: {}", name, part);
		isDone |= isOver;
	};
	if (DrawHeadWithPlay(Icon::Forward, name, "##take transition", "Take it now", width))
		m_Desk.Ask(id);
	Rows rows(width);
	ImGui::BeginDisabled(!m_Shared.IsEditing());
	rows.Next("Waits for");
	bool isAtEnd = transition.Wait == TransitionWait::Finished;
	if (ChooseHalf("waits for",
			{{{"Condition", "It is taken as soon as the condition holds"},
				{"The End", "It is taken when what the state plays is at its end"}}},
			isAtEnd, rows.Room()))
	{
		transition.Wait = isAtEnd ? TransitionWait::Finished : TransitionWait::Condition;
		note(true, true, "what it waits for");
	}
	rows.End();
	if (!isAtEnd)
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const std::string* problem = transition.Condition.empty() ? nullptr : m_Desk.ProblemOf(id);
		const Edit edit = m_Condition.Draw(
			"condition", transition.Condition, m_Desk.Graph, {.IsCondition = true, .Wrong = problem}, width);
		note(bool(edit), edit.IsDone, "condition");
		TakeParameterForCondition(id, at, {at.x + width, at.y + FieldHeight()});
		ImGui::SetCursorScreenPos({at.x, at.y + Pixels(27)});
		if (problem)
			DrawWords(Sentence(*problem), s_Colors.Bad, width);
		else
		{
			const bool isEmpty = transition.Condition.empty(), holds = !isEmpty && Holds(transition);
			const float height = Pixels(20);
			const ImVec2 low = ImGui::GetCursorScreenPos();
			ImDrawList* list = ImGui::GetWindowDrawList();
			list->AddCircleFilled({low.x + Pixels(5), low.y + height / 2}, Pixels(3.5f),
				isEmpty ? s_Colors.Warning
				: holds ? s_Colors.AccentHot
						: s_Colors.Faint);
			TextIn(list, {low.x + Pixels(16), low.y}, {low.x + width, low.y + height},
				isEmpty ? "Without a condition it is never taken"
				: holds ? "Holds now"
						: "Does not hold now",
				holds ? s_Colors.Text : s_Colors.Dim);
			ImGui::Dummy({width, height + Pixels(3)});
			ImGui::SetCursorScreenPos({low.x, low.y + height + Pixels(3)});
		}
	}
	else
	{
		rows.Next("When");
		bool isBefore = transition.When == TransitionMoment::BeforeTheEnd;
		if (ChooseHalf("when",
				{{{"At the End", "The fade begins when it is over: it stands still meanwhile"},
					{"Before It", "The fade begins so early that both end together"}}},
				isBefore, rows.Room()))
		{
			transition.When = isBefore ? TransitionMoment::BeforeTheEnd : TransitionMoment::AtTheEnd;
			note(true, true, "when");
		}
		rows.End();
	}

	rows.Next("Fade");
	const float number = Pixels(64), picture = Pixels(30);
	double seconds = double(transition.Seconds);
	if (const Edit edit = NumberField(
			"##transition length", seconds, {.Low = 0, .High = 5, .Step = 0.01, .HasBar = false, .Unit = "s"}, number))
	{
		transition.Seconds = float(seconds);
		note(true, edit.IsDone, "length");
	}
	Hint("How long one goes over into the other. 0: at once");
	rows.End();
	const ImVec2 curveAt = rows.Next("Curve");
	bool isSmooth = transition.Curve == TransitionCurve::Smooth;
	if (ChooseHalf("curve", {{{"Linear", "Evenly"}, {"Smooth", "Slowly at both ends"}}}, isSmooth,
			rows.Room() - picture - Pixels(4)))
	{
		transition.Curve = isSmooth ? TransitionCurve::Smooth : TransitionCurve::Linear;
		note(true, true, "curve");
	}
	const ImVec2 low(curveAt.x + rows.Room() - picture, curveAt.y), high(low.x + picture, low.y + FieldHeight());
	DrawWell(ImGui::GetWindowDrawList(), low, high, false);
	std::array<ImVec2, 21> curve;
	for (size_t i = 0; i < curve.size(); i++)
	{
		const float along = float(i) / float(curve.size() - 1),
					share = isSmooth ? along * along * (3 - 2 * along) : along, inside = Pixels(5);
		curve[i] = {low.x + inside + (high.x - low.x - 2 * inside) * along,
			high.y - inside - (high.y - low.y - 2 * inside) * share};
	}
	ImGui::GetWindowDrawList()->AddPolyline(curve.data(), int(curve.size()), s_Colors.Text, Pixels(1.6f));
	rows.End();

	const ImVec2 order = rows.Next("Priority");
	double priority = transition.Priority;
	if (const Edit edit = NumberField(
			"##priority", priority, {.Low = -100, .High = 100, .Step = 0.1, .HasBar = false, .IsWhole = true}, number))
	{
		transition.Priority = static_cast<int>(std::lround(priority));
		note(true, edit.IsDone, "priority");
	}
	Hint("Of several that could be taken, the one with the lowest number is");
	ImGui::SetCursorScreenPos({order.x + number + Pixels(12), order.y});
	if (TickRow("transition off", "Off", transition.IsOff, Pixels(70), "It is never taken then", "M"))
		note(true, true, transition.IsOff ? "off" : "on");
	rows.End();
	ImGui::EndDisabled();
	if (what.empty())
		return;
	*m_Desk.Graph.FindTransition(id) = transition;
	m_Desk.Commit(what, isDone);
}

void StatesPanel::TakeParameterForCondition(uint32_t id, ImVec2 low, ImVec2 high)
{
	const ImGuiPayload* dragged = ImGui::GetDragDropPayload();
	if (!dragged || !dragged->IsDataType(s_ParameterPayload) || !m_Shared.IsEditing() ||
		!ImGui::BeginDragDropTargetCustom(ImRect(low, high), ImGui::GetID("into condition")))
		return;
	if (const std::optional<std::string> parameter = AcceptParameter())
		AskForParameter(id, *parameter);
	ImGui::EndDragDropTarget();
}

void StatesPanel::DrawAnyDetails(float width)
{
	DrawDetailsHead(Icon::States, m_Desk.NameOfPart(s_AnyId), "", width);
	DrawWords("Its transitions can be taken from whichever state it is in", s_Colors.Dim, width);
	DrawGroupHead("Leads to", width);
	DrawLeads(0, "Nothing yet: drag from its edge to a state", width);
}

void StatesPanel::DrawEntryDetails(float width)
{
	DrawDetailsHead(Icon::ToStart, m_Desk.NameOfPart(s_EntryId), "", width);
	std::vector<std::string> names;
	std::vector<uint32_t> ids;
	int now = -1;
	for (const GraphState& state : m_Desk.Graph.States)
		if (state.Machine == m_Desk.Machine())
		{
			if (state.Id == Machine().First)
				now = static_cast<int>(names.size());
			names.push_back(state.Name);
			ids.push_back(state.Id);
		}
	Rows rows(width);
	rows.Next("Begins in");
	ImGui::BeginDisabled(!m_Shared.IsEditing() || names.empty());
	if (ChoiceField("##begins in", now, names, rows.Room()) && now >= 0)
	{
		Machine().First = ids[static_cast<size_t>(now)];
		m_Desk.Commit("Begin in " + names[static_cast<size_t>(now)]);
	}
	Hint("The state it is in at first, and again from the beginning");
	ImGui::EndDisabled();
	rows.End();
}

void StatesPanel::DrawHelpDetails(float width)
{
	const GraphStay* now = StayNow();
	if (const GraphState* state = now ? m_Desk.Graph.FindState(now->State) : nullptr)
		DrawDetailsHead(Icon::States, "Now in " + state->Name, "", width);
	else if (Machine().First)
	{
		DrawDetailsHead(Icon::States, "Not played now", "", width);
		DrawWords("Nothing leads from it to the graph's Output, or its share there is 0", s_Colors.Dim, width);
	}
	DrawHelp({{"Double-click", "adds a state"}, {"A clip dropped here", "becomes a state"},
				 {"Drag from an edge", "draws a transition"}, {"Drag Entry's arrow", "says where it begins"},
				 {"Double-click a state", "shows what it plays"}},
		width);
}

} // namespace Engine::Editor::Ui
