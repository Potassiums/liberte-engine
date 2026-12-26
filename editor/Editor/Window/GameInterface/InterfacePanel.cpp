#include "Editor/Window/GameInterface/InterfacePanel.h"

#include "Editor/Window/PrefabParts.h"
#include "Engine/Interface/TextLines.h"

#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_OutlineWidth = 204, s_SideWidth = 248;
constexpr float s_LeastPaper = 300; // So wide the paper stays, or what is beside it goes.

struct SizeChoice
{
	const char* Name;
	const char* Note;
	vec2 Size;
	bool HasWholeSteps = false;
};
constexpr SizeChoice s_Sizes[] = {
	{"1920 x 1080", "What most screens are", {1920, 1080}},
	{"1280 x 720", "The same with coarser units", {1280, 720}},
	{"1080 x 1920", "Upright, as a phone is held", {1080, 1920}},
	{"640 x 360", "For pixel art: it grows in whole steps", {640, 360}, true},
	{"320 x 180", "For pixel art with large pixels", {320, 180}, true},
};

EntityId IdIn(const Json& answer, const char* name = "Entity")
{
	const Json* id = answer.Find(name);
	return id && id->IsString() ? EntityId::Parse(id->AsString()).value_or(EntityId()) : EntityId();
}

} // namespace

InterfacePanel::InterfacePanel(Workspace& workspace)
	: Canvas(workspace, PanelId::GameInterface),
	  m_Outline({.OpenMenu = [this](ImVec2 at) { return OpenMenuInOutline(at); },
		  .OpenNew = [this](ImVec2 at) { Open(Menu::NewCanvas, at); },
		  .Frame =
			  [this]
		  {
			  if (m_Map && !m_Sheets.empty())
			  {
				  FollowSelection();
				  Frame(false);
			  }
		  }})
{
}

const InterfacePanel::ToolText& InterfacePanel::TextOfTool(Tool tool)
{
	static constexpr ToolText texts[] = {
		{"Select", Icon::Select, ImGuiKey_V, "Click on something, or drag around it"},
		{"Canvas", Icon::Screen, ImGuiKey_S,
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
	m_Parts.emplace(world);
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
		m_Map->LeaveOut([&](Entity top) { return IsHiddenForWork(world, session.Hidden(), top); });
		for (InterfaceMap::Sheet& sheet : m_Map->Sheets())
			ShowForWork(sheet.Layout, world, session.Hidden(), selected);
	}

	const std::vector<PlacedSheet> before = std::exchange(m_Sheets, {});
	for (const InterfaceMap::Sheet& sheet : m_Map->Sheets())
		m_Sheets.push_back({world.IdOf(sheet.Top), sheet.Corner, sheet.Room});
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
			if (entity != Entity::None && (m_Map->Find(entity) || m_Parts->IsFolder(entity) ||
											  std::ranges::find(m_Sheets, id, &PlacedSheet::Id) != m_Sheets.end()))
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
	if (!CanEdit())
	{
		m_Tool = Tool::Select;
		m_Written = {};
	}
	const InterfaceSettings& settings = m_Workspace.Settings().Interface;
	const ImVec2 at = ImGui::GetCursorScreenPos(), room = ImGui::GetContentRegionAvail();
	m_HasRoomForSide = room.x > Pixels(s_SideWidth + s_LeastPaper);
	const bool hasSide = settings.Side && m_HasRoomForSide && !m_Sheets.empty();
	const float side = hasSide ? Pixels(s_SideWidth) : 0;
	m_HasRoomForOutline = room.x - side > Pixels(s_OutlineWidth + s_LeastPaper);
	m_HasOutline = settings.Outline && m_HasRoomForOutline && !m_Parts->Tops().empty();
	const float outline = m_HasOutline ? Pixels(s_OutlineWidth) : 0;
	if (room.y > Pixels(20) && room.x > Pixels(40))
	{
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
		if (m_HasOutline)
		{
			ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Panel);
			if (ImGui::BeginChild("outline", {outline - 1, room.y}, 0, ImGuiWindowFlags_NoScrollbar))
			{
				ImGui::PopStyleVar();
				m_Outline.Draw(m_Workspace);
				ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
			}
			ImGui::EndChild();
			ImGui::PopStyleColor();
			ImGui::GetWindowDrawList()->AddRectFilled(
				{at.x + outline - 1, at.y}, {at.x + outline, at.y + room.y}, s_Colors.Shell);
			m_IsOld = true; // Somebody may have done something there.
			Refresh();
		}
		if (!IsBusy())
			FollowSelection();
		ImGui::SetCursorScreenPos({at.x + outline, at.y});
		DrawPaper({room.x - outline - side, room.y});
		if (hasSide && !m_Sheets.empty())
		{
			ImGui::SetCursorScreenPos({at.x + room.x - side, at.y});
			DrawSide({side, room.y});
		}
		ImGui::PopStyleVar();
	}
	if (m_Workspace.WantsToRename && !m_HasOutline)
		DrawRename();
	DrawPopups();
	EndNudge();
	if (const std::function<void()> later = std::exchange(m_Later, nullptr))
		later();
}

void InterfacePanel::DrawPaper(ImVec2 size)
{
	if (m_Sheets.empty())
	{
		Reset();
		m_Changed.clear();
		m_MovedSheets.clear();
		m_Pulling = Pulling::Nothing;
		m_BarLow = m_BarHigh = {};
		return DrawNothing();
	}
	const std::vector<uint32_t> picked = m_View.Picked;
	const uint32_t active = m_View.Active;
	const std::vector<EntityId> selected = m_Workspace.Selected();
	DrawCanvas(size);
	// What somebody clicked here is selected everywhere. If a command selected something else, that counts.
	if ((picked != m_View.Picked || active != m_View.Active) && selected == m_Workspace.Selected())
		Choose(PickedIds());
}

bool InterfacePanel::OpenMenuInOutline(ImVec2 at)
{
	FollowSelection();
	const Entity active = EntityOf(m_View.Active);
	if (active == Entity::None)
		return false;
	Open(m_Map->Find(active) ? Menu::Boxes : m_Parts->IsFolder(active) ? Menu::Folder : Menu::Canvas, at);
	return true;
}

std::optional<Json> InterfacePanel::Do(const char* command, Json arguments, bool isDrag)
{
	std::optional<Json> answer =
		m_Workspace.Run(command, arguments, isDrag ? RunOptions{.MergeKey = m_Workspace.DragKey()} : RunOptions());
	m_IsOld = true;
	Refresh();
	return answer;
}

void InterfacePanel::DrawNothing()
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_CanvasGround);
	ImGui::BeginChild("nothing", ImGui::GetContentRegionAvail());
	ImGui::PopStyleColor();
	const float width = Pixels(150);
	const char* problem = WhyNoCanvas();
	if (m_Parts->Canvases() > 0)
		EmptyNote(Icon::EyeOff, "Every Canvas is hidden", "The eyes in the list at the left show them again");
	else
	{
		EmptyNote(Icon::Screen,
			m_Workspace.Edited.OpenPrefab() ? "Nothing of this prefab is seen on the screen"
											: "This scene shows nothing on the screen yet",
			"Menus, health bars and texts lie on a Canvas, over what the camera sees", width);
		if (Button("New Canvas", Icon::Plus, {.IsEnabled = !problem, .IsFlat = false, .Opens = true, .Width = width},
				problem ? problem : "The sheet that everything else is put on"))
			Open(Menu::NewCanvas, {ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + Pixels(2)});
	}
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
	m_NewCanvasAt.reset();
}

void InterfacePanel::DrawPopups()
{
	constexpr std::array ids = {"", "add to canvas", "boxes", "canvas menu", "new canvas", "folder menu", "rename"};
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
	draw(Menu::Canvas, m_View.Active != 0, [&] { DrawSheetMenu(); });
	draw(Menu::NewCanvas, CanEdit(), [&] { DrawNewMenu(); });
	draw(Menu::Folder, m_View.Active != 0, [&] { DrawFolderMenu(); });
	draw(Menu::Rename, CanEdit() && Scene().Find(m_Renamed) != Entity::None,
		[&]
		{
			ImGui::SetNextItemWidth(Pixels(200));
			if (ImGui::IsWindowAppearing())
				ImGui::SetKeyboardFocusHere();
			if (!ImGui::InputText(
					"##name", &m_NewName, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll))
				return;
			Do("Entity.Rename", Json::MakeObject({{"Entity", m_Renamed.ToText()}, {"Name", m_NewName}}));
			ImGui::CloseCurrentPopup();
		});
}

// The outliner does it where there is one.
void InterfacePanel::DrawRename()
{
	const std::vector<EntityId> selected = m_Workspace.Selected();
	const Entity entity = selected.empty() ? Entity::None : Scene().Find(selected.back());
	if (entity == Entity::None || !m_Parts->Contains(entity))
		return;
	m_Workspace.WantsToRename = false;
	m_Renamed = selected.back();
	m_NewName = Scene().NameOf(entity);
	ImVec2 at(Middle().x - Pixels(100), m_Paper.Low.y + Pixels(48));
	if (const size_t sheet = SheetOf(m_Renamed); sheet < m_Sheets.size() && !m_Map->Find(entity)) // Over its title.
	{
		const ImVec2 title = ToScreen(sheet, vec2(0));
		at = {std::clamp(title.x, m_Paper.Low.x, std::max(m_Paper.Low.x, m_Paper.High.x - Pixels(220))),
			std::clamp(title.y - Pixels(40), m_Paper.Low.y, m_Paper.High.y)};
	}
	Open(Menu::Rename, at);
}

void InterfacePanel::DrawNewCanvases()
{
	for (const SizeChoice& choice : s_Sizes)
		if (ChoiceRow(choice.Name, Icon::Screen, false, choice.Note))
		{
			MakeCanvas(choice.Size, choice.HasWholeSteps,
				m_NewCanvasAt && IsClear(*m_NewCanvasAt, choice.Size) ? m_NewCanvasAt : std::nullopt);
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
			Hint("Click on a Canvas with the right button: only what lies there is seen in the game");
	}
	ImGui::Separator();
	const char* problem = WhyNoCanvas();
	if (BeginMenu("New Canvas", Icon::Screen, !problem))
	{
		m_NewCanvasAt = m_PutAt;
		DrawNewCanvases();
		EndMenu();
	}
	else if (problem)
		Hint(problem);
	if (MenuItem("New Folder", Icon::Folder, nullptr, false, !problem))
	{
		m_View.Pick(0);
		MakeFolder();
	}
	Hint(problem ? problem : "To keep several Canvases together");
	if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, !m_Copied.empty()))
		PasteAt(m_PutAt);
	ImGui::Separator();
	if (MenuItem("Frame All", Icon::FrameAll, "Home"))
		Frame(true);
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
	if (std::function<void()> chosen = PrefabMenu(m_Workspace))
		m_Later = std::move(chosen);
	ImGui::Separator();
	if (MenuItem("Delete", Icon::Trash, "Del", false, canEdit))
		Remove(false);
}

// --- what is done ---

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
	// Where it is to be is known on the paper, which may show another shape.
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
	Do("Interface.Place", Json::MakeObject({{"Entities", std::move(entities)}, {"OnCanvas", true}}), true);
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
