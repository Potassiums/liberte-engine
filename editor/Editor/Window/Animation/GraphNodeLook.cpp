// A node on the canvas of the Animation Graph, with the fields in it and what it does just now. All of this is drawn as
// large as the canvas is zoomed; the side shows the same rows.
#include "Editor/Window/Animation/GraphPanel.h"
#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr ImU32 s_Quiet = IM_COL32(255, 255, 255, 160);

// The line or the plane that the poses of a blend lie on.
struct BlendBox
{
	ImVec2 Low{}, High{}; // Of what can be reached, on the screen.
	bool IsPlane = false;
	vec2 Least{0.0f}, Most{1.0f};

	ImVec2 ToScreen(vec2 at) const
	{
		const vec2 share = glm::clamp((at - Least) / (Most - Least), vec2(0), vec2(1));
		return {Low.x + (High.x - Low.x) * share.x, IsPlane ? High.y - (High.y - Low.y) * share.y : High.y};
	}
	vec2 ToValue(ImVec2 at) const // As a number one would write: to a hundredth of what is seen.
	{
		const auto along = [](float from, float to, float point)
		{ return std::clamp((point - from) / std::max(to - from, 1.0f), 0.0f, 1.0f); };
		const auto rounded = [](float value, float range)
		{
			float step = std::pow(10.0f, std::floor(std::log10(std::max(range, 1e-3f)))) / 100;
			if (range / step > 500)
				step *= 5;
			return std::round(value / step) * step;
		};
		const vec2 range = Most - Least;
		return {rounded(Least.x + range.x * along(Low.x, High.x, at.x), range.x),
			IsPlane ? rounded(Least.y + range.y * (1 - along(Low.y, High.y, at.y)), range.y) : 0};
	}
};

std::pair<vec2, vec2> RangeOf(const std::vector<vec2>& points)
{
	vec2 least(0), most(1);
	if (!points.empty())
	{
		least = most = points[0];
		for (const vec2 point : points)
		{
			least = glm::min(least, point);
			most = glm::max(most, point);
		}
	}
	for (int axis = 0; axis < 2; axis++)
		if (most[axis] - least[axis] < 1e-4f)
		{
			least[axis]--;
			most[axis]++;
		}
	return {least, most};
}

std::string SecondsText(float seconds, const char* unit = "")
{
	return std::format("{:.2f}{}", seconds, unit);
}

} // namespace

// --- what is known of it ---

std::string GraphPanel::NameOf(const GraphNode& node) const
{
	return node.Kind == GraphNodeKind::Clip && node.Label.empty() && node.Clip ? m_Desk.NameOfClip(node.Clip)
																			   : TitleOf(node);
}

const GraphNode* GraphPanel::Into(const GraphNode& node, std::string_view input) const
{
	const GraphWire* wire = m_Desk.Graph.WireInto(node.Id, input);
	return wire ? m_Desk.Graph.Find(wire->From) : nullptr;
}

std::string GraphPanel::NameOfPose(const GraphNode& node, std::string_view input) const
{
	const GraphNode* from = Into(node, input);
	return from ? NameOf(*from) : "Nothing";
}

float GraphPanel::WeightOf(uint32_t node) const
{
	const GraphNodePlay* live = m_Desk.Live().Find(node);
	return live ? std::clamp(live->Weight, 0.0f, 1.0f) : 0.0f;
}

float GraphPanel::ShareOf(const GraphNode& node, const std::vector<GraphSocket>& inputs, size_t index) const
{
	const GraphNodePlay* live = m_Desk.Live().Find(node.Id);
	if (!live || live->Weight <= 0 || index >= inputs.size() || !Into(node, inputs[index].Name))
		return 0;
	const auto pose =
		static_cast<size_t>(std::count_if(inputs.begin(), inputs.begin() + static_cast<std::ptrdiff_t>(index),
			[](const GraphSocket& input) { return input.Sort == GraphSort::Pose; }));
	return live->Shares.empty() ? 1 : pose < live->Shares.size() ? std::clamp(live->Shares[pose], 0.0f, 1.0f) : 0;
}

float GraphPanel::Now(const GraphNode& node, std::string_view input) const
{
	const GraphNode* from = Into(node, input);
	if (!from)
		return NumberOf(node, input);
	if (from->Kind == GraphNodeKind::Parameter)
		if (const GraphParameter* parameter = m_Desk.Graph.FindParameter(from->Parameter))
			return m_Desk.ValueOf(*parameter);
	const Result<float> value = from->Kind == GraphNodeKind::Expression ? m_Desk.Work(from->Code) : Result<float>(0.0f);
	return value ? *value : 0;
}

vec3 GraphPanel::Vec3Now(const GraphNode& node, std::string_view input) const
{
	const GraphNode* from = Into(node, input);
	const GraphParameter* parameter = from ? m_Desk.Graph.FindParameter(from->Parameter) : nullptr;
	return !from ? Vec3Of(node, input) : parameter ? m_Desk.Vec3Of(*parameter) : vec3(0);
}

quat GraphPanel::QuatNow(const GraphNode& node, std::string_view input) const
{
	const GraphNode* from = Into(node, input);
	const GraphParameter* parameter = from ? m_Desk.Graph.FindParameter(from->Parameter) : nullptr;
	return !from ? QuatOf(node, input) : parameter ? m_Desk.QuatOf(*parameter) : quat(1, 0, 0, 0);
}

bool GraphPanel::CanAim(const GraphNode& node, std::string_view input) const
{
	const GraphNode* from = Into(node, input);
	return from ? from->Kind == GraphNodeKind::Parameter && m_Desk.Graph.FindParameter(from->Parameter)
				: m_Workspace.IsEditing();
}

void GraphPanel::Aim(GraphNode& node, std::string_view input, float value, bool isDone)
{
	if (const GraphNode* from = Into(node, input))
	{
		if (const GraphParameter* parameter = m_Desk.Graph.FindParameter(from->Parameter))
			m_Desk.SetValue(*parameter, value);
		return;
	}
	node.Values.Set(std::string(input), value);
	Note(node, input, {.IsChanged = true, .IsDone = isDone});
}

void GraphPanel::Note(const GraphNode& node, std::string_view what, const Edit& edit)
{
	if (!edit)
		return;
	m_Changed = std::format("Change {}: {}", NameOf(node), what);
	m_IsChangeDone |= edit.IsDone || edit.IsTakenBack;
}

// --- a node ---

void GraphPanel::DrawNode(size_t index)
{
	const Drawn& drawn = m_Drawn[index];
	GraphNode& node = *m_Desk.Graph.Find(drawn.Id);
	const float unit = m_Paper.Unit;
	const auto whole = [](ImVec2 at) { return ImVec2(std::floor(at.x + 0.5f), std::floor(at.y + 0.5f)); };
	const ImVec2 low = whole(m_Paper.ToScreen(node.Position.x, node.Position.y)),
				 high = whole(
					 m_Paper.ToScreen(node.Position.x + drawn.Shape.Size.x, node.Position.y + drawn.Shape.Size.y));
	if (high.x + 8 * unit < m_Paper.Low.x || low.x - 8 * unit > m_Paper.High.x || high.y < m_Paper.Low.y ||
		low.y > m_Paper.High.y)
		return;
	ImDrawList* list = ImGui::GetWindowDrawList();
	ImGui::PushID(static_cast<int>(node.Id));
	DrawNodePlate(list, low, high, s_GraphTitleHeight * unit, unit, s_GraphPlate, node.IsFolded);
	DrawTitle(node, low, high);
	for (const GraphRow& row : drawn.Shape.Rows)
	{
		RowPlace place{.Left = low.x + s_NodePadding * unit,
			.Width = high.x - low.x - 2 * s_NodePadding * unit,
			.Top = low.y + row.Y * unit,
			.Height = row.Height * unit,
			.FieldTop = 0};
		place.FieldTop = std::floor(place.Top + (place.Height - FieldHeight()) / 2);
		DrawRow(node, drawn, row, place);
	}
	const bool isPicked = View().IsPicked(node.Id);
	const ImU32 edge = !isPicked                  ? IM_COL32(8, 8, 9, 200)
					   : View().Active == node.Id ? s_Colors.Bright
												  : s_Colors.AccentHot;
	list->AddRect(low, high, edge, s_NodeRounding * unit, isPicked ? std::max(1.5f, 1.8f * unit) : 1.0f);
	DrawSockets(node, drawn, low, high);
	ImGui::PopID();
}

void GraphPanel::DrawTitle(GraphNode& node, ImVec2 low, ImVec2 high)
{
	const std::string name = NameOf(node);
	const std::string& kind = InfoOf(node.Kind).Title;
	const float unit = m_Paper.Unit, title = s_GraphTitleHeight * unit;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImGuiID id = ImGui::GetID("node");
	ImGui::ItemAdd(ImRect(low, {high.x, low.y + title}), id, nullptr, ImGuiItemFlags_NoNav);
	NameItem(id, ("node " + name).c_str());
	float right = high.x - 8 * unit;
	const auto button = [&](const char* own, float left, Icon icon, float size)
	{
		const ImVec2 from{left, low.y + 3 * unit}, to{from.x + 20 * unit, from.y + 20 * unit};
		ImGui::SetCursorScreenPos(from);
		const bool isPressed = ImGui::InvisibleButton(own, {20 * unit, 20 * unit});
		NameItem(ImGui::GetItemID(), std::format("{} {}", own, name).c_str());
		DrawIconIn(list, icon, from, to, size * unit, ImGui::IsItemHovered() ? s_Colors.Bright : s_Quiet);
		return isPressed;
	};
	ImGui::BeginDisabled(!m_Workspace.IsEditing());
	if (button("fold", low.x + 3 * unit, node.IsFolded ? Icon::Right : Icon::Down, 11))
	{
		node.IsFolded = !node.IsFolded;
		m_Changed = node.IsFolded ? "Fold node" : "Unfold node";
		m_IsChangeDone = true;
	}
	ImGui::EndDisabled();
	if (node.Kind == GraphNodeKind::StateMachine)
	{
		right = high.x - 26 * unit;
		if (button("open", right, Icon::States, 14))
			m_Desk.OpenPart(node.Id);
		Hint("Open its states", "Double-click");
	}
	if (const std::string* problem = m_Desk.ProblemOf(node.Id); problem && node.Kind != GraphNodeKind::Expression)
	{
		const ImVec2 from{right - 18 * unit, low.y}, to{right, low.y + title};
		ImGui::SetCursorScreenPos(from);
		ImGui::InvisibleButton("problem", {to.x - from.x, to.y - from.y});
		Hint(Sentence(*problem));
		DrawIconIn(list, Icon::Warning, from, to, 14 * unit, s_Colors.Warning);
		right = from.x - 2 * unit;
	}
	const float left = low.x + 24 * unit;
	PushFace(Face::Strong);
	const float width = TextWidth(name);
	const bool isCut = TextIn(list, {left, low.y}, {right, low.y + title}, name, s_Colors.Bright);
	PopFace();
	if (isCut)
	{
		ImGui::ItemAdd(ImRect({left, low.y}, {right, low.y + title}), 0);
		Hint(name);
	}
	else if (name != kind && left + width + 7 * unit + TextWidth(kind) < right)
		TextIn(list, {left + width + 7 * unit, low.y}, {right, low.y + title}, kind, s_Colors.Dim);
}

void GraphPanel::DrawRow(GraphNode& node, const Drawn& drawn, const GraphRow& row, const RowPlace& place)
{
	const std::string name = NameOf(node);
	ImGui::PushID(static_cast<int>(row.Is) * 100 + static_cast<int>(row.Index));
	switch (row.Is)
	{
	case GraphRow::What::Clip:
		DrawClipField(node, name, place);
		break;
	case GraphRow::What::Joint:
		DrawJointField(node, name, place);
		break;
	case GraphRow::What::Time:
		DrawTime(node, place);
		break;
	case GraphRow::What::Track:
	case GraphRow::What::Plane:
		DrawBlend(node, place);
		break;
	case GraphRow::What::Input:
		DrawInput(node, drawn.Inputs, row.Index, name, place);
		break;
	case GraphRow::What::More:
		DrawMore(node, place);
		break;
	case GraphRow::What::Choice:
		DrawChoice(node, row.Index, name, place);
		break;
	case GraphRow::What::State:
		DrawState(node, place);
		break;
	case GraphRow::What::Name:
		DrawParameter(node, name + " now", place);
		break;
	case GraphRow::What::Code:
		DrawCode(node, name, place);
		break;
	case GraphRow::What::Result:
		DrawResult(node, place);
		break;
	}
	ImGui::PopID();
}

void GraphPanel::DrawSockets(const GraphNode& node, const Drawn& drawn, ImVec2 low, ImVec2 high)
{
	const float unit = m_Paper.Unit;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const auto draw = [&](ImVec2 at, GraphSort sort, float opacity, bool isHot)
	{
		DrawSocket(list, at, std::max(2.5f, (sort == GraphSort::Pose ? 5.5f : 4.5f) * unit), unit,
			Mixed(s_NodeBody, ColorOf(sort), opacity), isHot);
	};
	if (node.IsFolded)
	{
		const float y = low.y + GraphShape::YOfOutput() * unit;
		for (const Wire& wire : m_Wires)
			if (wire.To.Node == node.Id || wire.From.Node == node.Id)
				draw({wire.To.Node == node.Id ? low.x : high.x, y}, SortOfEnd(wire.From), 1, false);
		return;
	}
	const NodeEnd over = ImGui::GetIO().MousePos.x < -1e6f ? NodeEnd() : EndAt(ImGui::GetIO().MousePos);
	const std::string name = NameOf(node);
	const auto one = [&](const NodeEnd& end, const std::string& called)
	{
		// While a wire is drawn those it can't go to are faint.
		const bool isOther = end.IsOutput != m_Loose.IsOutput,
				   takes = m_Act != Act::Wire || end == m_Loose ||
						   (isOther && (end.IsOutput ? CanJoin(end, m_Loose) : CanJoin(m_Loose, end))),
				   isMore = !end.IsOutput && *end.Socket >= drawn.Inputs.size();
		const ImVec2 at = PlaceOf(end);
		draw(at, SortOfEnd(end),
			!takes   ? 0.22f
			: isMore ? 0.45f
					 : 1.0f,
			m_Act == Act::Wire ? takes && over == end : m_Over == end);
		NamePlace(at, called.c_str());
	};
	if (drawn.Gives)
		one({node.Id, 0, true}, "out " + name);
	for (const GraphRow& row : drawn.Shape.Rows)
		if (row.Is == GraphRow::What::More)
			one({node.Id, drawn.Inputs.size(), false}, std::format("in {}.New", name));
		else if (row.Is == GraphRow::What::Input && drawn.Inputs[row.Index].HasPin)
			one({node.Id, row.Index, false}, std::format("in {}.{}", name, drawn.Inputs[row.Index].Name));
}

// --- its rows ---

void GraphPanel::DrawClipField(const GraphNode& node, const std::string& name, const RowPlace& place)
{
	const bool isMissing = node.Clip && !m_Workspace.Edited.Assets().Find(node.Clip);
	ImGui::SetCursorScreenPos({place.Left, place.FieldTop});
	ImGui::BeginDisabled(!m_Workspace.IsEditing());
	if (ListField("clip", node.Clip ? m_Desk.NameOfClip(node.Clip) : "Choose a clip",
			{.Look = Icon::Animation, .IconColor = isMissing ? s_Colors.Bad : 0, .IsFaint = !node.Clip}, place.Width))
	{
		m_MenuNode = node.Id;
		Open(Menu::Clips, {place.Left, place.FieldTop + FieldHeight() + 2});
	}
	NameItem(ImGui::GetItemID(), (name + ".Clip").c_str());
	ImGui::EndDisabled();
}

void GraphPanel::DrawJointField(const GraphNode& node, const std::string& name, const RowPlace& place)
{
	const GraphNodeInfo& info = InfoOf(node.Kind);
	const Skeleton* bones = m_Characters.Bones().get();
	const bool isMissing = !node.Joint.empty() && bones && bones->Find(node.Joint) < 0;
	ImGui::SetCursorScreenPos({place.Left, place.FieldTop});
	ImGui::BeginDisabled(!m_Workspace.IsEditing());
	if (ListField("joint", node.Joint.empty() ? "Choose one" : node.Joint,
			{.Look = isMissing ? Icon::Warning : Icon::None,
				.IconColor = isMissing ? s_Colors.Bad : 0,
				.Title = info.JointTitle,
				.IsFaint = node.Joint.empty()},
			place.Width))
	{
		m_MenuNode = node.Id;
		Open(Menu::Joints, {place.Left, place.FieldTop + FieldHeight() + 2});
	}
	NameItem(ImGui::GetItemID(), (name + ".Joint").c_str());
	Hint(isMissing ? "The character that is shown has no joint of this name" : info.JointNote);
	ImGui::EndDisabled();
}

void GraphPanel::DrawTime(const GraphNode& node, const RowPlace& place)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 low{place.Left, place.Top}, high{place.Left + place.Width, place.Top + place.Height};
	const std::shared_ptr<const Animation> clip = m_Desk.ClipOf(node.Clip);
	if (!clip)
	{
		TextIn(list, low, high, node.Clip ? "It cannot be read" : "Nothing is played", s_Colors.Faint);
		return;
	}
	const GraphNodePlay* live = m_Desk.Live().Find(node.Id);
	const float at = live ? std::clamp(live->Phase, 0.0f, 1.0f) : 0, number = Pixels(34), left = low.x + number,
				right = high.x - number, height = std::max(2.0f, Pixels(3)),
				y = std::floor((low.y + high.y - height) / 2);
	const bool isSeen = WeightOf(node.Id) > 0;
	TextIn(list, low, high, SecondsText(at * clip->Seconds), isSeen ? s_Colors.Text : s_Colors.Faint);
	TextIn(list, low, high, SecondsText(clip->Seconds), s_Colors.Dim, 1);
	list->AddRectFilled({left, y}, {right, y + height}, s_Colors.Well, height / 2);
	if (at > 0)
		list->AddRectFilled(
			{left, y}, {left + (right - left) * at, y + height}, isSeen ? s_Colors.Accent : s_Colors.Edge, height / 2);
}

void GraphPanel::DrawState(const GraphNode& node, const RowPlace& place)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 low{place.Left, place.Top}, high{place.Left + place.Width, place.Top + place.Height};
	const GraphMachinePlay* live = m_Desk.Live().FindMachine(node.Id);
	const GraphStay* stay = live && !live->Stays.empty() ? &live->Stays.back() : nullptr;
	const GraphState* state = stay ? m_Desk.Graph.FindState(stay->State) : nullptr;
	const bool isAny =
		std::ranges::find(m_Desk.Graph.States, node.Id, &GraphState::Machine) != m_Desk.Graph.States.end();
	const std::string time = state ? std::format("{:.1f} s", stay->Seconds) : "";
	TextIn(list, low, {high.x - TextWidth(time) - Pixels(6), high.y},
		state    ? state->Name
		: !isAny ? "No states yet"
				 : "Not playing now",
		state && WeightOf(node.Id) > 0 ? s_Colors.AccentText : s_Colors.Dim);
	TextIn(list, low, high, time, s_Colors.Dim, 1);
}

void GraphPanel::DrawInput(GraphNode& node, const std::vector<GraphSocket>& inputs, size_t index,
	const std::string& name, const RowPlace& place)
{
	const GraphSocket& input = inputs[index];
	ImDrawList* list = ImGui::GetWindowDrawList();
	if (input.Sort == GraphSort::Pose)
	{
		DrawPose(node, inputs, index, name, place);
		return;
	}
	const ImVec2 low{place.Left, place.FieldTop}, high{place.Left + place.Width, place.FieldTop + FieldHeight()};
	NumberLook look{.Step = input.Step, .Unit = input.Unit};
	if (IsThreeNumbers(input.Sort))
	{
		const bool isTurn = input.Sort == GraphSort::Quat;
		const float line = place.Height / 2;
		const bool isTold = Into(node, input.Name) != nullptr;
		if (isTold)
		{
			const vec3 value = isTurn ? ToEulerDegrees(QuatNow(node, input.Name)) : Vec3Now(node, input.Name);
			std::string text;
			for (int i = 0; i < 3; i++)
				text += (i > 0 ? ", " : "") +
						NumberText(std::round(double(value[i]) * 100) / 100 + 0.0, {.Step = input.Step});
			const float room = TextWidth(text);
			TextIn(list, low, {high.x - room - Pixels(6), high.y}, input.Title, s_Colors.Text);
			TextIn(list, {high.x - room, low.y}, high, text, s_Colors.Dim);
			return;
		}
		TextIn(list, {low.x, place.Top}, {high.x, place.Top + line}, input.Title, s_Colors.Text);
		ImGui::BeginDisabled(!m_Workspace.IsEditing());
		ImGui::SetCursorScreenPos({low.x, std::floor(place.Top + line + (line - FieldHeight()) / 2)});
		const std::string id = std::format("{}.{}", name, input.Name);
		vec3 value = Vec3Of(node, input.Name);
		quat turn = QuatOf(node, input.Name);
		const Edit edit = isTurn ? QuatField(id, turn, place.Width) : Vec3Field(id, value, place.Width);
		if (edit.IsChanged || edit.IsTakenBack)
			node.Values.Set(input.Name, isTurn ? ToJson(turn) : ToJson(value));
		Note(node, input.Title, edit);
		ImGui::EndDisabled();
		return;
	}
	if (Into(node, input.Name)) // What comes in by a wire is only told.
	{
		const float now = Now(node, input.Name);
		look.Unit = "";
		const std::string text = input.Sort == GraphSort::Switch
									 ? (now > 0.5f ? "On" : "Off")
									 : NumberText(std::round(double(now) * 100) / 100, look);
		const float room = TextWidth(text);
		TextIn(list, low, {high.x - room - Pixels(6), high.y}, input.Title, s_Colors.Text);
		TextIn(list, {high.x - room, low.y}, high, text, s_Colors.Dim);
		return;
	}
	const std::string id = std::format("##{}.{}", name, input.Name);
	ImGui::BeginDisabled(!m_Workspace.IsEditing());
	if (input.Sort == GraphSort::Switch)
	{
		bool isOn = NumberOf(node, input.Name) > 0.5f;
		ImGui::SetCursorScreenPos(low);
		if (CheckBox(id.c_str(), isOn))
		{
			node.Values.Set(input.Name, isOn);
			Note(node, input.Title, {.IsChanged = true, .IsDone = true});
		}
		Hint(input.Note);
		TextIn(list, {low.x + Pixels(25), low.y}, high, input.Title, s_Colors.Text);
		ImGui::EndDisabled();
		return;
	}
	const float half = std::floor(place.Width * 0.48f);
	double value = double(NumberOf(node, input.Name));
	if (input.HasLimits())
	{
		look.Low = input.Min;
		look.High = input.Max;
	}
	look.HasBar = input.HasLimits() && input.Max - input.Min <= 1; // A share.
	TextIn(list, low, {high.x - half - Pixels(4), high.y}, input.Title, s_Colors.Text);
	ImGui::SetCursorScreenPos({high.x - half, low.y});
	const Edit edit = NumberField(id.c_str(), value, look, half);
	if (edit.IsChanged || edit.IsTakenBack)
		node.Values.Set(input.Name, float(value));
	Note(node, input.Title, edit);
	Hint(input.Note);
	ImGui::EndDisabled();
}

void GraphPanel::DrawPose(GraphNode& node, const std::vector<GraphSocket>& inputs, size_t index,
	const std::string& name, const RowPlace& place)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const GraphSocket& input = inputs[index];
	const bool isThere = Into(node, input.Name) != nullptr, isNumbered = index < CountPoses(node);
	const float bottom = place.Top + place.Height;
	float right = place.Left + place.Width;
	const float share =
		node.Kind == GraphNodeKind::Output && isThere ? WeightOf(node.Id) : ShareOf(node, inputs, index);
	if (index < node.Points.size() && InfoOf(node.Kind).HasPoints)
	{
		const bool isPlane = node.Kind == GraphNodeKind::Blend2D;
		const float each = Pixels(isPlane ? 46.0f : 54.0f);
		ImGui::BeginDisabled(!m_Workspace.IsEditing());
		for (int axis = isPlane ? 1 : 0; axis >= 0; axis--)
		{
			right -= each;
			double value = double(node.Points[index][axis]);
			ImGui::SetCursorScreenPos({right, place.FieldTop});
			const std::string id = std::format("##{}.{}{}", name, input.Name,
				!isPlane    ? " at"
				: axis == 0 ? " x"
							: " y");
			const Edit edit = NumberField(id.c_str(), value, {.Step = 0.01, .HasBar = false}, each - Pixels(2));
			if (edit.IsChanged || edit.IsTakenBack)
				node.Points[index][axis] = float(value);
			Note(node, "where " + input.Title + " lies", edit);
			Hint(!isPlane    ? "Where on the line it is played alone"
				 : axis == 0 ? "Where on the plane it is played alone: to the right"
							 : "Where on the plane it is played alone: upwards");
		}
		ImGui::EndDisabled();
		right -= Pixels(6);
	}
	if (isThere)
	{
		TextIn(list, {right - Pixels(40), place.Top}, {right, bottom}, PercentText(share),
			share > 0.001f ? s_Colors.Text : s_Colors.Faint, 1);
		right -= Pixels(42);
	}
	else if (!isNumbered)
	{
		TextIn(list, {place.Left, place.Top}, {right, bottom}, "Nothing", s_Colors.Faint, 1);
		right -= TextWidth("Nothing") + Pixels(6);
	}
	TextIn(list, {place.Left, place.Top}, {right, bottom}, isNumbered ? NameOfPose(node, input.Name) : input.Title,
		isNumbered && !isThere                    ? s_Colors.Faint
		: isNumbered && isThere && share > 0.001f ? s_Colors.Bright
												  : s_Colors.Text);
}

void GraphPanel::DrawMore(GraphNode& node, const RowPlace& place)
{
	ImGui::BeginDisabled(!m_Workspace.IsEditing());
	ImGui::SetCursorScreenPos({place.Left, place.Top});
	if (ImGui::InvisibleButton("more", {place.Width, place.Height}) && m_Desk.AddInput(node.Id))
		Note(node, "one more input", {.IsChanged = true, .IsDone = true});
	NameItem(ImGui::GetItemID(), std::format("{}.New", NameOf(node)).c_str());
	const bool isHovered = ImGui::IsItemHovered();
	Hint("One more pose: click, or let a wire go here");
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float glyph = Pixels(10);
	DrawIcon(list, Icon::Plus, {place.Left, std::floor(place.Top + (place.Height - glyph) / 2)}, glyph,
		isHovered ? s_Colors.Bright : s_Colors.Faint);
	TextIn(list, {place.Left + Pixels(16), place.Top}, {place.Left + place.Width, place.Top + place.Height},
		"New input", isHovered ? s_Colors.Bright : s_Colors.Dim);
	ImGui::EndDisabled();
}

void GraphPanel::DrawChoice(const GraphNode& node, size_t index, const std::string& name, const RowPlace& place)
{
	const GraphChoice& choice = InfoOf(node.Kind).Choices[index];
	const auto chosen = std::ranges::find(choice.Names, ChosenOf(node, index)) - choice.Names.begin();
	ImGui::SetCursorScreenPos({place.Left, place.FieldTop});
	ImGui::BeginDisabled(!m_Workspace.IsEditing());
	if (ListField("choice", choice.Titles[static_cast<size_t>(chosen)], {.Title = choice.Title}, place.Width))
	{
		m_MenuNode = node.Id;
		m_MenuChoice = index;
		Open(Menu::Choices, {place.Left, place.FieldTop + FieldHeight() + 2});
	}
	NameItem(ImGui::GetItemID(), std::format("{}.{}", name, choice.Name).c_str());
	Hint(choice.Note);
	ImGui::EndDisabled();
}

void GraphPanel::DrawParameter(const GraphNode& node, const std::string& name, const RowPlace& place)
{
	const GraphParameter* parameter = m_Desk.Graph.FindParameter(node.Parameter);
	ImGui::SetCursorScreenPos({place.Left, place.FieldTop});
	if (parameter)
		DrawValueNow(m_Desk, *parameter, name, place.Width);
	else
		TextIn(ImGui::GetWindowDrawList(), {place.Left, place.Top},
			{place.Left + place.Width, place.Top + place.Height}, "There is no such parameter", s_Colors.Bad);
}

void GraphPanel::DrawCode(GraphNode& node, const std::string& name, const RowPlace& place)
{
	const Result<float> now = m_Desk.Work(node.Code);
	ImGui::SetCursorScreenPos({place.Left, place.FieldTop});
	ImGui::BeginDisabled(!m_Workspace.IsEditing());
	const Edit edit = m_Formula.Draw(name + ".Formula", node.Code, m_Desk.Graph,
		{.Wrong = now || node.Code.empty() ? nullptr : &now.GetError().Message}, place.Width);
	Note(node, "Formula", edit);
	ImGui::EndDisabled();
}

void GraphPanel::DrawResult(const GraphNode& node, const RowPlace& place)
{
	const ImVec2 low{place.Left, place.Top}, high{place.Left + place.Width, place.Top + place.Height};
	const Result<float> now = m_Desk.Work(node.Code);
	const bool isSwitch = SortOf(m_Desk.Graph, node) == GraphSort::Switch;
	const std::string text = node.Code.empty() ? "Write a formula"
							 : !now            ? now.GetError().Message
							 : isSwitch        ? (*now > 0.5f ? "= On" : "= Off")
										: "= " + NumberText(std::round(double(*now) * 100) / 100, {.Step = 0.01});
	if (TextIn(ImGui::GetWindowDrawList(), low, high, text, !now && !node.Code.empty() ? s_Colors.Bad : s_Colors.Dim))
	{
		ImGui::SetCursorScreenPos(low);
		ImGui::InvisibleButton("result", {place.Width, place.Height});
		Hint(text);
	}
}

// --- blends ---

void GraphPanel::DrawBlend(GraphNode& node, const RowPlace& place)
{
	const bool isPlane = node.Kind == GraphNodeKind::Blend2D;
	const std::string name = NameOf(node);
	const ImVec2 low{place.Left, place.Top + (isPlane ? Pixels(3) : 0)},
		size{place.Width, place.Height - (isPlane ? Pixels(6) : 0)}, mouse = ImGui::GetIO().MousePos;
	ImGui::SetCursorScreenPos(low);
	ImGui::InvisibleButton("blend", size);
	NameItem(ImGui::GetItemID(), ("blend " + name).c_str());
	const bool isHeld = ImGui::IsItemActive(), isHovered = ImGui::IsItemHovered(), begins = ImGui::IsItemActivated(),
			   ends = ImGui::IsItemDeactivated();
	const float pad = Pixels(isPlane ? 11.0f : 7.0f), line = std::floor(low.y + size.y * 0.62f);
	BlendBox box{.Low = {low.x + pad, isPlane ? low.y + pad : line},
		.High = {low.x + size.x - pad, isPlane ? low.y + size.y - pad : line},
		.IsPlane = isPlane};
	if (begins || !(isHeld || ends))
		std::tie(box.Least, box.Most) = RangeOf(node.Points);
	else
	{
		box.Least = m_Dragged.Least;
		box.Most = m_Dragged.Most;
	}
	const std::vector<std::string_view> inputs =
		isPlane ? std::vector<std::string_view>{"X", "Y"} : std::vector<std::string_view>{"Position"};
	vec2 now(0);
	for (size_t i = 0; i < inputs.size(); i++)
		now[static_cast<int>(i)] = Now(node, inputs[i]);

	std::optional<size_t>
		under; // The point that the mouse is on. The mark is above the line, so it can be reached too.
	if (isHovered && (isPlane || mouse.y > line - Pixels(6)))
		for (size_t i = 0; i < node.Points.size(); i++)
			if (const ImVec2 at = box.ToScreen(node.Points[i]);
				isPlane ? DistanceOf(mouse, at) < Pixels(7) : std::abs(mouse.x - at.x) < Pixels(6))
				under = i;
	if (begins)
		m_Dragged = {.Point = under,
			.IsLost = under && !m_Workspace.IsEditing(),
			.Before = under ? node.Points[*under] : now,
			.Least = box.Least,
			.Most = box.Most};
	if ((isHeld || ends) && !m_Dragged.IsLost)
	{
		const bool isTakenBack = ImGui::IsKeyPressed(ImGuiKey_Escape, false),
				   isMoved =
					   ImGui::GetMouseDragDelta(0, Pixels(2)).x != 0 || ImGui::GetMouseDragDelta(0, Pixels(2)).y != 0;
		const vec2 to = isTakenBack ? m_Dragged.Before : box.ToValue(mouse);
		m_Dragged.IsLost = isTakenBack; // The rest of the drag is nothing any more.
		if (m_Dragged.Point && *m_Dragged.Point < node.Points.size())
		{
			vec2& point = node.Points[*m_Dragged.Point];
			if (isTakenBack || (isHeld && isMoved))
				point = isPlane ? to : vec2(to.x, point.y);
			if (isTakenBack || isMoved || ends)
				Note(node, std::format("where {} lies", *m_Dragged.Point + 1),
					{.IsChanged = isHeld, .IsDone = ends || isTakenBack});
		}
		else if (!m_Dragged.Point)
			for (size_t i = 0; i < inputs.size(); i++)
				if (CanAim(node, inputs[i]))
					Aim(node, inputs[i], ends && !isTakenBack ? now[static_cast<int>(i)] : to[static_cast<int>(i)],
						ends || isTakenBack);
	}
	if (isHovered && !isHeld)
	{
		if (under)
			ImGui::SetTooltip("%s at %s\nDrag it to another place",
				NameOfPose(node, std::to_string(*under + 1)).c_str(),
				isPlane ? std::format("{:.4g}, {:.4g}", node.Points[*under].x, node.Points[*under].y).c_str()
						: std::format("{:.4g}", node.Points[*under].x).c_str());
		else
			Hint(CanAim(node, inputs[0]) ? "Where it is: drag it" : "Where it is: a formula says so");
	}

	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 mark = box.ToScreen(now);
	if (isPlane)
	{
		const ImVec2 high{low.x + size.x, low.y + size.y}, zero = box.ToScreen(vec2(0));
		list->AddRectFilled(low, high, s_Colors.Well, Pixels(3));
		if (box.Least.x <= 0 && box.Most.x >= 0)
			list->AddRectFilled({std::floor(zero.x), low.y + 1}, {std::floor(zero.x) + 1, high.y - 1}, s_Colors.Edge);
		if (box.Least.y <= 0 && box.Most.y >= 0)
			list->AddRectFilled({low.x + 1, std::floor(zero.y)}, {high.x - 1, std::floor(zero.y) + 1}, s_Colors.Edge);
		list->AddRect(low, high, s_Colors.Edge, Pixels(3));
	}
	else
		list->AddRectFilled({box.Low.x, line - 1}, {box.High.x, line + 1}, s_Colors.EdgeHot, 1);
	const std::vector<GraphSocket> sockets = InputsOf(node);
	const std::optional<size_t> lit = isHeld ? m_Dragged.Point : under;
	for (size_t i = 0; i < node.Points.size(); i++)
	{
		const ImVec2 at = box.ToScreen(node.Points[i]);
		const float share = ShareOf(node, sockets, i);
		if (isPlane && share > 0.001f)
			list->AddLine(mark, at, Fade(s_Colors.Bright, 0.12f + 0.4f * share), Pixels(1));
		list->AddCircleFilled(at, Pixels(lit == i ? 5.5f : 4.5f), s_NodeBody);
		list->AddCircleFilled(at, Pixels(lit == i ? 4.5f : 3.5f),
			lit == i ? s_Colors.Bright : Mixed(s_Colors.EdgeHot, s_Colors.Bright, std::sqrt(share)));
		NamePlace(at, std::format("point {}.{}", name, i + 1).c_str());
	}
	const ImU32 ink = isHeld                ? (m_Dragged.Point ? s_Colors.AccentHot : s_Colors.Bright)
					  : isHovered && !under ? s_Colors.Bright
											: s_Colors.AccentHot;
	if (isPlane)
	{
		list->AddCircleFilled(mark, Pixels(4), ink);
		list->AddCircle(mark, Pixels(6.5f), Fade(s_Colors.AccentHot, 0.7f), 0, Pixels(1.2f));
		return;
	}
	list->AddLine({mark.x, line - Pixels(8)}, {mark.x, line + Pixels(6)}, ink, std::max(1.0f, Pixels(1.5f)));
	list->AddTriangleFilled({mark.x - Pixels(5), line - Pixels(14)}, {mark.x + Pixels(5), line - Pixels(14)},
		{mark.x, line - Pixels(7)}, ink);
}

} // namespace Engine::Editor::Ui
