// Where the states and the arrows between them are, and what the mouse takes hold of. What it does on any canvas is
// Canvas's.
#include "Editor/Animation/GraphShape.h"
#include "Editor/Window/Animation/StatesPanel.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_AnyWidth = 96, s_WidestState = 280; // Points.

float WordsWidth(const std::string& name) // Of a name at 100 %, in points.
{
	PushFace(Face::Strong);
	const float width = TextWidth(name) / ThemeScale();
	PopFace();
	return width;
}

float WidthOf(float words)
{
	return std::clamp(std::ceil((words + 50) / 8) * 8, s_StateSize.x, s_WidestState);
}

bool IsSource(uint32_t id)
{
	return id == s_EntryId || id == s_AnyId;
}

} // namespace

// --- where things are ---

vec2 StatesPanel::SizeOfState(const std::string& name)
{
	return {WidthOf(WordsWidth(name)), s_StateSize.y};
}

void StatesPanel::Measure()
{
	Follow();
	const AnimationGraph& graph = m_Desk.Graph;
	const GraphNode& machine = Machine();
	const std::vector<StateBox> before = std::exchange(m_Boxes, {});
	const auto put = [&](uint32_t id, vec2 at, vec2 size, float rounding)
	{ m_Boxes.push_back({id, at, at + size, rounding}); };
	put(s_EntryId, machine.EntryPosition, s_EntrySize, s_EntrySize.y / 2);
	// Its place is that of a box like the Entry's, so that they stand below each other.
	put(s_AnyId, machine.AnyPosition - vec2((s_AnyWidth - s_EntrySize.x) / 2, 0), {s_AnyWidth, s_EntrySize.y},
		s_EntrySize.y / 2);
	// From farther away the names stay readable: all are as large as the longest lets them be.
	const float zoom = View().Zoom;
	m_NameSize = std::max(zoom, 0.85f);
	for (const GraphState& state : graph.States)
	{
		if (state.Machine != machine.Id)
			continue;
		const float words = WordsWidth(state.Name), width = WidthOf(words);
		put(state.Id, state.Position, {width, s_StateSize.y}, 8);
		m_NameSize =
			std::min(m_NameSize, 0.97f * (width * m_Paper.Unit - BesideName()) / std::max(words * ThemeScale(), 1.0f));
	}
	m_NameSize = std::max(m_NameSize, IsDistant() && zoom < 0.4f ? zoom : std::max(zoom, 0.7f));
	std::ranges::stable_partition(m_Boxes, [&](const StateBox& box) { return !View().IsPicked(box.Id); });

	std::vector<StateArrow> arrows;
	const auto add = [&](uint32_t id, uint32_t from, uint32_t to)
	{
		if (FindBox(from) && FindBox(to))
			arrows.push_back({.Id = id, .From = from, .To = to});
	};
	add(s_EntryId, s_EntryId, machine.First);
	for (const GraphTransition& each : graph.Transitions)
		if (each.Machine == machine.Id)
			add(each.Id, each.From ? each.From : s_AnyId, each.To);
	const auto isSameArrow = [](const StateArrow& one, const StateArrow& other)
	{ return one.Id == other.Id && one.From == other.From && one.To == other.To; };
	const auto isSameBox = [](const StateBox& one, const StateBox& other)
	{ return one.Id == other.Id && one.Low == other.Low && one.High == other.High; };
	const float sign = SignRadius() / m_Paper.Unit;
	if (sign != m_LaidFor || !std::ranges::equal(m_Boxes, before, isSameBox) ||
		!std::ranges::equal(arrows, m_Arrows, isSameArrow)) // Else they lie where they did.
	{
		m_LaidFor = sign;
		LayArrows(arrows, m_Boxes, sign, s_EntryId);
		m_Arrows = std::move(arrows);
	}
	m_Seen = m_Arrows;
	for (StateArrow& arrow : m_Seen)
		arrow.Lay(Shown(*FindBox(arrow.From)), Shown(*FindBox(arrow.To)), m_Paper.Unit);
}

const StateBox* StatesPanel::FindBox(uint32_t id) const
{
	const auto found = std::ranges::find(m_Boxes, id, &StateBox::Id);
	return found == m_Boxes.end() ? nullptr : &*found;
}

StateBox StatesPanel::Shown(const StateBox& box) const
{
	return {box.Id, glm::round(ToVec(m_Paper.ToScreen(box.Low.x, box.Low.y))),
		glm::round(ToVec(m_Paper.ToScreen(box.High.x, box.High.y))), box.Rounding * m_Paper.Unit};
}

std::vector<ImVec2> StatesPanel::LineOf(const StateArrow& arrow) const
{
	std::vector<ImVec2> line;
	for (const vec2 point : arrow.Line())
		line.push_back({point.x, point.y});
	return line;
}

ImVec2 StatesPanel::SignOf(const StateArrow& arrow) const
{
	const vec2 at = glm::round(arrow.At(arrow.Sign));
	return {at.x, at.y};
}

float StatesPanel::SignRadius() const // As long as names can be read what is in it can be, too.
{
	return std::max(Pixels(m_Paper.Unit < 0.29f * ThemeScale() ? 2.5f : 7.5f), 10 * m_Paper.Unit);
}

float StatesPanel::BesideName() const
{
	return 2 * std::min(12 * m_Paper.Unit, Pixels(6)) + (IsDistant() ? 0 : 21 * m_Paper.Unit);
}

StatesPanel::Spot StatesPanel::BoxAt(ImVec2 point, float reach) const
{
	for (size_t i = m_Boxes.size(); i-- > 0;)
	{
		const StateBox box = Shown(m_Boxes[i]);
		const float distance = box.DistanceTo(ToVec(point)), height = box.High.y - box.Low.y;
		if (distance >= reach)
			continue;
		// Its edge is a band inside and around it. Far away only the latter. The small arrow in Entry and in Any state
		// is one as well.
		const float inside = m_Paper.Unit < 0.4f * ThemeScale() ? 0 : height * 0.2f;
		const bool isOnMark = inside > 0 && IsSource(box.Id) && point.x > box.High.x - height * 0.8f;
		return {box.Id, distance < -inside && !isOnMark ? Spot::Part::Middle : Spot::Part::Edge};
	}
	return {};
}

StatesPanel::Spot StatesPanel::SpotAt(ImVec2 point) const
{
	for (size_t i = m_Seen.size(); i-- > 0;)
		if (m_Seen[i].Id != s_EntryId && DistanceOf(point, SignOf(m_Seen[i])) < SignRadius() + Pixels(1))
			return {m_Seen[i].Id, Spot::Part::Line};
	if (const Spot box = BoxAt(point, 0); box.Id)
		return box;
	Spot best;
	float reach = Pixels(6);
	for (const StateArrow& arrow : m_Seen)
	{
		if (!arrow.IsSeen())
			continue;
		const std::vector<ImVec2> line = LineOf(arrow);
		if (const float distance = DistanceTo(line, point); distance < reach)
		{
			reach = distance;
			const bool isHead = DistanceOf(point, line.back()) < Pixels(12) + 11 * m_Paper.Unit;
			best = {arrow.Id, isHead ? Spot::Part::Head : Spot::Part::Line};
		}
	}
	if (best.Id && best.At == Spot::Part::Head) // It goes before the edge that it points at.
		return best;
	const Spot box = BoxAt(point, Pixels(7));
	return box.Id ? box : best;
}

uint32_t StatesPanel::ArrowUnder(ImVec2 point) const
{
	uint32_t best = 0;
	float reach = SignRadius() + Pixels(3);
	for (const StateArrow& arrow : m_Seen)
		if (const float distance = DistanceOf(point, SignOf(arrow)); arrow.Id != s_EntryId && distance < reach)
		{
			reach = distance;
			best = arrow.Id;
		}
	if (best || BoxAt(point, 0).Id)
		return best;
	reach = Pixels(11);
	for (const StateArrow& arrow : m_Seen)
		if (arrow.Id != s_EntryId && arrow.IsSeen())
			if (const float distance = DistanceTo(LineOf(arrow), point); distance < reach)
			{
				reach = distance;
				best = arrow.Id;
			}
	return best;
}

void StatesPanel::Frame(bool isAll)
{
	Measure();
	vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
	const auto isMeant = [&](uint32_t id)
	{
		return isAll || View().IsPicked(id) ||
			   std::ranges::any_of(m_Arrows,
				   [&](const StateArrow& arrow) // What an arrow joins belongs to it.
				   {
					   return View().IsPicked(arrow.Id) && arrow.Id != s_EntryId &&
							  (arrow.From == id || arrow.To == id);
				   });
	};
	std::vector<Part> parts;
	for (const StateBox& box : m_Boxes)
		if (isMeant(box.Id))
		{
			parts.push_back({box.Low, box.High});
			low = glm::min(low, box.Low);
			high = glm::max(high, box.High);
		}
	if (m_Boxes.size() == 2) // Room for the note beside them.
		high.x += 330;
	FrameBox(low - vec2(0, 30), high, parts); // For the bubble over the state it is in.
}

// --- what becomes of it ---

std::optional<vec2> StatesPanel::PositionOf(uint32_t id) const
{
	if (id == s_EntryId)
		return Machine().EntryPosition;
	if (id == s_AnyId)
		return Machine().AnyPosition;
	const GraphState* state = m_Desk.Graph.FindState(id);
	return state ? std::optional(state->Position) : std::nullopt;
}

void StatesPanel::Place(uint32_t id, vec2 at)
{
	if (id == s_EntryId)
		Machine().EntryPosition = at;
	else if (id == s_AnyId)
		Machine().AnyPosition = at;
	else if (GraphState* state = m_Desk.Graph.FindState(id))
		state->Position = at;
}

vec2 StatesPanel::FreePlace(vec2 middle, vec2 size) const
{
	const CanvasSettings& settings = m_Workspace.Settings().Canvas;
	std::vector<StateArrow> arrows;
	std::ranges::copy_if(m_Arrows, std::back_inserter(arrows), [](const StateArrow& arrow) { return arrow.IsSeen(); });
	const auto isSeen = [&](vec2 at)
	{
		const ImVec2 low = m_Paper.ToScreen(at.x, at.y), high = m_Paper.ToScreen(at.x + size.x, at.y + size.y);
		return low.x >= m_Paper.Low.x + Pixels(12) && low.y >= m_Paper.Low.y + Pixels(38) &&
			   high.x <= m_Paper.High.x - Pixels(12) && high.y <= m_Paper.High.y - Pixels(12) &&
			   std::ranges::none_of(m_OnTop, [&](const ImVec4& place)
				   { return low.x < place.z && high.x > place.x && low.y < place.w && high.y > place.y; });
	};
	return FindFreePlace(middle - size / 2.0f, size, settings.Snap ? settings.Step : 1, m_Boxes, arrows,
		SignRadius() / m_Paper.Unit, isSeen);
}

void StatesPanel::EndMove(std::span<const uint32_t> ids, bool hasMoved, bool isCopied, bool)
{
	if (isCopied)
		m_Desk.Commit(ids.size() == 1 ? "Duplicate state" : "Duplicate states");
	else if (hasMoved)
		m_Desk.Commit(ids.size() == 1 ? "Move " + m_Desk.NameOfPart(ids[0]) : "Move states");
}

void StatesPanel::PickAll()
{
	std::vector<uint32_t> ids;
	for (const StateArrow& arrow : m_Arrows)
		if (arrow.Id != s_EntryId)
			ids.push_back(arrow.Id);
	for (const StateBox& box : m_Boxes)
		ids.push_back(box.Id);
	View().PickAll(std::move(ids));
}

void StatesPanel::PickInBox(vec2 low, vec2 high)
{
	const auto add = [&](uint32_t id)
	{
		if (!View().IsPicked(id))
			View().Pick(id, true);
	};
	for (const StateArrow& arrow : m_Arrows)
		if (const vec2 at = arrow.At(arrow.Sign);
			arrow.Id != s_EntryId && at.x > low.x && at.x < high.x && at.y > low.y && at.y < high.y)
			add(arrow.Id);
	for (const StateBox& box : std::vector(m_Boxes))
		if (box.IsOver(low, high))
			add(box.Id);
}

void StatesPanel::CutAlong(std::span<const ImVec2> line)
{
	std::vector<uint32_t> cut;
	for (const StateArrow& arrow : m_Seen)
		if (arrow.Id != s_EntryId && arrow.IsSeen() && AreCrossing(LineOf(arrow), line))
			cut.push_back(arrow.Id);
	if (cut.empty())
		return;
	m_Desk.Graph.Remove(cut);
	m_Desk.Commit(cut.size() == 1 ? "Cut a transition" : "Cut transitions");
}

void StatesPanel::Duplicate()
{
	View().PickAll(m_Desk.Duplicate(PickedStates()));
}

void StatesPanel::Remove(bool)
{
	const std::vector<uint32_t> states = PickedStates();
	std::vector<uint32_t> all = states;
	for (const uint32_t id : View().Picked)
		if (m_Desk.Graph.FindTransition(id))
			all.push_back(id);
	if (all.empty())
		return;
	const std::string label = all.size() == 1   ? "Delete " + m_Desk.NameOfPart(all[0])
							  : !states.empty() ? "Delete states"
												: "Delete transitions";
	m_Desk.Graph.Remove(all);
	m_Desk.Commit(label);
}

void StatesPanel::Paste(vec2 at)
{
	const std::vector<uint32_t> made = m_Desk.Paste(at, true);
	if (made.empty())
		return;
	View().PickAll(made);
	m_Desk.Commit(made.size() == 1 ? "Paste state" : "Paste states");
}

void StatesPanel::OpenMenuFor(ImVec2 at)
{
	const uint32_t id = SpotAt(at).Id;
	if (!id || IsSource(id))
	{
		OpenAddMenu(at);
		return;
	}
	if (View().IsPicked(id))
		View().Active = id;
	else
		View().Pick(id);
	Open(FindBox(id) ? Menu::State : Menu::Transition, at);
}

void StatesPanel::OpenRename()
{
	if (!m_Desk.Graph.FindState(View().Active))
		return;
	m_Renamed = View().Active;
	m_StartsName = true;
}

void StatesPanel::UseOwnKeys()
{
	if (m_Workspace.IsEditing() && ImGui::IsKeyChordPressed(ImGuiKey_M))
		TurnOff();
}

// --- the mouse ---

void StatesPanel::Aim(bool isFree)
{
	const Spot now = isFree ? SpotAt(ImGui::GetIO().MousePos) : Spot();
	m_Rested = now == m_Over ? m_Rested + ImGui::GetIO().DeltaTime : 0;
	m_Over = now;
}

Canvas::Act StatesPanel::Press(ImVec2 at)
{
	m_Over = SpotAt(ImGui::GetIO().MousePos);
	m_Pressed = m_Over.Id;
	m_Taken = 0;
	const bool isDouble = ImGui::IsMouseDoubleClicked(0) && !m_IsMore;
	if (!m_Over.Id)
	{
		if (!isDouble || !m_Workspace.IsEditing())
			return Act::Box;
		AddState(ToVec(at));
		return Act::None;
	}
	if (isDouble && m_Desk.Graph.FindState(m_Over.Id))
	{
		View().Pick(m_Over.Id);
		m_Desk.OpenPart(m_Over.Id);
		return Act::None;
	}
	return Act::Press;
}

bool StatesPanel::BeginsWire()
{
	using enum Spot::Part;
	m_Loose = m_Over;
	const GraphTransition* transition = m_Desk.Graph.FindTransition(m_Over.Id);
	if (transition && m_Over.At == Head) // It comes off, and hangs on its other end.
	{
		m_Taken = transition->Id;
		m_Loose = {transition->From ? transition->From : s_AnyId, Edge};
		return true;
	}
	return m_Over.At == Edge || (m_Over.Id == s_EntryId && m_Over.At != Middle);
}

void StatesPanel::DropWire()
{
	AnimationGraph& graph = m_Desk.Graph;
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const uint32_t to = BoxAt(mouse, Pixels(7)).Id, from = m_Loose.Id, taken = std::exchange(m_Taken, 0);
	const bool isFar = DistanceOf(mouse, m_FromScreen) > Pixels(12);
	if (!FindBox(from) || (taken && !graph.FindTransition(taken)))
		return;
	const auto remark = [&](const char* text) { m_Workspace.Say(text, LogLevel::Warning); };
	if (to && !graph.FindState(to))
	{
		if (to != from)
			remark(to == s_EntryId ? "Nothing leads to Entry" : "Nothing leads to Any state");
	}
	else if (to && from == s_EntryId)
	{
		if (Machine().First == to)
			return;
		Machine().First = to;
		m_Desk.Commit("Begin in " + m_Desk.NameOfPart(to));
	}
	else if (to && from == to)
	{
		if (taken || isFar)
			remark("A state can't lead to itself");
	}
	else if (to && taken)
	{
		GraphTransition& transition = *graph.FindTransition(taken);
		if (transition.To == to)
			return;
		transition.To = to;
		m_Desk.Commit("Transition " + m_Desk.NameOfPart(taken));
	}
	else if (to)
		Join(from, to, {});
	else if (from != s_EntryId && !taken && isFar && ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High, false))
	{
		// Into the open: a new state, whose near edge is where the arrow was let go.
		const vec2 at = ToVec(m_Paper.ToPaper(mouse)), way = at - FindBox(from)->Middle();
		const float share = 0.5f / std::max({std::abs(way.x) / s_StateSize.x, std::abs(way.y) / s_StateSize.y, 0.001f});
		const uint32_t made = MakeState({}, at + way * share);
		Join(from, made, "New state");
		View().Pick(made);
		OpenRename();
	}
}

void StatesPanel::Join(uint32_t from, uint32_t to, const std::string& label)
{
	AnimationGraph& graph = m_Desk.Graph;
	GraphTransition made{
		.Id = graph.FreeId(), .Machine = m_Desk.Machine(), .From = from == s_AnyId ? 0 : from, .To = to};
	const uint32_t id = made.Id;
	graph.Transitions.push_back(std::move(made));
	View().Pick(id);
	m_Desk.Commit(label.empty() ? "Transition " + m_Desk.NameOfPart(id) : label);
}

// --- what is dragged onto it ---

std::optional<StatesPanel::Landing> StatesPanel::LandingOf(
	AssetId clip, const std::string& name, std::string& note) const
{
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const AnimationGraph& graph = m_Desk.Graph;
	if (!clip) // A parameter, into a condition.
	{
		const GraphParameter* asked = graph.FindParameter(name);
		const GraphTransition* transition = graph.FindTransition(ArrowUnder(mouse));
		if (!asked || !transition)
		{
			note = "Onto an arrow: into its condition";
			return {};
		}
		const std::string arrow = m_Desk.NameOfPart(transition->Id);
		const std::optional<std::string> condition = AskForToo(graph, transition->Condition, *asked);
		if (!condition)
		{
			note = std::format("{} asks for {} already", arrow, asked->Name);
			return {};
		}
		note = std::format("{}: when {}{}", arrow, *condition,
			transition->Wait == TransitionWait::Finished ? ", no longer at the end" : "");
		return Landing{.On = transition->Id};
	}
	const GraphState* state = graph.FindState(BoxAt(mouse, 0).Id);
	if (state)
	{
		const Playing playing = PlayingOf(state->Id);
		if (playing.Only && playing.Only->Clip == clip)
		{
			note = state->Name + " plays it already";
			return {};
		}
		if (playing.Only || playing.IsNothing) // That one plays it then.
		{
			note = state->Name + " plays it";
			return Landing{.On = state->Id};
		}
	}
	note = state ? std::format("New state: {} plays several clips", state->Name) : "New state";
	const vec2 size = SizeOfState(graph.FreeStateName(m_Desk.Machine(), m_Desk.NameOfClip(clip)));
	return Landing{.At = FreePlace(ToVec(m_Paper.ToPaper(mouse)), size), .Size = size};
}

void StatesPanel::AcceptDrop() // A clip out of the Content Browser or the Timeline, or one of the parameters.
{
	m_Landing.reset();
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
	std::string note;
	m_Landing = LandingOf(clip, parameter, note);
	if (ImGui::BeginTooltip()) // Goes on in the one that hangs on the pointer.
	{
		ImGui::TextDisabled("%s", note.c_str());
		ImGui::EndTooltip();
	}
	const ImGuiPayload* taken = ImGui::AcceptDragDropPayload(isAsset ? s_AssetPayload : s_ParameterPayload,
		ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
	if (!taken || !taken->IsDelivery())
		return;
	const std::optional<Landing> to = std::exchange(m_Landing, {});
	if (!to)
		return;
	if (isParameter)
		AskForParameter(to->On, parameter);
	else if (to->On)
		GiveClip(to->On, clip);
	else
		AddStateOf(clip, to->At + to->Size / 2.0f);
}

} // namespace Engine::Editor::Ui
