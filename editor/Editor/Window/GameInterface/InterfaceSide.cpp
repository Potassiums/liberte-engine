// The side of the Interface page: where what is selected lies, what it holds on to, how large it is, and how it is put
// in line with others. How it looks is in InterfaceStyle.cpp.
#include "Editor/Window/GameInterface/InterfaceRows.h"

#include <imgui_internal.h>

#include <algorithm>

namespace Engine::Editor::Ui
{

namespace
{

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

constexpr const char* s_Looks[] = {"Box", "Stack", "Picture", "Label"}; // The components that the side changes.

// X, Y, W and H: each has its colour, wherever the numbers of something are.
constexpr const char* s_Letters[] = {"X", "Y", "W", "H"};
constexpr ImU32 s_Axes[] = {s_Colors.AxisX, s_Colors.AxisY, s_Colors.AxisZ, s_Colors.AxisW};

struct FolderColor
{
	const char* Name;
	ImU32 Color;
};
constexpr FolderColor s_FolderColors[] = {
	{"Grey", IM_COL32(128, 137, 150, 255)},
	{"Red", IM_COL32(214, 84, 80, 255)},
	{"Orange", IM_COL32(222, 138, 62, 255)},
	{"Yellow", IM_COL32(220, 188, 74, 255)},
	{"Green", IM_COL32(92, 176, 104, 255)},
	{"Turquoise", IM_COL32(66, 176, 176, 255)},
	{"Blue", IM_COL32(84, 140, 226, 255)},
	{"Purple", IM_COL32(160, 112, 214, 255)},
};

vec3 LightOf(ImU32 color)
{
	const ImVec4 screen = ImGui::ColorConvertU32ToFloat4(color);
	return FromSrgb({screen.x, screen.y, screen.z});
}

} // namespace

void InterfacePanel::DrawSide(ImVec2 size)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Panel);
	const bool isSeen = ImGui::BeginChild("numbers", size, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::PopStyleColor();
	if (isSeen)
	{
		const ImVec2 at = ImGui::GetWindowPos();
		ImGui::GetWindowDrawList()->AddRectFilled(at, {at.x + 1, at.y + size.y}, s_Colors.Shell);
		const float width = ImGui::GetContentRegionAvail().x - Pixels(20);
		ImGui::SetCursorScreenPos({at.x + Pixels(10), ImGui::GetCursorScreenPos().y + Pixels(6)});
		ImGui::BeginGroup();
		const Entity active = EntityOf(m_View.Active);
		if (active != Entity::None && Scene().Has<Engine::Canvas>(active))
			DrawSheetSide(width);
		else if (active != Entity::None && m_Parts->IsFolder(active))
			DrawFolderSide(width);
		else if (!PickedBoxes().empty())
			DrawBoxSide(width);
		else
			DrawKeysSide(width);
		ImGui::Dummy({0, Pixels(10)});
		ImGui::EndGroup();
	}
	ImGui::EndChild();
}

void InterfacePanel::DrawKeysSide(float width)
{
	DrawDetailsHead(Icon::Screen, "Nothing is selected", "", width);
	DrawWords("Click on something to change how it looks. The tools are at the bottom.", s_Colors.Dim, width);
	DrawHelp({{"Double-click", "into it, or its text"}, {"Ctrl+click", "what is on top"}, {"Alt+drag", "a copy"},
				 {"Shift", "straight, in shape"}, {"Alt", "how far apart"}, {"Space", "keeps its parent"},
				 {"Arrow keys", "1 unit; Shift: 10"}, {"Shift+Enter", "what it lies in"}, {"Ctrl+G", "a box, a folder"},
				 {"[ and ]", "back, forward"}, {"Right-drag", "moves the paper"}},
		width);
}

// --- what is changed ---

void InterfacePanel::Set(std::span<const EntityId> ids, const char* component, Json values)
{
	if (!ids.empty())
		Do("Component.Set",
			Json::MakeObject({{"Entities", ToJson(std::vector(ids.begin(), ids.end()))}, {"Component", component},
				{"Values", std::move(values)}}),
			true);
}

void InterfacePanel::Set(std::span<const EntityId> ids, const char* component, const char* field, Json value)
{
	Json values = Json::MakeObject();
	values.Set(field, std::move(value));
	Set(ids, component, std::move(values));
}

void InterfacePanel::HoldLooks(const Edit& edit, const std::function<void()>& change)
{
	if (!edit)
		return;
	std::vector<EntityId> ids = PickedBoxes();
	for (const EntityId label : PickedTexts()) // The words of a button lie in it.
		if (std::ranges::find(ids, label) == ids.end())
			ids.push_back(label);
	if (!std::ranges::equal(m_LooksBefore, ids, {}, &Looks::Id))
	{
		m_LooksBefore.clear();
		m_Wrapped.clear();
		for (const EntityId id : ids)
		{
			Looks looks{.Id = id};
			for (size_t i = 0; i < std::size(s_Looks); i++)
				looks.Components[i] = Scene().Read(Scene().Find(id), s_Looks[i]);
			m_LooksBefore.push_back(std::move(looks));
		}
	}
	if (!edit.IsTakenBack)
		change();
	else
		for (const Looks& looks : std::vector(m_LooksBefore))
			for (size_t i = 0; i < std::size(s_Looks); i++)
			{
				const Entity entity = Scene().Find(looks.Id);
				const std::optional<ComponentData>& before = looks.Components[i];
				const std::optional<ComponentData> now =
					entity == Entity::None ? std::nullopt : Scene().Read(entity, s_Looks[i]);
				if (now == before || entity == Entity::None)
					continue;
				if (now && before)
					Set({&looks.Id, 1}, s_Looks[i], before->Fields);
				else if (now)
					Do("Component.Remove",
						Json::MakeObject(
							{{"Entities", Json::MakeArray({looks.Id.ToText()})}, {"Component", s_Looks[i]}}),
						true);
			}
	if (!edit.IsDone && !edit.IsTakenBack)
		return;
	m_Workspace.EndDrag();
	m_LooksBefore.clear();
	m_Wrapped.clear();
}

void InterfacePanel::HoldSheets(const Edit& edit, const std::function<void()>& change)
{
	if (!edit)
		return;
	if (m_CanvasesBefore.empty())
	{
		BeginSheets();
		m_MovedSheets.clear(); // Nothing hangs on the mouse.
	}
	if (edit.IsTakenBack)
		PutCanvasesBack();
	else
		change();
	if (!edit.IsDone && !edit.IsTakenBack)
		return;
	m_Workspace.EndDrag();
	m_CanvasesBefore.clear();
}

void InterfacePanel::NumberOfPicked(std::span<const EntityId> ids, const char* id, float width, NumberLook look,
	std::string_view hint, const std::function<double(EntityId)>& valueOf, const std::function<void(float)>& set)
{
	double value = std::round(valueOf(ids.back()) * 100) / 100;
	look.IsMixed = std::ranges::any_of(ids, [&](EntityId one) { return std::abs(valueOf(one) - value) > 0.0051; });
	look.HasBar = false;
	const Edit edit = NumberField(id, value, look, width);
	HoldLooks(edit, [&] { set(float(value)); });
	Hint(hint);
}

// --- a Canvas ---

void InterfacePanel::DrawSheetSide(float width)
{
	const EntityId id = IdOf(m_View.Active);
	const Entity entity = Scene().Find(id);
	const Engine::Canvas canvas = *Scene().TryGet<Engine::Canvas>(entity); // A copy: a command may move it.
	const size_t sheet = SheetOf(id);
	DrawDetailsHead(Icon::Screen, Scene().NameOf(entity), "Canvas", width);
	ImGui::BeginDisabled(!CanEdit());
	Rows rows(width);
	const vec2 place = sheet < m_Sheets.size() ? glm::round(m_Sheets[sheet].Corner / m_Map->Stretch()) : canvas.Place;
	constexpr const char* names[] = {"##canvas x", "##canvas y", "##canvas width", "##canvas height"};
	constexpr const char* hints[] = {"Where it lies on this page. The game does not care",
		"Where it lies on this page. The game does not care", "How wide the screen is that it is made for",
		"How high the screen is that it is made for"};
	for (int i = 0; i < 4; i++)
	{
		const int axis = i % 2;
		const bool isSize = i >= 2;
		if (axis == 0)
			rows.Heading(isSize ? "Layout" : "Position");
		double value = double(isSize ? canvas.Size[axis] : place[axis]);
		const float cell = rows.Cell(axis, 2);
		const Edit edit = NumberField(names[i], value,
			{.Low = isSize ? 16.0 : -1e6,
				.High = isSize ? 16384.0 : 1e6,
				.Step = 2,
				.HasBar = false,
				.IsWhole = true,
				.Axis = s_Axes[i],
				.Letter = s_Letters[i]},
			cell);
		Hint(hints[i]);
		HoldSheets(edit,
			[&]
			{
				vec2 numbers = isSize ? canvas.Size : place;
				numbers[axis] = float(value);
				Do("Interface.Place",
					Json::MakeObject({{"Entities", Json::MakeArray({Json::MakeObject({{"Entity", id.ToText()},
													   {isSize ? "Size" : "Low", ToJson(numbers)}})})}}),
					true);
			});
		if (axis == 1)
			rows.Next();
	}
	const auto check = [&](const char* name, const char* field, bool isOn, const char* note)
	{
		if (rows.Check(std::format("##{}", field).c_str(), isOn, false, name, note))
		{
			Set({&id, 1}, "Canvas", field, isOn);
			m_Workspace.EndDrag();
		}
	};
	check("In whole steps", "HasWholeSteps", canvas.HasWholeSteps,
		"For pixel art: a unit is always 1, 2, 3 or more pixels");
	rows.Heading("In the Game");
	check("Shown when the game begins", "IsShown", canvas.IsShown, "Scripts can show and hide it");
	check("A menu", "IsMenu", canvas.IsMenu, "While it is shown, the keys and the gamepad go from button to button");
	ImGui::EndDisabled();
	rows.Next(4);
	rows.Words("Sizes in it are measured against this one. On larger and smaller screens everything grows with them.");
	rows.End();
}

// --- a folder ---

void InterfacePanel::DrawFolderSide(float width)
{
	const EntityId id = IdOf(m_View.Active);
	const Entity entity = Scene().Find(id);
	const std::vector<size_t> sheets = SheetsIn(id);
	DrawDetailsHead(Icon::Folder, Scene().NameOf(entity), "Folder", width);
	ImGui::BeginDisabled(!CanEdit());
	Rows rows(width);
	rows.Heading("Colour");
	const CanvasFolder* own = Scene().TryGet<CanvasFolder>(entity);
	const vec3 now = (own ? *own : CanvasFolder()).Color;
	const auto give = [&](vec3 color, const Edit& edit)
	{
		if (edit.IsChanged)
		{
			if (Scene().Has<CanvasFolder>(Scene().Find(id)))
				Set({&id, 1}, "CanvasFolder", "Color", ToJson(color));
			else // A group that became one because there are only Canvases in it.
				Do("Component.Add",
					Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", "CanvasFolder"},
						{"Fields", Json::MakeObject({{"Color", ToJson(color)}})}}),
					true);
		}
		if (edit.IsDone || edit.IsTakenBack)
			m_Workspace.EndDrag();
	};
	ImDrawList* list = ImGui::GetWindowDrawList();
	constexpr int count = int(std::size(s_FolderColors));
	for (int i = 0; i < count; i++)
	{
		const float cell = rows.Cell(i, count), size = std::min(cell, Pixels(20));
		const ImVec2 at = ImGui::GetCursorScreenPos(), middle(at.x + size / 2, at.y + Pixels(12));
		const std::string name = std::format("##colour {}", s_FolderColors[i].Name);
		const bool isPressed = ImGui::InvisibleButton(name.c_str(), {size, Pixels(24)});
		NameItem(ImGui::GetItemID(), name.c_str());
		Hint(s_FolderColors[i].Name);
		const vec3 color = LightOf(s_FolderColors[i].Color);
		list->AddCircleFilled(middle, size / 2, s_FolderColors[i].Color);
		if (glm::all(glm::lessThan(glm::abs(color - now), vec3(0.004f))) || ImGui::IsItemHovered())
			list->AddCircle(middle, size / 2 + Pixels(2.5f),
				ImGui::IsItemHovered() ? s_Colors.EdgeHot : s_Colors.Accent, 0, std::max(1.0f, Pixels(1.5f)));
		if (isPressed)
			give(color, {.IsChanged = true, .IsDone = true});
	}
	rows.Next();
	vec4 shown(now, 1);
	const float cell = rows.Cell(0, 1);
	const Edit edit = ColorField("##folder colour", shown, false, cell);
	give(vec3(shown), edit);
	rows.Next();
	rows.Heading("In It");
	rows.Words(sheets.empty()
				   ? "Nothing yet. Drag Canvases onto it in the list at the left, or choose Folder in their menu."
				   : std::format("{} {}. Drag its label to move all of it.", sheets.size(),
						 sheets.size() == 1 ? "Canvas" : "Canvases"));
	rows.Cell(0, 1);
	if (Button(
			"Take Apart", Icon::Arrange, {.IsFlat = false, .Width = width}, "The folder goes, and its Canvases stay"))
		TakeApart();
	rows.Next();
	ImGui::EndDisabled();
	rows.End();
}

// --- what lies on a Canvas ---

void InterfacePanel::DrawBoxSide(float width)
{
	const std::vector<EntityId> ids = PickedBoxes();
	const Entity entity = Scene().Find(ids.back());
	if (ids.size() == 1)
		DrawDetailsHead(IconOfEntity(Scene(), entity), Scene().NameOf(entity), KindOfEntity(Scene(), entity), width);
	else
		DrawDetailsHead(Icon::Select, std::format("{} selected", ids.size()), "", width);
	ImGui::BeginDisabled(!CanEdit());
	Rows rows(width);
	DrawPosition(rows);
	DrawAnchors(rows);
	DrawLayout(rows);
	DrawStack(rows);
	DrawAppearance(rows);
	DrawLetters(rows);
	DrawFill(rows);
	DrawStroke(rows);
	DrawEffects(rows);
	ImGui::EndDisabled();
	rows.End();
}

void InterfacePanel::DrawAlign(Rows& rows)
{
	const std::vector<EntityId> ids = PickedBoxes();
	const std::vector<Entity> boxes = PickedEntities();
	const bool canMove = std::ranges::none_of(boxes, [&](Entity entity) { return m_Map->RoomOf(entity).IsStack; });
	const float each = std::floor(rows.Width / float(std::size(s_Aligns)));
	for (size_t i = 0; i < std::size(s_Aligns); i++)
	{
		const AlignButton& align = s_Aligns[i];
		const bool isSpread = i >= 6;
		const char* problem = !canMove                     ? "The row or the column that it lies in decides where it is"
							  : isSpread && ids.size() < 3 ? "It takes three or more to spread them"
														   : nullptr;
		ImGui::SetCursorScreenPos({rows.Left + float(i) * each, rows.Y});
		if (Button(std::format("##align {}", align.To).c_str(), align.Look,
				{.IsEnabled = !problem, .Width = each - Pixels(1)},
				problem                        ? std::format("{}\n{}", align.Note, problem)
				: ids.size() == 1 && !isSpread ? std::format("{}: with what it lies in", align.Note)
											   : std::string(align.Note)))
			Do("Interface.Align", Json::MakeObject({{"Entities", ToJson(ids)}, {"To", align.To}}));
	}
	rows.Next(Rows::s_Row + 2);
}

// Where it lies, or how large it is: two numbers, each in its colour.
void InterfacePanel::DrawPlace(Rows& rows, bool isSize)
{
	const World& world = Scene();
	const std::vector<EntityId> ids = PickedBoxes();
	const InterfaceMap& own = m_Own ? *m_Own : *m_Map; // The numbers are those it is made with.
	const bool isDecided =
		!isSize && std::ranges::any_of(ids, [&](EntityId id) { return own.RoomOf(world.Find(id)).IsStack; });
	constexpr const char* names[] = {"##x", "##y", "##width", "##height"};
	constexpr const char* hints[] = {"From the left edge of what it lies in", "From the upper edge of what it lies in",
		"How wide it is", "How high it is"};
	ImGui::BeginDisabled(isDecided);
	for (int axis = 0; axis < 2; axis++)
	{
		const int i = axis + (isSize ? 2 : 0);
		const float cell = rows.Cell(axis, 2);
		NumberOfPicked(
			ids, names[i], cell,
			{.Low = isSize ? 0 : -1e6, .High = 1e6, .Step = 1, .Axis = s_Axes[i], .Letter = s_Letters[i]}, hints[i],
			[&](EntityId id)
			{
				const BoxPlace& box = *own.Find(world.Find(id));
				return double(isSize ? box.Size[axis] : box.Low[axis]);
			},
			[&](float value)
			{
				Json entities = Json::MakeArray();
				for (const EntityId id : ids)
				{
					const BoxPlace& box = *own.Find(world.Find(id));
					vec2 numbers = isSize ? box.Size : box.Low;
					// A text that is as wide as its words has to be broken into lines to be of another width.
					if (isSize && axis == 0 && std::abs(numbers.x - value) > 0.005f && FitsWidth(box.Component->Fits))
						WrapText(world.Find(id));
					numbers[axis] = value;
					entities.Append(
						Json::MakeObject({{"Entity", id.ToText()}, {isSize ? "Size" : "Low", ToJson(numbers)}}));
				}
				Do("Interface.Place", Json::MakeObject({{"Entities", std::move(entities)}}), true);
			});
	}
	ImGui::EndDisabled();
	rows.Next();
}

void InterfacePanel::DrawPosition(Rows& rows)
{
	const std::vector<EntityId> ids = PickedBoxes();
	rows.Heading("Position");
	DrawAlign(rows);
	DrawPlace(rows, false);
	NumberOf<Engine::Box>(ids, rows.Cell(0, 2), {"##turn", "Box", "Turn", "How far it is turned, to the right"},
		[](const Engine::Box& box) { return box.Turn; }, {.Step = 1, .Unit = "°", .Letter = "Turn"});
	rows.Next();
}

void InterfacePanel::DrawLayout(Rows& rows)
{
	static const std::string fits[] = {
		"Its own size", "As wide as its contents", "As high as its contents", "As large as its contents"};
	const std::vector<EntityId> ids = PickedBoxes();
	rows.Heading("Layout");
	DrawPlace(rows, true);
	ChoiceOf<Engine::Box>(ids, rows.Cell(0, 1),
		{"##fits", "Box", "Fits", "Whether it is as large as its text, or as what stands in it in a row or a column"},
		&Engine::Box::Fits, fits);
	rows.Next();
	CheckOf<Engine::Box>(
		rows, ids, {"##clips", "Box", "Clips", "What is in it ends at its edges"}, &Engine::Box::Clips, "Clip content");
}

// A small Canvas with a place for each anchor. The last row and the last column stretch it.
void InterfacePanel::DrawAnchors(Rows& rows)
{
	const std::vector<EntityId> ids = PickedBoxes();
	const std::vector<Entity> boxes = PickedEntities();
	rows.Heading("Anchor Point");
	const auto isInStack = [&](Entity entity) { return m_Map->RoomOf(entity).IsStack; };
	if (const auto one = std::ranges::find_if(boxes, isInStack); one != boxes.end())
		return rows.Words(
			std::format("Where {} is decided by {}. Drag it to another place in there, or use the arrow keys.",
				boxes.size() == 1 ? "it lies" : std::format("{} lies", Scene().NameOf(*one)),
				Scene().NameOf(Scene().ParentOf(*one))));
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 at(rows.Left, rows.Y);
	const BoxAnchor now = Scene().TryGet<Engine::Box>(boxes.back())->Anchor;
	const bool isSame =
		std::ranges::all_of(boxes, [&](Entity entity) { return Scene().TryGet<Engine::Box>(entity)->Anchor == now; });

	const float gap = Pixels(3), wide = Pixels(27), high = Pixels(18);
	for (int row = 0; row < 4; row++)
		for (int column = 0; column < 4; column++)
		{
			const AnchorSides sides{.At = {column == 3 ? 0.5f : float(column) / 2, row == 3 ? 0.5f : float(row) / 2},
				.IsStretchedX = column == 3,
				.IsStretchedY = row == 3};
			const BoxAnchor anchor = AnchorOf(sides);
			const std::string name = ToJson(anchor).AsString();
			const ImVec2 low(at.x + float(column) * (wide + gap), at.y + float(row) * (high + gap)),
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
			const ImVec2 edge(Pixels(3), Pixels(3)), room(wide - 2 * edge.x, high - 2 * edge.y),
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
	const float beside = at.x + 4 * (wide + gap) + Pixels(8), bottom = at.y + 4 * (high + gap);
	if (isSame)
	{
		TextIn(list, {beside, at.y - Pixels(3)}, {at.x + rows.Width, at.y + Pixels(18)},
			WordsOf(ToJson(now).AsString()), s_Colors.Text);
		ImGui::SetCursorScreenPos({beside, at.y + Pixels(18)});
		DrawWords(now >= BoxAnchor::TopEdge ? "Stretches with it" : "Keeps its distance", s_Colors.Dim,
			at.x + rows.Width - beside);
	}
	else
		TextIn(list, {beside, at.y - Pixels(3)}, {at.x + rows.Width, at.y + Pixels(18)}, "Several", s_Colors.Dim);
	rows.Y = bottom + Pixels(2);
}

} // namespace Engine::Editor::Ui
