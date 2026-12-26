#include "Editor/Window/GameInterface/InterfaceDetails.h"

#include "Editor/Window/GameInterface/InterfacePanel.h"
#include "Editor/Window/GameInterface/InterfaceRows.h"
#include "Engine/Interface/TextLines.h"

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

constexpr const char* s_Decided = "The row or the column that it lies in decides where it is";

// Those that change here.
constexpr const char* s_Components[] = {"Box", "Stack", "Picture", "Label", "Canvas", "CanvasFolder"};

constexpr std::string_view s_OfBox[] = {
	"Anchor", "Position", "Size", "Left", "Top", "Right", "Bottom", "Fits", "Turn", "Opacity", "Clips"};
constexpr std::string_view s_OfStack[] = {"Direction", "Gap", "Padding", "Align", "Spread", "PerLine"};
constexpr std::string_view s_OfPicture[] = {"IsFilled", "Texture", "Fill", "Color", "Gradient", "SecondColor", "Radius",
	"Border", "BorderColor", "BorderPlace", "Shadow", "ShadowOffset", "ShadowSpread", "ShadowColor", "InnerShadow",
	"InnerShadowOffset", "InnerShadowColor"};
constexpr size_t s_OfBackground = 7; // The first ones: all that the design has for the area behind a text.
constexpr std::string_view s_OfLabel[] = {"Text", "Font", "Size", "Color", "Align", "Place", "Wraps", "LineHeight",
	"Spacing", "HasEvenDigits", "Outline", "OutlineColor", "ShadowOffset", "ShadowColor"};
constexpr std::string_view s_OfCanvas[] = {
	"Size", "Color", "Purpose", "HasWholeSteps", "Layer", "IsShown", "IsMenu", "Place", "IsPlaced", "Links"};
constexpr std::string_view s_OfFolder[] = {"Color"};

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

std::span<const std::string_view> InterfaceDetails::FieldsOf(std::string_view component)
{
	constexpr std::span<const std::string_view> fields[] = {
		s_OfBox, s_OfStack, s_OfPicture, s_OfLabel, s_OfCanvas, s_OfFolder};
	static_assert(std::size(fields) == std::size(s_Components));
	for (size_t i = 0; i < std::size(s_Components); i++)
		if (component == s_Components[i])
			return fields[i];
	return {};
}

std::span<const std::string_view> InterfaceDetails::Drawn(std::string_view component) const
{
	// A Canvas can have a Picture too, but the design of one is not about that.
	if ((component == "Canvas") != (m_Kind == Kind::Canvas) ||
		(component == "CanvasFolder") != (m_Kind == Kind::Folder))
		return {};
	const std::span<const std::string_view> fields = FieldsOf(component);
	return component == "Picture" && AreTexts() ? fields.first(s_OfBackground) : fields;
}

void InterfaceDetails::Update()
{
	if (m_Workspace.InUse != PanelId::Details)
	{
		m_HasPageKeys = m_Workspace.InUse == PanelId::GameInterface;
		m_IsDone = false;
	}
	// Whoever came from the page goes on there with the keys, but not while another field or a list of colours is open.
	if (!m_IsDone || ImGui::IsAnyItemActive() ||
		ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		return;
	m_IsDone = false;
	if (IsSeen(PanelId::GameInterface))
		m_Workspace.Show(PanelId::GameInterface);
}

bool InterfaceDetails::Knows(const std::vector<EntityId>& selected)
{
	const World& world = Scene();
	m_Kind = Kind::Nothing;
	m_Ids = selected;
	std::vector<Entity> entities;
	for (const EntityId id : m_Ids)
		entities.push_back(world.Find(id));
	if (entities.empty() || std::ranges::find(entities, Entity::None) != entities.end())
		return false;
	const Entity main = entities.back();
	if (std::ranges::all_of(entities, [&](Entity entity) { return world.Has<Engine::Canvas>(entity); }))
		m_Kind = Kind::Canvas;
	else if (std::ranges::all_of(entities, [&](Entity entity) { return world.Has<Box>(entity); }))
		m_Kind = Kind::Boxes;
	else if (entities.size() == 1 && (world.Has<CanvasFolder>(main) || world.ComponentsOf(main).empty()) &&
			 InterfaceParts(world).IsFolder(main))
		m_Kind = Kind::Folder;
	else
		return false;
	Refresh();
	if (m_Kind == Kind::Boxes && std::ranges::any_of(entities, [&](Entity entity) { return !m_Map->Find(entity); }))
		m_Kind = Kind::Nothing; // It lies on nothing that is laid out.
	return m_Kind != Kind::Nothing;
}

void InterfaceDetails::Draw(float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float edge = Pixels(10);
	ImGui::SetCursorScreenPos({at.x + edge, at.y});
	ImGui::BeginGroup();
	Rows rows(width - 2 * edge);
	if (m_Kind == Kind::Boxes)
		DrawBoxes(rows);
	else if (m_Kind == Kind::Canvas)
		DrawCanvas(rows);
	else if (m_Kind == Kind::Folder)
		DrawFolder(rows);
	rows.Next(8);
	rows.End();
	ImGui::EndGroup();
}

void InterfaceDetails::DrawKeys(float width)
{
	DrawDetailsHead(Icon::Screen, "Nothing is selected", "", width);
	DrawWords("Click on something on the Interface page to change how it looks.", s_Colors.Dim, width);
	DrawHelp({{"Right-click", "a new Canvas"}, {"L", "links two of them"}, {"Double-click", "into it, or its text"},
				 {"Ctrl+click", "what is on top"}, {"Alt+drag", "a copy"}, {"Shift", "straight, in shape"},
				 {"Alt", "how far apart"}, {"Space", "keeps its parent"}, {"Arrow keys", "1 unit; Shift: 10"},
				 {"Shift+Enter", "what it lies in"}, {"Ctrl+G", "a box, a folder"}, {"[ and ]", "back, forward"},
				 {"Right-drag", "moves the paper"}},
		width);
}

// --- what is changed ---

void InterfaceDetails::Refresh()
{
	m_Map.emplace(Scene(), m_Workspace.Edited.Assets().Kept<TextBook>());
}

void InterfaceDetails::Do(const char* command, Json arguments)
{
	m_Workspace.Run(command, arguments, {.MergeKey = m_Workspace.DragKey()});
	Refresh();
}

void InterfaceDetails::Set(std::span<const EntityId> ids, const char* component, Json values)
{
	if (!ids.empty())
		Do("Component.Set", Json::MakeObject({{"Entities", ToJson(std::vector(ids.begin(), ids.end()))},
								{"Component", component}, {"Values", std::move(values)}}));
}

void InterfaceDetails::Set(std::span<const EntityId> ids, const char* component, const char* field, Json value)
{
	Json values = Json::MakeObject();
	values.Set(field, std::move(value));
	Set(ids, component, std::move(values));
}

std::vector<EntityId> InterfaceDetails::Touched() const
{
	std::vector<EntityId> ids = m_Ids;
	if (m_Kind == Kind::Boxes)
	{
		for (const EntityId label : Texts()) // The words of a button lie in it.
			if (std::ranges::find(ids, label) == ids.end())
				ids.push_back(label);
	}
	else if (m_Kind == Kind::Canvas) // When one gets a place on the paper, the others get theirs as well.
		for (const InterfaceMap::Sheet& sheet : m_Map->Sheets())
			if (const EntityId id = Scene().IdOf(sheet.Top); std::ranges::find(m_Ids, id) == m_Ids.end())
				ids.push_back(id);
	return ids;
}

void InterfaceDetails::Hold(const Edit& edit, const std::function<void()>& change)
{
	if (!edit)
		return;
	const std::vector<EntityId> ids = Touched();
	if (!std::ranges::equal(m_Before, ids, {}, &Looks::Id))
	{
		m_Before.clear();
		for (const EntityId id : ids)
		{
			Looks looks{.Id = id};
			for (size_t i = 0; i < std::size(s_Components); i++)
				looks.Components[i] = Scene().Read(Scene().Find(id), s_Components[i]);
			m_Before.push_back(std::move(looks));
		}
	}
	if (!edit.IsTakenBack)
		change();
	else
		for (const Looks& looks : std::vector(m_Before))
			for (size_t i = 0; i < std::size(s_Components); i++)
			{
				const Entity entity = Scene().Find(looks.Id);
				const std::optional<ComponentData>& before = looks.Components[i];
				const std::optional<ComponentData> now =
					entity == Entity::None ? std::nullopt : Scene().Read(entity, s_Components[i]);
				if (!now || now == before)
					continue;
				if (before)
					Set({&looks.Id, 1}, s_Components[i], before->Fields);
				else
					Do("Component.Remove", Json::MakeObject({{"Entities", Json::MakeArray({looks.Id.ToText()})},
											   {"Component", s_Components[i]}}));
			}
	if (!edit.IsDone && !edit.IsTakenBack)
		return;
	m_Workspace.EndDrag();
	m_Before.clear();
	m_IsDone = m_HasPageKeys && !ImGui::IsKeyDown(ImGuiKey_Tab); // That leads to the next field.
	m_Workspace.StayAwake();
}

void InterfaceDetails::WrapText(Entity entity)
{
	const Label* label = Scene().TryGet<Label>(entity);
	if (!label || label->Wraps)
		return;
	const EntityId id = Scene().IdOf(entity);
	Set({&id, 1}, "Label", "Wraps", true);
}

void InterfaceDetails::NumberOfAll(std::span<const EntityId> ids, const char* id, float width, NumberLook look,
	std::string_view hint, const std::function<double(EntityId)>& valueOf, const std::function<void(float)>& set)
{
	double value = std::round(valueOf(ids.back()) * 100) / 100;
	look.IsMixed = std::ranges::any_of(ids, [&](EntityId one) { return std::abs(valueOf(one) - value) > 0.0051; });
	look.HasBar = false;
	const Edit edit = NumberField(id, value, look, width);
	Hold(edit, [&] { set(float(value)); });
	Hint(hint);
}

// --- Canvases ---

void InterfaceDetails::DrawCanvas(Rows& rows)
{
	const std::vector<EntityId> ids = m_Ids;
	const auto numbersOf = [&](EntityId id, bool isSize)
	{
		const Entity entity = Scene().Find(id);
		const Engine::Canvas& canvas = *Scene().TryGet<Engine::Canvas>(entity);
		const auto sheet = std::ranges::find(m_Map->Sheets(), entity, &InterfaceMap::Sheet::Top);
		return isSize ? canvas.Size : sheet == m_Map->Sheets().end() ? canvas.Place : glm::round(sheet->Corner);
	};
	constexpr const char* names[] = {"##canvas x", "##canvas y", "##canvas width", "##canvas height"};
	constexpr const char* hints[] = {"Where it lies on the Interface page. The game does not care",
		"Where it lies on the Interface page. The game does not care", "How wide the screen is that it is made for",
		"How high the screen is that it is made for"};
	for (int i = 0; i < 4; i++)
	{
		const int axis = i % 2;
		const bool isSize = i >= 2;
		if (axis == 0)
			rows.Heading(isSize ? "Layout" : "Position");
		NumberOfAll(
			ids, names[i], rows.Cell(axis, 2),
			{.Low = isSize ? 16.0 : -1e6,
				.High = isSize ? 16384.0 : 1e6,
				.Step = 2,
				.IsWhole = true,
				.Axis = s_Axes[i],
				.Letter = s_Letters[i]},
			hints[i], [&](EntityId id) { return double(numbersOf(id, isSize)[axis]); },
			[&](float value)
			{
				Json entities = Json::MakeArray();
				for (const EntityId id : ids)
				{
					vec2 numbers = numbersOf(id, isSize);
					numbers[axis] = value;
					entities.Append(
						Json::MakeObject({{"Entity", id.ToText()}, {isSize ? "Size" : "Low", ToJson(numbers)}}));
				}
				Do("Interface.Place", Json::MakeObject({{"Entities", std::move(entities)}}));
			});
		if (axis == 1)
			rows.Next();
	}
	CheckOf<Engine::Canvas>(rows, ids,
		{"##HasWholeSteps", "Canvas", "HasWholeSteps", "For pixel art: a unit is always 1, 2, 3 or more pixels"},
		&Engine::Canvas::HasWholeSteps, "In whole steps");
	DrawGround(rows);
	DrawUse(rows);
	if (ids.size() == 1)
		DrawLinks(rows);
}

void InterfaceDetails::DrawUse(Rows& rows)
{
	static const std::string uses[] = {"Choose...", "Start Screen", "Main Menu", "Pause Menu", "Settings Menu",
		"Inventory", "Dialogue", "Heads-Up Display", "Game Over", "Custom"}; // As CanvasPurpose.
	const std::vector<EntityId> ids = m_Ids;
	const auto purposeOf = [&](EntityId id) { return Scene().TryGet<Engine::Canvas>(Scene().Find(id))->Purpose; };
	const CanvasPurpose now = purposeOf(ids.back());
	const bool isMixed = std::ranges::any_of(ids, [&](EntityId id) { return purposeOf(id) != now; });
	rows.Heading("Used For");
	int index = int(now);
	const float cell = rows.Cell(0, 1);
	if (ChoiceField("##used for", index, uses, cell, isMixed))
		Hold(s_Click,
			[&]
			{
				Do("Interface.Use",
					Json::MakeObject({{"Canvases", ToJson(ids)}, {"For", ToJson(static_cast<CanvasPurpose>(index))}}));
			});
	Hint("Says when it is shown, and what it covers");
	rows.Next();
	if (now != CanvasPurpose::Custom || isMixed)
		return;
	const auto check = [&](const FieldText& text, bool Engine::Canvas::* member, const char* words)
	{ CheckOf<Engine::Canvas>(rows, ids, text, member, words); };
	check({"##IsShown", "Canvas", "IsShown", "Scripts can show and hide it"}, &Engine::Canvas::IsShown,
		"Shown when the game begins");
	check({"##IsMenu", "Canvas", "IsMenu", "While it is shown, the keys and the gamepad go from button to button"},
		&Engine::Canvas::IsMenu, "A menu");
	NumberOf<Engine::Canvas>(ids, rows.Cell(0, 2),
		{"##layer", "Canvas", "Layer", "Higher ones cover lower ones. In the same layer the later one does"},
		[](const Engine::Canvas& one) { return one.Layer; },
		{.Low = -1e6, .High = 1e6, .Step = 0.1, .IsWhole = true, .Letter = "Layer"});
	rows.Next(Rows::s_Row + 2);
}

// --- a folder ---

void InterfaceDetails::DrawFolder(Rows& rows)
{
	const EntityId id = m_Ids.back();
	const Entity entity = Scene().Find(id);
	rows.Heading("Colour");
	const CanvasFolder* own = Scene().TryGet<CanvasFolder>(entity);
	const vec3 now = (own ? *own : CanvasFolder()).Color;
	const auto give = [&](const Edit& edit, vec3 color)
	{
		Hold(edit,
			[&]
			{
				if (Scene().Has<CanvasFolder>(entity))
					Set(m_Ids, "CanvasFolder", "Color", ToJson(color));
				else // A group that became one because there are only Canvases in it.
					Do("Component.Add", Json::MakeObject({{"Entities", ToJson(m_Ids)}, {"Component", "CanvasFolder"},
											{"Fields", Json::MakeObject({{"Color", ToJson(color)}})}}));
			});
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
			give(s_Click, color);
	}
	rows.Next();
	vec4 shown(now, 1);
	const float cell = rows.Cell(0, 1);
	const Edit edit = ColorField("##folder colour", shown, false, cell);
	give(edit, vec3(shown));
	rows.Next();
	rows.Heading("In It");
	const auto canvases = std::ranges::count_if(
		m_Map->Sheets(), [&](const InterfaceMap::Sheet& sheet) { return Scene().IsInside(sheet.Top, entity); });
	rows.Words(canvases == 0 ? "Nothing yet" : std::format("{} {}", canvases, canvases == 1 ? "Canvas" : "Canvases"));
	const float width = rows.Cell(0, 1);
	if (Button(
			"Take Apart", Icon::Arrange, {.IsFlat = false, .Width = width}, "The folder goes, and its Canvases stay"))
		InterfacePanel::TakeApart(m_Workspace, id);
	rows.Next();
}

// --- what lies on a Canvas ---

void InterfaceDetails::DrawBoxes(Rows& rows)
{
	DrawOpens(rows);
	DrawPosition(rows);
	DrawAnchors(rows);
	DrawLayout(rows);
	DrawStack(rows);
	DrawAppearance(rows);
	DrawLetters(rows);
	DrawFill(rows);
	DrawStroke(rows);
	DrawEffects(rows);
}

void InterfaceDetails::DrawAlign(Rows& rows)
{
	const std::vector<EntityId> ids = m_Ids;
	std::vector<Entity> boxes;
	for (const EntityId id : ids)
		boxes.push_back(Scene().Find(id));
	const bool canMove = std::ranges::none_of(boxes, [&](Entity entity) { return m_Map->RoomOf(entity).IsStack; });
	const float each = std::floor(rows.Width / float(std::size(s_Aligns)));
	for (size_t i = 0; i < std::size(s_Aligns); i++)
	{
		const AlignButton& align = s_Aligns[i];
		const bool isSpread = i >= 6;
		const char* problem = !canMove                     ? s_Decided
							  : isSpread && ids.size() < 3 ? "It takes three or more to spread them"
														   : nullptr;
		ImGui::SetCursorScreenPos({rows.Left + float(i) * each, rows.Y});
		if (Button(std::format("##align {}", align.To).c_str(), align.Look,
				{.IsEnabled = !problem, .Width = each - Pixels(1)},
				problem                        ? std::format("{}\n{}", align.Note, problem)
				: ids.size() == 1 && !isSpread ? std::format("{}: with what it lies in", align.Note)
											   : std::string(align.Note)))
			Hold(s_Click,
				[&] { Do("Interface.Align", Json::MakeObject({{"Entities", ToJson(ids)}, {"To", align.To}})); });
	}
	rows.Next(Rows::s_Row + 2);
}

// Where it lies, or how large it is: two numbers, each in its colour.
void InterfaceDetails::DrawPlace(Rows& rows, bool isSize)
{
	const World& world = Scene();
	const std::vector<EntityId> ids = m_Ids;
	const bool isDecided =
		!isSize && std::ranges::any_of(ids, [&](EntityId id) { return m_Map->RoomOf(world.Find(id)).IsStack; });
	constexpr const char* names[] = {"##x", "##y", "##width", "##height"};
	constexpr const char* hints[] = {"From the left edge of what it lies in", "From the upper edge of what it lies in",
		"How wide it is", "How high it is"};
	ImGui::BeginDisabled(isDecided);
	for (int axis = 0; axis < 2; axis++)
	{
		const int i = axis + (isSize ? 2 : 0);
		const float cell = rows.Cell(axis, 2);
		NumberOfAll(
			ids, names[i], cell,
			{.Low = isSize ? 0 : -1e6, .High = 1e6, .Step = 1, .Axis = s_Axes[i], .Letter = s_Letters[i]},
			isDecided ? s_Decided : hints[i],
			[&](EntityId id)
			{
				const BoxPlace& box = *m_Map->Find(world.Find(id));
				return double(isSize ? box.Size[axis] : box.Low[axis]);
			},
			[&](float value)
			{
				Json entities = Json::MakeArray();
				for (const EntityId id : ids)
				{
					const BoxPlace& box = *m_Map->Find(world.Find(id));
					vec2 numbers = isSize ? box.Size : box.Low;
					// A text that is as wide as its words has to be broken into lines to be of another width.
					if (isSize && axis == 0 && std::abs(numbers.x - value) > 0.005f && FitsWidth(box.Component->Fits))
						WrapText(world.Find(id));
					numbers[axis] = value;
					entities.Append(
						Json::MakeObject({{"Entity", id.ToText()}, {isSize ? "Size" : "Low", ToJson(numbers)}}));
				}
				Do("Interface.Place", Json::MakeObject({{"Entities", std::move(entities)}}));
			});
	}
	ImGui::EndDisabled();
	rows.Next();
}

void InterfaceDetails::DrawPosition(Rows& rows)
{
	const std::vector<EntityId> ids = m_Ids;
	rows.Heading("Position");
	DrawAlign(rows);
	DrawPlace(rows, false);
	NumberOf<Box>(ids, rows.Cell(0, 2), {"##turn", "Box", "Turn", "How far it is turned, to the right"},
		[](const Box& box) { return box.Turn; }, {.Step = 1, .Unit = "°", .Letter = "Turn"});
	rows.Next();
}

void InterfaceDetails::DrawLayout(Rows& rows)
{
	static const std::string fits[] = {
		"Its own size", "As wide as its contents", "As high as its contents", "As large as its contents"};
	const std::vector<EntityId> ids = m_Ids;
	rows.Heading("Layout");
	DrawPlace(rows, true);
	ChoiceOf<Box>(ids, rows.Cell(0, 1),
		{"##fits", "Box", "Fits", "Whether it is as large as its text, or as what stands in it in a row or a column"},
		&Box::Fits, fits);
	rows.Next();
	CheckOf<Box>(
		rows, ids, {"##clips", "Box", "Clips", "What is in it ends at its edges"}, &Box::Clips, "Clip content");
}

// A small Canvas with a place for each anchor. The last row and the last column stretch it.
void InterfaceDetails::DrawAnchors(Rows& rows)
{
	const std::vector<EntityId> ids = m_Ids;
	std::vector<Entity> boxes;
	for (const EntityId id : ids)
		boxes.push_back(Scene().Find(id));
	if (std::ranges::any_of(boxes, [&](Entity entity) { return m_Map->RoomOf(entity).IsStack; }))
		return; // Its row or its column decides where it is, and it holds on to nothing.
	rows.Heading("Anchor Point");
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 at(rows.Left, rows.Y);
	const BoxAnchor now = Scene().TryGet<Box>(boxes.back())->Anchor;
	const bool isSame =
		std::ranges::all_of(boxes, [&](Entity entity) { return Scene().TryGet<Box>(entity)->Anchor == now; });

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
				Hold(s_Click,
					[&]
					{
						Do("Interface.Anchor", Json::MakeObject({{"Entities", ToJson(ids)}, {"Anchor", name},
												   {"KeepPlace", !ImGui::GetIO().KeyShift}}));
					});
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
