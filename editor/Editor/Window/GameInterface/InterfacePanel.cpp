#include "Editor/Window/GameInterface/InterfacePanel.h"

#include "Engine/Interface/TextLines.h"

#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_HeaderHeight = 34, s_SideWidth = 236;
constexpr float s_ToolStep = 30, s_ViewWidth = 48; // In the header: a button, and the menu View.

struct ScreenChoice
{
	const char* Name;
	const char* Note;
	vec2 Size;
	bool HasWholeSteps = false;
};
constexpr ScreenChoice s_Screens[] = {
	{"1920 x 1080", "What most screens are", {1920, 1080}},
	{"1280 x 720", "The same with coarser units", {1280, 720}},
	{"1080 x 1920", "Upright, as a phone is held", {1080, 1920}},
	{"640 x 360", "For pixel art: it grows in whole steps", {640, 360}, true},
	{"320 x 180", "For pixel art with large pixels", {320, 180}, true},
};

struct ShapeChoice
{
	const char* Name;
	const char* Note;
	std::optional<vec2> Shape;
};
const ShapeChoice s_Shapes[] = {
	{"As Designed", "Each Screen at its own size", {}},
	{"16:9", "Most screens", vec2(1920, 1080)},
	{"16:10", "Many laptops, and small computers to hold", vec2(1920, 1200)},
	{"21:9", "Wide screens", vec2(2520, 1080)},
	{"4:3", "Old screens and tablets", vec2(1440, 1080)},
	{"9:16", "A phone held upright", vec2(1080, 1920)},
};

EntityId IdIn(const Json& answer, const char* name = "Entity")
{
	const Json* id = answer.Find(name);
	return id && id->IsString() ? EntityId::Parse(id->AsString()).value_or(EntityId()) : EntityId();
}

} // namespace

InterfacePanel::InterfacePanel(Workspace& workspace)
	: Canvas(workspace, PanelId::GameInterface)
{
}

const InterfacePanel::ToolText& InterfacePanel::TextOfTool(Tool tool)
{
	static constexpr ToolText texts[] = {
		{"Select", Icon::Select, ImGuiKey_V, "Click on something, or drag around it"},
		{"Screen", Icon::Screen, ImGuiKey_S,
			"A menu, or what is seen while one plays: a click asks for its size, a drag gives it one"},
		{"Panel", Icon::Panel, ImGuiKey_R, "An area with round corners"},
		{"Picture", Icon::Picture, ImGuiKey_P, "Shows a texture. They can also be dragged out of the Content Browser"},
		{"Text", Icon::Letters, ImGuiKey_T, "Click where it is to begin, or drag for one that is broken into lines"},
		{"Button", Icon::PushButton, ImGuiKey_B, "Can be clicked, and chosen with the keys or a gamepad"},
		{"Bar", Icon::Bar, ImGuiKey_None, "For health or loading. Scripts set how much of it is filled"},
		{"Row", Icon::Row, ImGuiKey_None, "Puts what is in it side by side"},
		{"Column", Icon::Column, ImGuiKey_None, "Puts what is in it one below the other"},
		{"Box", Icon::Frame, ImGuiKey_None, "Nothing to see: it holds others together"},
	};
	static_assert(std::size(texts) == size_t(Tool::Count));
	return texts[size_t(tool)];
}

// --- what there is ---

void InterfacePanel::Refresh()
{
	if (!std::exchange(m_IsOld, false))
		return;
	Session& session = m_Workspace.Edited;
	TextBook& texts = session.Assets().Kept<TextBook>();
	const World& world = Scene();
	m_Map.emplace(world, texts, m_Shape);
	m_Own.reset();
	if (m_Shape)
		m_Own.emplace(world, texts);
	if (CanEdit())
	{
		std::vector<Entity> selected;
		for (const EntityId id : m_Workspace.Selected())
			if (const Entity entity = world.Find(id); entity != Entity::None)
				selected.push_back(entity);
		for (InterfaceMap::Sheet& sheet : m_Map->Sheets())
			ShowForWork(sheet.Layout, world, session.Hidden(), selected);
	}

	const std::vector<PlacedSheet> before = std::exchange(m_Sheets, {});
	float x = 0;
	for (const InterfaceMap::Sheet& sheet : m_Map->Sheets())
	{
		m_Sheets.push_back({world.IdOf(sheet.Top), {x, 0}, sheet.Room});
		x += sheet.Room.x + std::max(std::round(std::max(sheet.Room.x, sheet.Room.y) * 0.06f), 16.0f);
	}
	// Another scene: one looks at it from the beginning.
	const auto isKept = [&](const PlacedSheet& sheet)
	{ return std::ranges::find(before, sheet.Id, &PlacedSheet::Id) != before.end(); };
	if (std::ranges::none_of(m_Sheets, isKept))
		m_View.IsFramed = false;
}

uint32_t InterfacePanel::NumberOf(EntityId id)
{
	const auto [found, isNew] = m_Numbers.try_emplace(id, uint32_t(m_Ids.size() + 1));
	if (isNew)
		m_Ids.push_back(id);
	return found->second;
}

std::vector<EntityId> InterfacePanel::PickedIds() const
{
	std::vector<EntityId> ids;
	for (const uint32_t number : m_View.Picked)
		if (number != m_View.Active)
			ids.push_back(IdOf(number));
	if (m_View.Active)
		ids.push_back(IdOf(m_View.Active));
	return ids;
}

std::vector<EntityId> InterfacePanel::PickedBoxes() const
{
	std::vector<EntityId> ids = PickedIds();
	std::erase_if(ids,
		[&](EntityId id)
		{
			const Entity entity = Scene().Find(id);
			return entity == Entity::None || !m_Map->Find(entity);
		});
	return ids;
}

std::vector<Entity> InterfacePanel::PickedEntities() const
{
	std::vector<Entity> entities;
	for (const EntityId id : PickedBoxes())
		entities.push_back(Scene().Find(id));
	return entities;
}

void InterfacePanel::Choose(std::vector<EntityId> ids)
{
	std::vector<uint32_t> numbers;
	for (const EntityId id : ids)
		numbers.push_back(NumberOf(id));
	m_View.Active = numbers.empty() ? 0 : numbers.back();
	m_View.Picked = std::move(numbers);
	m_Workspace.Select(std::move(ids));
	m_SelectedThen = m_Workspace.Selected();
	m_IsOld = true; // Something that is not in the game may be seen now.
}

void InterfacePanel::FollowSelection()
{
	std::vector<EntityId> selected = m_Workspace.Selected();
	if (selected != m_SelectedThen || !m_View.Picked.empty())
	{
		m_View.Picked.clear();
		for (const EntityId id : selected)
		{
			const Entity entity = Scene().Find(id);
			if (entity != Entity::None &&
				(m_Map->Find(entity) || std::ranges::find(m_Sheets, id, &PlacedSheet::Id) != m_Sheets.end()))
				m_View.Picked.push_back(NumberOf(id));
		}
		m_View.Active = m_View.Picked.empty() ? 0 : m_View.Picked.back();
	}
	m_SelectedThen = std::move(selected);
}

void InterfacePanel::Draw(Workspace&)
{
	m_IsOld = true;
	Refresh();
	if (HasLostHold())
	{
		Reset();
		if (std::exchange(m_Pulling, Pulling::Nothing) == Pulling::New)
			m_Tool = Tool::Select;
		EndChange(false);
	}
	if (!IsBusy())
		FollowSelection();
	if (!CanEdit())
	{
		m_Tool = Tool::Select;
		m_Written = {};
	}
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	DrawHeader();
	Refresh(); // It may be another shape now.
	const ImVec2 at = ImGui::GetCursorScreenPos(), room = ImGui::GetContentRegionAvail();
	if (room.y > Pixels(20) && room.x > Pixels(40))
	{
		if (m_Sheets.empty())
		{
			Reset();
			m_Changed.clear();
			m_Pulling = Pulling::Nothing;
			DrawNothing();
		}
		else
		{
			const bool hasSide = m_Workspace.Settings().Interface.Side && m_HasRoomForSide;
			const float side = hasSide ? Pixels(s_SideWidth) : 0;
			const std::vector<uint32_t> picked = m_View.Picked;
			const uint32_t active = m_View.Active;
			const std::vector<EntityId> selected = m_Workspace.Selected();
			DrawCanvas({room.x - side, room.y});
			// What somebody clicked here is selected everywhere. If a command selected something else, that counts.
			if ((picked != m_View.Picked || active != m_View.Active) && selected == m_Workspace.Selected())
				Choose(PickedIds());
			if (hasSide)
			{
				ImGui::SetCursorScreenPos({at.x + room.x - side, at.y});
				DrawSide({side, room.y});
			}
		}
	}
	ImGui::PopStyleVar();
	DrawPopups();
	EndNudge();
}

std::optional<Json> InterfacePanel::Do(const char* command, Json arguments, bool isDrag)
{
	std::optional<Json> answer =
		m_Workspace.Run(command, arguments, isDrag ? RunOptions{.MergeKey = m_Workspace.DragKey()} : RunOptions());
	m_IsOld = true;
	Refresh();
	return answer;
}

// --- the header ---

void InterfacePanel::DrawHeader()
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x, height = Pixels(s_HeaderHeight),
				y = at.y + std::floor((height - FieldHeight()) / 2);
	list->AddRectFilled({at.x, at.y + height - 1}, {at.x + width, at.y + height}, s_Colors.Line);
	m_HasRoomForSide = width > Pixels(560);
	float x = at.x + Pixels(6);
	DrawTools(x, y, width - 3 * Pixels(s_ToolStep) - Pixels(s_ViewWidth) - Pixels(16)); // View has the rest in it.
	const float right = at.x + width - Pixels(5);
	DrawView(right, y, right - x);
	ImGui::SetCursorScreenPos({at.x, at.y + height});
	ImGui::Dummy({0, 0}); // Dear ImGui wants something there if nothing follows.
}

void InterfacePanel::DrawTools(float& x, float y, float room)
{
	// On a narrow page those that have no key are in a menu.
	const bool isNarrow = float(Tool::Count) * Pixels(s_ToolStep) + 2 * Pixels(9) > room;
	ImGui::BeginDisabled(!CanEdit());
	for (int i = 0; i < int(Tool::Count); i++)
	{
		const Tool tool = Tool(i);
		const ToolText& text = TextOfTool(tool);
		if (isNarrow && text.Key == ImGuiKey_None)
			continue;
		if (tool == Tool::Panel || tool == Tool::Row)
			x += Pixels(9);
		ImGui::SetCursorScreenPos({x, y});
		const std::string keys = text.Key == ImGuiKey_None ? "" : NameOfKeys(text.Key);
		const char* problem = tool == Tool::Screen ? WhyNoScreen() : nullptr;
		if (Button(std::format("##tool {}", text.Name).c_str(), text.Look,
				{.IsOn = m_Tool == tool, .IsEnabled = !problem, .Width = Pixels(28)},
				std::format("{}\n{}", text.Name, problem ? problem : text.Note), keys.c_str()))
			m_Tool = m_Tool == tool ? Tool::Select : tool;
		x += Pixels(s_ToolStep);
	}
	if (isNarrow)
	{
		ImGui::SetCursorScreenPos({x, y});
		if (Button("##more tools", Icon::Dots, {.IsOn = TextOfTool(m_Tool).Key == ImGuiKey_None, .Width = Pixels(28)},
				"Bars, rows, columns, boxes"))
			ImGui::OpenPopup("more tools");
		x += Pixels(s_ToolStep);
	}
	ImGui::EndDisabled();
	if (!BeginPopupMenu("more tools", {x - Pixels(s_ToolStep), y + FieldHeight() + Pixels(2)}))
		return;
	for (int i = 0; i < int(Tool::Count); i++)
		if (const ToolText& text = TextOfTool(Tool(i));
			text.Key == ImGuiKey_None && ChoiceRow(text.Name, text.Look, m_Tool == Tool(i), text.Note))
		{
			m_Tool = Tool(i);
			ImGui::CloseCurrentPopup();
		}
	EndPopupMenu();
}

const char* InterfacePanel::WhyNoScreen() const
{
	return !CanEdit()                        ? "The game is played. Stop it to change something"
		   : m_Workspace.Edited.OpenPrefab() ? "A prefab begins with one thing only. Close it to make a Screen"
											 : nullptr;
}

// At the right of the header. What finds no room is in the menu View, which therefore is the last to go.
void InterfacePanel::DrawView(float right, float y, float room)
{
	InterfaceSettings& settings = m_Workspace.Settings().Interface;
	const float view = Pixels(s_ViewWidth), switches = 3 * Pixels(s_ToolStep),
				zoom = 2 * Pixels(28) + Pixels(54) + Pixels(10), shape = Pixels(136);
	const bool hasView = view <= room, hasSwitches = view + switches <= room, hasZoom = view + switches + zoom <= room,
			   hasShape = view + switches + zoom + shape <= room;
	float x =
		right - (hasView ? view : 0) - (hasSwitches ? switches : 0) - (hasZoom ? zoom : 0) - (hasShape ? shape : 0);
	const auto menu = [&](const char* label, const char* id, Icon icon, float wide, const char* hint, const auto& fill)
	{
		ImGui::SetCursorScreenPos({x, y});
		if (Button(label, icon, {.Opens = icon != Icon::None, .Width = wide - Pixels(4)}, hint))
			ImGui::OpenPopup(id);
		const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
		x += wide;
		if (BeginPopupMenu(id, {low.x, high.y + Pixels(2)}))
		{
			fill();
			EndPopupMenu();
		}
	};
	const auto button =
		[&](const char* id, Icon icon, bool isOn, bool isQuiet, const char* hint, float wide, bool isEnabled = true)
	{
		ImGui::SetCursorScreenPos({x, y});
		x += wide;
		return Button(
			id, icon, {.IsOn = isOn, .IsEnabled = isEnabled, .IsQuiet = isQuiet, .Width = wide - Pixels(2)}, hint);
	};
	ImGui::BeginDisabled(m_Sheets.empty());
	if (hasShape)
	{
		const auto now = std::ranges::find(s_Shapes, m_Shape, &ShapeChoice::Shape);
		menu(std::format("{}###shape", now == std::end(s_Shapes) ? "Other" : now->Name).c_str(), "shape menu",
			Icon::Screen, shape, "How it looks on screens of another shape", [&] { DrawShapeMenu(); });
	}
	if (hasZoom)
	{
		if (button("##smaller", Icon::Minus, false, false, "Smaller", Pixels(28)))
			ZoomTo(NextZoom(m_View.Zoom, -1), Middle());
		if (button(std::format("{:.0f} %###plain size", m_View.Zoom * 100).c_str(), Icon::None, false, false,
				"How large it is shown. A click: 100 %", Pixels(54)))
			ZoomTo(1, Middle());
		if (button("##larger", Icon::Plus, false, false, "Larger", Pixels(28)))
			ZoomTo(NextZoom(m_View.Zoom, 1), Middle());
		x += Pixels(10);
	}
	if (hasView)
		menu("View", "view menu", Icon::None, view, "", [&] { DrawViewMenu(); });
	if (hasSwitches)
	{
		if (button("##snap to others", Icon::Magnet, settings.Snap, false,
				settings.Snap
					? "Things stop where they are in line with others\nHold Ctrl while dragging to move them freely"
					: "Things move freely\nHold Ctrl while dragging to stop in line with others",
				Pixels(s_ToolStep)))
			settings.Snap = !settings.Snap;
		const bool isGame = settings.Ground == PaperGround::Game;
		if (button("##game behind", Icon::Camera, isGame, true, "Show what the game's camera sees behind it",
				Pixels(s_ToolStep)))
			settings.Ground = isGame ? PaperGround::Dark : PaperGround::Game;
		if (button("##numbers", Icon::Drawer, settings.Side && m_HasRoomForSide, true,
				m_HasRoomForSide ? "Show the numbers of what is selected"
								 : "The numbers of what is selected\nThis page is too narrow for them",
				Pixels(s_ToolStep), m_HasRoomForSide))
			settings.Side = !settings.Side;
	}
	ImGui::EndDisabled();
}

void InterfacePanel::DrawShapeMenu()
{
	for (const ShapeChoice& choice : s_Shapes)
		if (ChoiceRow(choice.Name, Icon::Screen, m_Shape == choice.Shape, choice.Note))
		{
			m_Shape = choice.Shape;
			m_View.IsFramed = false;
			m_IsOld = true;
			ImGui::CloseCurrentPopup();
		}
}

void InterfacePanel::DrawViewMenu()
{
	Preferences& settings = m_Workspace.Settings();
	if (MenuItem("Frame All", Icon::FrameAll, "Home"))
		Frame(true);
	if (MenuItem("Frame Selected", Icon::Target, "F", false, !m_View.Picked.empty()))
		Frame(false);
	if (BeginMenu("Shape of the Screens", Icon::Screen)) // On a narrow page it is nowhere else.
	{
		DrawShapeMenu();
		EndMenu();
	}
	ImGui::Separator();
	MenuHeading("Behind the Screens");
	const auto ground = [&](const char* name, Icon icon, PaperGround which)
	{
		if (MenuItem(name, icon, nullptr, settings.Interface.Ground == which))
			settings.Interface.Ground = which;
	};
	ground("The Game", Icon::Camera, PaperGround::Game);
	ground("Dark", Icon::Moon, PaperGround::Dark);
	ground("Light", Icon::Sun, PaperGround::Light);
	ImGui::Separator();
	const auto turn = [](const char* name, Icon icon, bool& isOn)
	{
		if (MenuItem(name, icon, nullptr, isOn))
			isOn = !isOn;
	};
	turn("Snap to Others", Icon::Magnet, settings.Interface.Snap);
	turn("Minimap", Icon::Map, settings.Canvas.Minimap);
	if (MenuItem("Numbers", Icon::Drawer, nullptr, settings.Interface.Side, m_HasRoomForSide))
		settings.Interface.Side = !settings.Interface.Side;
	if (!m_HasRoomForSide)
		Hint("This page is too narrow for them");
}

void InterfacePanel::DrawNothing()
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_CanvasGround);
	ImGui::BeginChild("nothing", ImGui::GetContentRegionAvail());
	ImGui::PopStyleColor();
	const float width = Pixels(150);
	const char* problem = WhyNoScreen();
	EmptyNote(Icon::Screen,
		m_Workspace.Edited.OpenPrefab() ? "Nothing of this prefab is seen on the screen"
										: "This scene shows nothing on the screen yet",
		"Menus, health bars and texts lie on a Screen, over what the camera sees", width);
	if (Button("New Screen", Icon::Plus, {.IsEnabled = !problem, .IsFlat = false, .Opens = true, .Width = width},
			problem ? problem : "The sheet that everything else is put on"))
		Open(Menu::NewScreen, {ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + Pixels(2)});
	const ImVec2 low = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
	if (ImGui::BeginDragDropTargetCustom({low, {low.x + size.x, low.y + size.y}}, ImGui::GetID("drop")))
	{
		DropOnNothing();
		ImGui::EndDragDropTarget();
	}
	ImGui::EndChild();
}

// --- the menus ---

void InterfacePanel::Open(Menu menu, ImVec2 at)
{
	m_ToOpen = menu;
	m_MenuAt = at;
}

void InterfacePanel::DrawPopups()
{
	constexpr std::array ids = {"", "add to screen", "boxes", "screen", "new screen"};
	if (const Menu menu = std::exchange(m_ToOpen, Menu::None); menu != Menu::None)
		ImGui::OpenPopup(ids[size_t(menu)]);
	const auto draw = [&](Menu menu, bool isThere, const auto& fill)
	{
		if (!BeginPopupMenu(ids[size_t(menu)], m_MenuAt))
			return;
		if (isThere)
			fill();
		else
			ImGui::CloseCurrentPopup();
		EndPopupMenu();
	};
	draw(Menu::Add, CanEdit(), [&] { DrawAddMenu(); });
	draw(Menu::Boxes, !PickedBoxes().empty(), [&] { DrawBoxesMenu(); });
	draw(Menu::Screen, m_View.Active != 0, [&] { DrawScreenMenu(); });
	draw(Menu::NewScreen, CanEdit(), [&] { DrawNewScreens(); });
}

void InterfacePanel::DrawNewScreens()
{
	for (const ScreenChoice& choice : s_Screens)
		if (ChoiceRow(choice.Name, Icon::Screen, false, choice.Note))
		{
			MakeScreen(choice.Size, choice.HasWholeSteps);
			ImGui::CloseCurrentPopup();
		}
}

void InterfacePanel::DrawAddMenu()
{
	const bool isOnSheet = SheetAt(m_PutAt).has_value();
	for (int i = int(Tool::Panel); i < int(Tool::Count); i++)
	{
		const ToolText& text = TextOfTool(Tool(i));
		if (Tool(i) == Tool::Row)
			ImGui::Separator();
		if (MenuItem(text.Name, text.Look, nullptr, false, isOnSheet))
			MakeAt(Tool(i), m_PutAt);
		if (!isOnSheet)
			Hint("Click on a Screen with the right button: only what lies there is seen in the game");
	}
	ImGui::Separator();
	const char* problem = WhyNoScreen();
	if (BeginMenu("New Screen", Icon::Screen, !problem))
	{
		DrawNewScreens();
		EndMenu();
	}
	else if (problem)
		Hint(problem);
	if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, !m_Copied.empty()))
		PasteAt(m_PutAt);
	ImGui::Separator();
	if (MenuItem("Frame All", Icon::FrameAll, "Home"))
		Frame(true);
}

void InterfacePanel::DrawScreenMenu()
{
	const EntityId id = IdOf(m_View.Active);
	const Entity entity = Scene().Find(id);
	const Screen* screen = entity == Entity::None ? nullptr : Scene().TryGet<Screen>(entity);
	if (!screen)
		return;
	const bool canEdit = CanEdit();
	if (MenuItem("Frame", Icon::Target, "F"))
		Frame(false);
	if (MenuItem("Rename", Icon::Rename, "F2", false, canEdit))
		OpenRename();
	if (MenuItem("Shown", Icon::Eye, nullptr, screen->IsShown, canEdit))
		Do("Component.Set", Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", "Screen"},
								{"Values", Json::MakeObject({{"IsShown", !screen->IsShown}})}}));
	Hint("Whether it is seen when the game begins. Scripts can change it");
	ImGui::Separator();
	if (MenuItem("Duplicate", Icon::Duplicate, "Ctrl+D", false, canEdit))
		Duplicate();
	if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, canEdit && !m_Copied.empty()))
		PasteInto({.Parent = id});
	if (MenuItem("Delete", Icon::Trash, "Del", false, canEdit))
		Remove(false);
}

void InterfacePanel::DrawBoxesMenu()
{
	const std::vector<EntityId> ids = PickedBoxes();
	const Entity entity = Scene().Find(ids.back());
	const bool canEdit = CanEdit(), isOne = ids.size() == 1;
	const EntityId label = isOne ? LabelOf(entity) : EntityId();
	if (label && MenuItem("Edit Text", Icon::Letters, "Double-click", false, canEdit))
		EditText(label);
	if (MenuItem("Rename", Icon::Rename, "F2", false, canEdit))
		OpenRename();
	if (MenuItem("Duplicate", Icon::Duplicate, "Ctrl+D", false, canEdit))
		DuplicateAside();
	if (MenuItem("Cut", Icon::Cut, "Ctrl+X", false, canEdit))
		Cut();
	if (MenuItem("Copy", Icon::Copy, "Ctrl+C", false, canEdit))
		Copy();
	if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, canEdit && !m_Copied.empty()))
		PasteInto(TargetForPaste());
	if (MenuItem("Paste Inside", Icon::Paste, nullptr, false, canEdit && isOne && !m_Copied.empty()))
		PasteInto({.Parent = ids.back()});
	ImGui::Separator();
	if (BeginMenu("Order", Icon::Layers, canEdit))
	{
		if (MenuItem("To the Front", Icon::None, "Shift+]"))
			Order(1, true);
		if (MenuItem("Forward", Icon::None, "]"))
			Order(1);
		if (MenuItem("Backward", Icon::None, "["))
			Order(-1);
		if (MenuItem("To the Back", Icon::None, "Shift+["))
			Order(-1, true);
		EndMenu();
	}
	if (BeginMenu("Put Into", Icon::Frame, canEdit))
	{
		for (const Tool tool : {Tool::Row, Tool::Column, Tool::Panel, Tool::Box})
			if (MenuItem(std::format("A New {}", TextOfTool(tool).Name).c_str(), TextOfTool(tool).Look,
					tool == Tool::Box ? "Ctrl+G" : nullptr))
				Wrap(TextOfTool(tool).Name);
		EndMenu();
	}
	if (MenuItem("Select What It Lies In", Icon::Parent, "Shift+Enter"))
		PickParent();
	ImGui::Separator();
	if (MenuItem("Delete", Icon::Trash, "Del", false, canEdit))
		Remove(false);
}

// --- what is done ---

void InterfacePanel::MakeScreen(vec2 size, bool hasWholeSteps)
{
	const std::optional<Json> made =
		Do("Interface.Create", Json::MakeObject({{"Kind", "Screen"}, {"Size", ToJson(size)}}), true);
	if (!made)
		return;
	const EntityId id = IdIn(*made);
	if (hasWholeSteps)
		Do("Component.Set",
			Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", "Screen"},
				{"Values", Json::MakeObject({{"HasWholeSteps", true}})}}),
			true);
	m_Workspace.EndDrag();
	m_Tool = Tool::Select;
	Choose({id});
	m_View.WantsPicked = m_Sheets.size() > 1;
}

EntityId InterfacePanel::Make(
	Tool tool, size_t sheet, EntityId parent, int index, vec2 low, std::optional<vec2> size, AssetId texture)
{
	Json arguments = Json::MakeObject(
		{{"Kind", TextOfTool(tool).Name}, {"Parent", parent.ToText()}, {"Index", index}, {"Texture", ToJson(texture)}});
	if (size)
		arguments.Set("Size", ToJson(*size));
	const std::optional<Json> made = Do("Interface.Create", std::move(arguments), true);
	m_Tool = Tool::Select;
	if (!made)
		return {};
	const EntityId id = IdIn(*made);
	// Where it is to be is known on the canvas, which may show another shape.
	if (const std::optional<BoxSpot> spot = m_Map->SpotOf(Scene().Find(id)); spot && sheet < m_Sheets.size())
		Send({{id, {low, spot->Size}}});
	Choose({id});
	if (!m_Map->RoomOf(Scene().Find(id)).IsStack) // It holds on to what is near where it is, not where it came.
		AnchorByPlace(id);
	if (tool == Tool::Text)
		EditText(id);
	return id;
}

void InterfacePanel::AnchorByPlace(EntityId id)
{
	const Entity entity = Scene().Find(id);
	const InterfaceMap& own = m_Own ? *m_Own : *m_Map;
	const BoxPlace& place = *own.Find(entity);
	const BoxAnchor anchor = AnchorFor(own.RoomOf(entity).Size, place.Low, place.Size);
	Do("Interface.Anchor", Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Anchor", ToJson(anchor)}}),
		true);
}

void InterfacePanel::MakeAt(Tool tool, vec2 paper, AssetId texture, const Target* into)
{
	const std::optional<size_t> sheet = SheetAt(paper);
	if (!sheet)
		return;
	const vec2 point = glm::round(OnSheet(*sheet, paper));
	const Target target = into ? *into : TargetAt(*sheet, point, {});
	const EntityId made = Make(tool, *sheet, target.Parent, target.Slot ? target.Slot->Index : -1, point, {}, texture);
	// In the middle of the pointer, except for texts: those begin where one clicked.
	if (made && !target.Slot && tool != Tool::Text)
	{
		const vec2 size = m_Map->SpotOf(Scene().Find(made))->Size;
		Send({{made, {glm::round(point - size / 2.0f), size}}});
		AnchorByPlace(made);
	}
	m_Workspace.EndDrag();
}

void InterfacePanel::Send(const std::vector<std::pair<EntityId, BoxSpot>>& spots)
{
	const World& world = Scene();
	const InterfaceMap& own = m_Own ? *m_Own : *m_Map;
	Json entities = Json::MakeArray();
	for (const auto& [id, wanted] : spots)
	{
		const Entity entity = world.Find(id);
		const std::optional<BoxSpot> now = own.SpotOf(entity), shown = m_Map->SpotOf(entity);
		if (!now || !shown)
			continue;
		// On a screen of another shape it goes as far, and grows as much, as at the size it is made for.
		const BoxSpot spot{now->Low + wanted.Low - shown->Low, now->Size + wanted.Size - shown->Size};
		Json one = Json::MakeObject({{"Entity", id.ToText()}});
		if (!own.RoomOf(entity).IsStack)
			one.Set("Low", ToJson(spot.Low));
		if (glm::any(glm::greaterThan(glm::abs(spot.Size - now->Size), vec2(1e-3f))))
			one.Set("Size", ToJson(glm::max(spot.Size, vec2(0))));
		entities.Append(std::move(one));
	}
	Do("Interface.Place", Json::MakeObject({{"Entities", std::move(entities)}, {"OnScreen", true}}), true);
}

void InterfacePanel::Order(int by, bool isAll, bool isHeld)
{
	const World& world = Scene();
	const std::vector<Entity> picked = PickedEntities();
	if (picked.empty() || !CanEdit())
		return;
	const Entity parent = world.ParentOf(picked.back());
	std::vector<EntityId> moved; // In the order they have now.
	int before = 0, others = 0;  // How many stand before the first of them, or before the last if they go forward.
	for (const Entity sibling : world.ChildrenOf(parent))
		if (std::ranges::find(picked, sibling) != picked.end())
		{
			if (by > 0 || moved.empty())
				before = others;
			moved.push_back(world.IdOf(sibling));
		}
		else
			others++;
	const int index = std::clamp(isAll ? by * others : before + by, 0, others);
	Do("Entity.Reparent",
		Json::MakeObject({{"Entities", ToJson(moved)},
			{"Parent", ToJson(parent == Entity::None ? EntityId() : world.IdOf(parent))}, {"Index", index}}),
		isHeld);
}

void InterfacePanel::Wrap(const char* kind)
{
	const std::optional<Json> made =
		Do("Interface.Wrap", Json::MakeObject({{"Entities", ToJson(PickedBoxes())}, {"Kind", kind}}));
	if (made)
		Choose({IdIn(*made)});
}

EntityId InterfacePanel::LabelOf(Entity entity) const
{
	const World& world = Scene();
	if (world.Has<Label>(entity))
		return world.IdOf(entity);
	for (const Entity child : world.ChildrenOf(entity))
		if (world.Has<Label>(child))
			return world.Has<Engine::Button>(entity) || world.ChildrenOf(entity).size() == 1 ? world.IdOf(child)
																							 : EntityId();
	return {};
}

void InterfacePanel::EditText(EntityId label)
{
	m_Written = label;
	m_StartsWords = true;
	m_WordPictures = 0;
}

// Below the text, which changes with every letter.
void InterfacePanel::DrawTextField()
{
	const Entity entity = Scene().Find(m_Written);
	const Label* label = entity == Entity::None ? nullptr : Scene().TryGet<Label>(entity);
	const BoxPlace* place = label ? m_Map->Find(entity) : nullptr;
	const size_t sheet = place ? SheetOf(m_Written) : m_Sheets.size();
	if (sheet == m_Sheets.size())
	{
		m_Written = {};
		return;
	}
	if (m_StartsWords)
		m_Words = m_WordsBefore = label->Text;
	ImVec2 low(FLT_MAX, FLT_MAX), high(-FLT_MAX, -FLT_MAX);
	for (const vec2 corner : {vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(1, 1)})
	{
		const ImVec2 at = ToScreen(sheet, place->Place(corner * place->Size));
		low = ImMin(low, at);
		high = ImMax(high, at);
	}
	const auto lines = 1 + std::ranges::count(m_Words, '\n');
	const ImVec2 size(std::clamp(high.x - low.x, Pixels(220), Pixels(420)),
		ImGui::GetTextLineHeight() * float(std::min<ptrdiff_t>(lines, 6)) + 2 * ImGui::GetStyle().FramePadding.y +
			Pixels(2));
	const float most = m_Paper.High.x - size.x - Pixels(8), lowest = m_Paper.High.y - size.y - Pixels(8);
	const ImVec2 at(std::floor(std::clamp(low.x, m_Paper.Low.x + Pixels(8), std::max(most, m_Paper.Low.x + Pixels(8)))),
		std::floor(
			std::clamp(high.y + Pixels(8), m_Paper.Low.y + Pixels(8), std::max(lowest, m_Paper.Low.y + Pixels(8)))));
	m_OnTop.push_back({at.x, at.y, at.x + size.x, at.y + size.y});
	ImGui::SetCursorScreenPos(at);
	if (m_StartsWords && !ImGui::IsMouseDown(0)) // The click that asked for it is over.
	{
		ImGui::SetKeyboardFocusHere();
		m_StartsWords = false;
	}
	ImGui::PushStyleColor(ImGuiCol_FrameBg, s_Colors.Well);
	ImGui::PushStyleColor(ImGuiCol_Border, s_Colors.Accent);
	ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, std::max(1.0f, std::round(ThemeScale())));
	const bool isTaken = ImGui::InputTextMultiline(
		"##words", &m_Words, size, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CtrlEnterForNewLine);
	if (ImGui::IsItemActivated()) // Of a field with several lines the library's flag for that is ignored.
		if (ImGuiInputTextState* state = ImGui::GetInputTextState(ImGui::GetItemID()))
			state->SelectAll();
	ImGui::PopStyleVar();
	ImGui::PopStyleColor(2);
	const bool hasEnded = ImGui::IsItemDeactivated(), isActive = ImGui::IsItemActive(),
			   isBack = hasEnded && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	if (isBack)
		m_Words = m_WordsBefore;
	if (m_Words != label->Text)
		Do("Component.Set",
			Json::MakeObject({{"Entities", Json::MakeArray({m_Written.ToText()})}, {"Component", "Label"},
				{"Values", Json::MakeObject({{"Text", m_Words}})}}),
			true);
	if (isTaken || hasEnded || (!m_StartsWords && !isActive && ++m_WordPictures > 4))
	{
		m_Written = {};
		m_Workspace.EndDrag();
	}
}

} // namespace Engine::Editor::Ui
