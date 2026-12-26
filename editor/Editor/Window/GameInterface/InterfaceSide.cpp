// The numbers beside the canvas of the Interface page: where what is selected lies, what it holds on to, and how it is
// put in line with others. How it looks is in the Details.
#include "Editor/Window/GameInterface/InterfacePanel.h"

#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_Gap = 6, s_Row = 28;

struct AlignButton
{
	const char* To; // As Interface.Align knows it.
	Icon Look;
	const char* Note;
};
constexpr AlignButton s_Aligns[] = {
	{"Left", Icon::AlignLeft, "Left edges in line"},
	{"MiddleX", Icon::AlignMiddleX, "Middles in line, one above the other"},
	{"Right", Icon::AlignRight, "Right edges in line"},
	{"Top", Icon::AlignTop, "Upper edges in line"},
	{"MiddleY", Icon::AlignMiddleY, "Middles in line, side by side"},
	{"Bottom", Icon::AlignBottom, "Lower edges in line"},
	{"SpreadX", Icon::SpreadX, "The same room between them, side by side"},
	{"SpreadY", Icon::SpreadY, "The same room between them, one above the other"},
};

} // namespace

void InterfacePanel::DrawSide(ImVec2 size)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Panel);
	const bool isSeen = ImGui::BeginChild("numbers", size, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::PopStyleColor();
	if (isSeen)
	{
		const ImVec2 at = ImGui::GetWindowPos();
		ImGui::GetWindowDrawList()->AddRectFilled(at, {at.x + 1, at.y + size.y}, s_Colors.Line);
		const float width = ImGui::GetContentRegionAvail().x - Pixels(20);
		ImGui::SetCursorScreenPos({at.x + Pixels(10), ImGui::GetCursorScreenPos().y + Pixels(6)});
		ImGui::BeginGroup();
		const Entity active = EntityOf(m_View.Active);
		if (!PickedBoxes().empty())
			DrawBoxSide(width);
		else if (active != Entity::None && Scene().Has<Screen>(active))
			DrawScreenSide(width);
		else
			DrawKeysSide(width);
		ImGui::Dummy({0, 0});
		ImGui::EndGroup();
	}
	ImGui::EndChild();
}

void InterfacePanel::DrawKeysSide(float width)
{
	DrawDetailsHead(Icon::Screen, "Nothing is selected", "", width);
	DrawWords("The Outliner has everything in its order, and the Details have the colours and the texts.", s_Colors.Dim,
		width);
	DrawHelp({{"Double-click", "into it, or its text"}, {"Ctrl+click", "what is on top"}, {"Alt+drag", "a copy"},
				 {"Shift", "straight, in shape"}, {"Alt", "how far apart"}, {"Space", "keeps its parent"},
				 {"Arrow keys", "1 unit; Shift: 10"}, {"Shift+Enter", "what it lies in"}, {"[ and ]", "back, forward"},
				 {"Right-drag", "moves the paper"}},
		width);
}

void InterfacePanel::SetScreen(EntityId id, const char* field, Json value, const Edit& edit)
{
	if (edit)
	{
		Json values = Json::MakeObject();
		values.Set(field, std::move(value));
		Do("Component.Set",
			Json::MakeObject(
				{{"Entities", Json::MakeArray({id.ToText()})}, {"Component", "Screen"}, {"Values", std::move(values)}}),
			true);
	}
	if (edit.IsDone || edit.IsTakenBack)
		m_Workspace.EndDrag();
}

void InterfacePanel::DrawScreenSide(float width)
{
	const EntityId id = IdOf(m_View.Active);
	const Screen screen = *Scene().TryGet<Screen>(Scene().Find(id)); // A copy: a command may move the component.
	DrawDetailsHead(Icon::Screen, Scene().NameOf(Scene().Find(id)), "Screen", width);
	ImGui::BeginDisabled(!CanEdit());
	const float half = std::floor((width - Pixels(s_Gap)) / 2);
	const ImVec2 at = ImGui::GetCursorScreenPos();
	for (int axis = 0; axis < 2; axis++)
	{
		double value = double(screen.Size[axis]);
		ImGui::SetCursorScreenPos({at.x + float(axis) * (half + Pixels(s_Gap)), at.y});
		const Edit edit = NumberField(axis == 0 ? "##screen width" : "##screen height", value,
			{.Low = 16, .High = 16384, .Step = 2, .HasBar = false, .IsWhole = true, .Letter = axis == 0 ? "W" : "H"},
			half);
		vec2 size = screen.Size;
		size[axis] = float(value);
		SetScreen(id, "Size", ToJson(size), edit);
	}
	float y = at.y + Pixels(s_Row) + Pixels(4);
	const auto check = [&](const char* name, const char* field, bool isOn, const char* note)
	{
		ImGui::SetCursorScreenPos({at.x, y});
		if (CheckBox(std::format("##{}", field).c_str(), isOn))
			SetScreen(id, field, isOn, {.IsChanged = true, .IsDone = true});
		Hint(note);
		TextIn(
			ImGui::GetWindowDrawList(), {at.x + Pixels(26), y}, {at.x + width, y + FieldHeight()}, name, s_Colors.Text);
		y += Pixels(s_Row);
	};
	check("Shown when the game begins", "IsShown", screen.IsShown, "Scripts can show and hide it");
	check("A menu", "IsMenu", screen.IsMenu, "While it is shown, the keys and the gamepad go from button to button");
	check("In whole steps", "HasWholeSteps", screen.HasWholeSteps,
		"For pixel art: a unit is always 1, 2, 3 or more pixels");
	ImGui::EndDisabled();
	ImGui::SetCursorScreenPos({at.x, y + Pixels(6)});
	DrawWords("Sizes in it are measured against this one. On larger and smaller screens everything grows with them.",
		s_Colors.Dim, width);
}

void InterfacePanel::DrawBoxSide(float width)
{
	const std::vector<EntityId> ids = PickedBoxes();
	const Entity entity = Scene().Find(ids.back());
	if (ids.size() == 1)
		DrawDetailsHead(IconOfEntity(Scene(), entity), Scene().NameOf(entity), KindOfEntity(Scene(), entity), width);
	else
		DrawDetailsHead(Icon::Select, std::format("{} selected", ids.size()), "", width);
	ImGui::BeginDisabled(!CanEdit());
	DrawAlign(width);
	DrawNumbers(width);
	DrawAnchors(width);
	ImGui::EndDisabled();
}

void InterfacePanel::DrawAlign(float width)
{
	const std::vector<EntityId> ids = PickedBoxes();
	const std::vector<Entity> boxes = PickedEntities();
	const bool canMove = std::ranges::none_of(boxes, [&](Entity entity) { return m_Map->RoomOf(entity).IsStack; });
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float each = std::floor(width / float(std::size(s_Aligns)));
	for (size_t i = 0; i < std::size(s_Aligns); i++)
	{
		const AlignButton& align = s_Aligns[i];
		const bool isSpread = i >= 6;
		const char* problem = !canMove                     ? "The row or the column that it lies in decides where it is"
							  : isSpread && ids.size() < 3 ? "It takes three or more to spread them"
														   : nullptr;
		ImGui::SetCursorScreenPos({at.x + float(i) * each, at.y});
		if (Button(std::format("##align {}", align.To).c_str(), align.Look,
				{.IsEnabled = !problem, .Width = each - Pixels(1)},
				problem                        ? std::format("{}\n{}", align.Note, problem)
				: ids.size() == 1 && !isSpread ? std::format("{}: with what it lies in", align.Note)
											   : std::string(align.Note)))
			Do("Interface.Align", Json::MakeObject({{"Entities", ToJson(ids)}, {"To", align.To}}));
	}
	ImGui::SetCursorScreenPos({at.x, at.y + Pixels(s_Row) + Pixels(4)});
}

void InterfacePanel::HoldNumbers(const Edit& edit, const std::function<void()>& change)
{
	const std::vector<EntityId> ids = PickedBoxes();
	if (!std::ranges::equal(m_NumbersBefore, ids, {}, &std::pair<EntityId, Engine::Box>::first))
	{
		m_NumbersBefore.clear();
		m_Wrapped.clear();
		for (const EntityId id : ids)
			m_NumbersBefore.push_back({id, *Scene().TryGet<Engine::Box>(Scene().Find(id))});
	}
	if (!edit.IsTakenBack)
		change();
	else
		for (const auto& [id, before] : std::vector(m_NumbersBefore))
			PutBack(id, before);
	if (!edit.IsDone && !edit.IsTakenBack)
		return;
	m_Workspace.EndDrag();
	m_NumbersBefore.clear();
	m_Wrapped.clear();
}

void InterfacePanel::DrawNumbers(float width)
{
	const std::vector<EntityId> ids = PickedBoxes();
	const std::vector<Entity> boxes = PickedEntities();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float half = std::floor((width - Pixels(s_Gap)) / 2);
	const InterfaceMap& own = m_Own ? *m_Own : *m_Map; // The numbers are those it is made with.
	const bool isInStack = std::ranges::any_of(boxes, [&](Entity entity) { return own.RoomOf(entity).IsStack; });
	float y = at.y;
	const auto field =
		[&](int column, const char* id, const char* hint, NumberLook look, const auto& valueOf, const auto& set)
	{
		double value = valueOf(boxes.back());
		look.IsMixed =
			std::ranges::any_of(boxes, [&](Entity entity) { return std::abs(valueOf(entity) - value) > 0.005; });
		look.HasBar = false;
		ImGui::SetCursorScreenPos({at.x + float(column) * (half + Pixels(s_Gap)), y});
		if (const Edit edit = NumberField(id, value, look, half))
			HoldNumbers(edit, [&] { set(float(value)); });
		Hint(hint);
	};

	constexpr const char* names[] = {"##x", "##y", "##width", "##height"};
	constexpr const char* letters[] = {"X", "Y", "W", "H"};
	constexpr const char* hints[] = {"From the left edge of what it lies in", "From the upper edge of what it lies in",
		"How wide it is", "How high it is"};
	for (int i = 0; i < 4; i++)
	{
		const int axis = i % 2;
		const bool isSize = i >= 2;
		ImGui::BeginDisabled(!isSize && isInStack);
		field(
			axis, names[i], hints[i], {.Low = isSize ? 0 : -1e6, .High = 1e6, .Step = 1, .Letter = letters[i]},
			[&](Entity entity)
			{
				const BoxPlace& box = *own.Find(entity);
				return std::round(double(isSize ? box.Size[axis] : box.Low[axis]) * 100) / 100;
			},
			[&](float value)
			{
				Json entities = Json::MakeArray();
				for (const Entity entity : boxes)
				{
					const BoxPlace& box = *own.Find(entity);
					vec2 numbers = isSize ? box.Size : box.Low;
					// A text that is as wide as its words has to be broken into lines to be of another width.
					if (i == 2 && std::abs(numbers.x - value) > 0.005f && FitsWidth(box.Component->Fits))
						WrapText(entity);
					numbers[axis] = value;
					entities.Append(Json::MakeObject(
						{{"Entity", Scene().IdOf(entity).ToText()}, {isSize ? "Size" : "Low", ToJson(numbers)}}));
				}
				Do("Interface.Place", Json::MakeObject({{"Entities", std::move(entities)}}), true);
			});
		ImGui::EndDisabled();
		if (axis == 1)
			y += Pixels(s_Row);
	}
	const auto boxOf = [&](Entity entity) -> const Engine::Box& { return *Scene().TryGet<Engine::Box>(entity); };
	const auto setBox = [&](const char* name, float value)
	{
		Json values = Json::MakeObject();
		values.Set(name, value);
		Do("Component.Set",
			Json::MakeObject({{"Entities", ToJson(ids)}, {"Component", "Box"}, {"Values", std::move(values)}}), true);
	};
	field(
		0, "##turn", "How far it is turned, to the right", {.Step = 1, .Unit = "°", .Letter = "Turn"},
		[&](Entity entity) { return double(boxOf(entity).Turn); }, [&](float value) { setBox("Turn", value); });
	field(
		1, "##opacity", "How much of it is seen, with everything in it",
		{.Low = 0, .High = 100, .Step = 1, .Unit = "%", .IsWhole = true, .Letter = "Seen"},
		[&](Entity entity) { return std::round(double(boxOf(entity).Opacity) * 100); },
		[&](float value) { setBox("Opacity", value / 100); });
	y += Pixels(s_Row);
	ImGui::SetCursorScreenPos({at.x, y + Pixels(4)});
}

// A small Screen with a place for each anchor. The last row and the last column stretch it.
void InterfacePanel::DrawAnchors(float width)
{
	const std::vector<EntityId> ids = PickedBoxes();
	const std::vector<Entity> boxes = PickedEntities();
	const auto isInStack = [&](Entity entity) { return m_Map->RoomOf(entity).IsStack; };
	if (const auto one = std::ranges::find_if(boxes, isInStack); one != boxes.end())
	{
		DrawWords(std::format("Where {} is decided by {}. Drag it to another place in there, or use the arrow keys.",
					  boxes.size() == 1 ? "it lies" : std::format("{} lies", Scene().NameOf(*one)),
					  Scene().NameOf(Scene().ParentOf(*one))),
			s_Colors.Dim, width);
		return;
	}
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	TextIn(list, at, {at.x + width, at.y + Pixels(20)}, "Holds on to", s_Colors.Dim);
	const BoxAnchor now = Scene().TryGet<Engine::Box>(boxes.back())->Anchor;
	const bool isSame =
		std::ranges::all_of(boxes, [&](Entity entity) { return Scene().TryGet<Engine::Box>(entity)->Anchor == now; });
	TextIn(list, at, {at.x + width, at.y + Pixels(20)}, isSame ? WordsOf(ToJson(now).AsString()) : "Several",
		s_Colors.Text, 1);

	const float gap = Pixels(4), wide = std::floor((width - 3 * gap) / 4), high = std::floor(wide * 0.62f);
	for (int row = 0; row < 4; row++)
		for (int column = 0; column < 4; column++)
		{
			const AnchorSides sides{.At = {column == 3 ? 0.5f : float(column) / 2, row == 3 ? 0.5f : float(row) / 2},
				.IsStretchedX = column == 3,
				.IsStretchedY = row == 3};
			const BoxAnchor anchor = AnchorOf(sides);
			const std::string name = ToJson(anchor).AsString();
			const ImVec2 low(at.x + float(column) * (wide + gap), at.y + Pixels(22) + float(row) * (high + gap)),
				top(low.x + wide, low.y + high);
			ImGui::SetCursorScreenPos(low);
			const bool isPressed = ImGui::InvisibleButton(name.c_str(), {wide, high});
			const bool isHovered = ImGui::IsItemHovered(), isNow = isSame && now == anchor;
			Hint(std::format("{}\nIt stays where it is. Shift: it goes right there", WordsOf(name)));
			list->AddRectFilled(low, top, isHovered ? s_Colors.WellHot : s_Colors.Well, Pixels(3));
			list->AddRect(low, top,
				isNow       ? s_Colors.Accent
				: isHovered ? s_Colors.EdgeHot
							: s_Colors.Edge,
				Pixels(3), isNow ? std::max(1.0f, Pixels(1.5f)) : 1.0f);
			const ImVec2 edge(Pixels(4), Pixels(4)), room(wide - 2 * edge.x, high - 2 * edge.y),
				size(sides.IsStretchedX ? room.x : room.x * 0.36f, sides.IsStretchedY ? room.y : room.y * 0.36f),
				from(std::round(low.x + edge.x + (room.x - size.x) * sides.At.x),
					std::round(low.y + edge.y + (room.y - size.y) * sides.At.y));
			list->AddRectFilled(from, {std::round(from.x + size.x), std::round(from.y + size.y)},
				isNow       ? s_Colors.AccentHot
				: isHovered ? s_Colors.Text
							: s_Colors.Faint,
				Pixels(1));
			if (isPressed)
				Do("Interface.Anchor", Json::MakeObject({{"Entities", ToJson(ids)}, {"Anchor", name},
										   {"KeepPlace", !ImGui::GetIO().KeyShift}}));
		}
	ImGui::SetCursorScreenPos({at.x, at.y + Pixels(22) + 4 * (high + gap) + Pixels(4)});
}

} // namespace Engine::Editor::Ui
