// The Canvases themselves on the paper of the Interface page, and the folders around them: where they lie, how they are
// moved and sized, and what is done with whole ones.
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

constexpr float s_LabelPoints = 22;
constexpr float s_SnapPoints = 6;
constexpr float s_LeastSize = 16, s_MostSize = 16384; // As the command allows them.

} // namespace

// --- what there is ---

BoxSpot InterfacePanel::FrameOf(std::span<const PlacedSheet> sheets)
{
	vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
	for (const PlacedSheet& sheet : sheets)
	{
		low = glm::min(low, sheet.Corner);
		high = glm::max(high, sheet.Corner + sheet.Room);
	}
	return {low, high - low};
}

bool InterfacePanel::MovesSheets() const
{
	const Entity active = EntityOf(m_View.Active);
	return active != Entity::None && (m_Parts->IsFolder(active) || Scene().Has<Engine::Canvas>(active));
}

std::vector<size_t> InterfacePanel::SheetsIn(EntityId id) const
{
	const World& world = Scene();
	const Entity entity = world.Find(id);
	std::vector<size_t> found;
	for (size_t i = 0; i < m_Sheets.size() && entity != Entity::None; i++)
	{
		const Entity top = world.Find(m_Sheets[i].Id);
		if (top == entity || (m_Parts->IsFolder(entity) && world.IsInside(top, entity)))
			if (world.Has<Engine::Canvas>(top))
				found.push_back(i);
	}
	return found;
}

std::vector<size_t> InterfacePanel::PickedSheets() const
{
	std::vector<size_t> found;
	for (const EntityId id : PickedIds())
		for (const size_t sheet : SheetsIn(id))
			if (std::ranges::find(found, sheet) == found.end())
				found.push_back(sheet);
	return found;
}

std::vector<EntityId> InterfacePanel::PickedOnPaper() const
{
	std::vector<EntityId> ids = PickedIds();
	std::erase_if(ids,
		[&](EntityId id)
		{
			const Entity entity = Scene().Find(id);
			return entity == Entity::None || !(m_Parts->IsFolder(entity) || Scene().Has<Engine::Canvas>(entity));
		});
	return ids;
}

std::optional<InterfacePanel::Around> InterfacePanel::AroundSheet() const
{
	const EntityId id = IdOf(m_View.Active);
	const size_t sheet = SheetOf(id);
	if (m_View.Picked.size() != 1 || m_Shape || sheet == m_Sheets.size() ||
		!Scene().Has<Engine::Canvas>(Scene().Find(id)))
		return {};
	return Around{sheet, {}, m_Sheets[sheet].Room};
}

std::optional<InterfacePanel::Around> InterfacePanel::AroundAll() const
{
	const std::optional<Around> boxes = AroundPicked();
	return boxes ? boxes : AroundSheet();
}

// Around what they hold, wherever that lies. The outer ones come first.
void InterfacePanel::PlaceFolders()
{
	m_Folders.clear();
	const World& world = Scene();
	const auto place = [&](const auto& self, Entity folder) -> bool
	{
		const size_t index = m_Folders.size();
		m_Folders.push_back({.Id = world.IdOf(folder)});
		ImVec2 low(FLT_MAX, FLT_MAX), high(-FLT_MAX, -FLT_MAX);
		float room = 0;
		const auto look = [&](const auto& again, Entity parent) -> void
		{
			for (const Entity child : world.ChildrenOf(parent))
			{
				const size_t inner = m_Folders.size();
				if (m_Parts->IsFolder(child))
				{
					if (self(self, child))
					{
						const PlacedFolder& other = m_Folders[inner];
						low = ImMin(low, {other.Low.x, other.Low.y - Pixels(s_LabelPoints)});
						high = ImMax(high, other.High);
						m_Folders[index].Canvases += other.Canvases;
					}
					continue;
				}
				const auto sheet = std::ranges::find(m_Sheets, world.IdOf(child), &PlacedSheet::Id);
				if (sheet != m_Sheets.end())
				{
					const size_t i = size_t(sheet - m_Sheets.begin());
					const ImVec2 corner = ToScreen(i, vec2(0));
					low = ImMin(low, {corner.x, corner.y - Pixels(s_TitlePoints)});
					high = ImMax(high, ToScreen(i, sheet->Room));
					room = std::max(room, GapFor(sheet->Room));
					m_Folders[index].Canvases++;
				}
				again(again, child);
			}
		};
		look(look, folder);
		if (low.x > high.x) // Nothing of it can be seen.
		{
			m_Folders.resize(index);
			return false;
		}
		const float around = std::max(Pixels(8), std::round(room * 0.35f * m_Paper.Unit));
		PlacedFolder& made = m_Folders[index];
		made.Low = {std::round(low.x - around), std::round(low.y - around + Pixels(4))};
		made.High = {std::round(high.x + around), std::round(high.y + around)};
		const float words = TextWidth(world.NameOf(folder)) + Pixels(34);
		made.Label = std::min(words, std::max(made.High.x - made.Low.x, Pixels(60)));
		return true;
	};
	for (const Entity top : m_Parts->Tops())
		if (m_Parts->IsFolder(top))
			place(place, top);
}

std::optional<EntityId> InterfacePanel::FolderAt(ImVec2 screen) const
{
	for (auto folder = m_Folders.rbegin(); folder != m_Folders.rend(); ++folder)
		if (IsInside(screen, {folder->Low.x, folder->Low.y - Pixels(s_LabelPoints)},
				{folder->Low.x + folder->Label, folder->Low.y}))
			return folder->Id;
	return {};
}

ImU32 InterfacePanel::ColorOfFolder(Entity folder) const
{
	const CanvasFolder* own = Scene().TryGet<CanvasFolder>(folder);
	return ColorOnScreen((own ? *own : CanvasFolder()).Color);
}

// --- how it looks ---

// Below the Canvases.
void InterfacePanel::DrawFolders()
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const World& world = Scene();
	for (const PlacedFolder& folder : m_Folders)
	{
		const Entity entity = world.Find(folder.Id);
		if (entity == Entity::None)
			continue;
		const uint32_t number = NumberOf(folder.Id);
		const bool isPicked = m_View.IsPicked(number), isHot = m_Hot == number;
		const ImU32 color = ColorOfFolder(entity),
					ink = BrightnessOf(color) > 0.6f ? IM_COL32(20, 21, 23, 255) : IM_COL32_WHITE;
		const float round = Pixels(6), line = std::max(1.0f, Pixels(isPicked ? 2.0f : 1.0f));
		const ImVec2 label(folder.Low.x + folder.Label, folder.Low.y),
			top(folder.Low.x, label.y - Pixels(s_LabelPoints));
		list->AddRectFilled(
			folder.Low, folder.High, Fade(color, 0.13f), round, ImDrawFlags_RoundTopRight | ImDrawFlags_RoundBottom);
		list->AddRect(folder.Low, folder.High,
			isPicked ? s_Colors.Accent
			: isHot  ? s_Colors.AccentHot
					 : Fade(color, 0.7f),
			round, line, ImDrawFlags_RoundTopRight | ImDrawFlags_RoundBottom);
		list->AddRectFilled(top, label, isPicked ? s_Colors.Accent : Mixed(color, IM_COL32_WHITE, isHot ? 0.15f : 0),
			round, ImDrawFlags_RoundTop);
		const ImU32 words = isPicked ? IM_COL32_WHITE : ink;
		DrawIcon(list, Icon::Folder, {top.x + Pixels(7), top.y + Pixels(4)}, Pixels(14), words);
		TextIn(list, {top.x + Pixels(25), top.y}, {label.x - Pixels(6), label.y}, world.NameOf(entity), words);
		NamePlace({top.x + Pixels(14), top.y + Pixels(11)}, ("folder " + world.NameOf(entity)).c_str());
	}
}

// The button at the upper left of a Canvas, before its name. Nothing: the Canvas is seen too small for it, or another
// one lies over it.
std::optional<ImVec4> InterfacePanel::CameraAt(size_t index) const
{
	const ImVec2 corner = ToScreen(index, vec2(0));
	if (ToScreen(index, m_Sheets[index].Room).x - corner.x < Pixels(100))
		return {};
	const ImVec2 low(corner.x, corner.y - Pixels(s_TitlePoints - 2)), high(low.x + Pixels(20), low.y + Pixels(19));
	const ImVec2 middle((low.x + high.x) / 2, (low.y + high.y) / 2);
	for (size_t i = index + 1; i < m_Sheets.size(); i++)
		if (IsInside(middle, ToScreen(i, vec2(0)), ToScreen(i, m_Sheets[i].Room)))
			return {};
	return ImVec4(low.x, low.y, high.x, high.y);
}

// Over everything else on the paper, because they take the click before what lies there.
void InterfacePanel::DrawCameras()
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	for (size_t i = 0; i < m_Sheets.size(); i++)
	{
		const std::optional<ImVec4> place = CameraAt(i);
		if (!place)
			continue;
		const ImVec2 low(place->x, place->y), high(place->z, place->w);
		const ImVec2 middle((low.x + high.x) / 2, (low.y + high.y) / 2);
		if (std::ranges::any_of(m_OnTop, // Such as the small map.
				[&](const ImVec4& other) { return IsInside(middle, {other.x, other.y}, {other.z, other.w}); }))
			continue;
		const EntityId id = m_Sheets[i].Id;
		const std::string& name = Scene().NameOf(Scene().Find(id));
		bool isHovered = false;
		// Not in the middle of a drag, nor half beyond the edge of the page, where an item would make that scroll.
		if (!IsBusy() && low.x >= m_Paper.Low.x && low.y >= m_Paper.Low.y && high.x <= m_Paper.High.x &&
			high.y <= m_Paper.High.y)
		{
			const float end = high.y - Pixels(3); // What is below belongs to the handle at the corner.
			m_OnTop.push_back({low.x, low.y, high.x, end});
			ImGui::PushID(int(NumberOf(id)));
			ImGui::SetCursorScreenPos(low);
			ImGui::SetNextItemAllowOverlap(); // The tools that float there come first.
			if (ImGui::InvisibleButton("camera", {high.x - low.x, end - low.y}) && !m_OverGame.erase(id))
				m_OverGame.insert(id);
			isHovered = ImGui::IsItemHovered();
			NameItem(ImGui::GetItemID(), ("##camera " + name).c_str());
			Hint(FindCamera(Scene()) == Entity::None ? "There is no camera in this scene"
													 : "Show what the game's camera sees");
			ImGui::PopID();
		}
		const bool isOn = m_OverGame.contains(id);
		if (isHovered)
			list->AddRectFilled(low, high, s_Colors.ButtonHot, Pixels(4));
		DrawIconIn(list, Icon::Camera, low, high, Pixels(15),
			isOn        ? s_Colors.AccentHot
			: isHovered ? s_Colors.Bright
						: s_Colors.Faint);
		if (isOn)
			NamePlace(middle, ("game behind " + name).c_str());
	}
}

void InterfacePanel::DrawTitle(size_t index)
{
	const PlacedSheet& sheet = m_Sheets[index];
	const ImVec2 low = ToScreen(index, vec2(0)), high = ToScreen(index, sheet.Room);
	const float top = low.y - Pixels(s_TitlePoints), wide = std::max(high.x - low.x, Pixels(40)),
				from = low.x + (CameraAt(index) ? Pixels(24) : 0);
	const Entity entity = Scene().Find(sheet.Id);
	const Engine::Canvas* canvas = Scene().TryGet<Engine::Canvas>(entity);
	const uint32_t number = NumberOf(sheet.Id);
	const ImU32 color = m_View.IsPicked(number) ? s_Colors.AccentText
						: m_Hot == number       ? s_Colors.Bright
												: s_Colors.Dim;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const std::string size = std::format("{:.0f} x {:.0f}", sheet.Room.x, sheet.Room.y);
	const float beside = TextWidth(size) + Pixels(10);
	const std::string& name = Scene().NameOf(entity);
	const bool hasSize = low.x + wide > from + beside + TextWidth(name) + Pixels(30);
	const Icon icon = canvas && !canvas->IsShown ? Icon::EyeOff : canvas ? Icon::Screen : Icon::Frame;
	DrawIcon(list, icon, {from, top + Pixels(4)}, Pixels(15), color);
	TextIn(list, {from + Pixels(20), top}, {low.x + wide - (hasSize ? beside : 0), top + Pixels(23)}, name, color);
	if (hasSize)
		TextIn(list, {high.x - beside, top}, {high.x, top + Pixels(23)}, size, s_Colors.Faint, 1);
	NamePlace({from + Pixels(10), top + Pixels(12)}, ("sheet " + name).c_str());
	for (const BoxPlace& box : m_Map->Sheets()[index].Layout.Boxes)
		if (box.IsShown)
			NamePlace(ToScreen(index, box.Place(box.Size / 2.0f)), ("box " + Scene().NameOf(box.Source)).c_str());
}

// --- moving and sizing ---

void InterfacePanel::BeginSheets()
{
	const World& world = Scene();
	m_MovedSheets.clear();
	m_CanvasesBefore.clear();
	m_SheetsBefore = m_Sheets;
	m_By.reset();
	for (const PlacedSheet& sheet : m_Sheets)
		if (const Engine::Canvas* canvas = world.TryGet<Engine::Canvas>(world.Find(sheet.Id)))
			m_CanvasesBefore.push_back({sheet.Id, *canvas});
	for (const size_t i : PickedSheets())
		m_MovedSheets.push_back(m_Sheets[i]);
	if (m_IsCopy) // They set out from what they are copies of.
	{
		std::vector<vec2> corners;
		std::vector<EntityId> copies;
		for (size_t i = 0; i < std::min(m_CopiedFrom.size(), m_Copies.size()); i++)
		{
			for (const size_t sheet : SheetsIn(m_CopiedFrom[i]))
				corners.push_back(m_Sheets[sheet].Corner);
			for (const size_t sheet : SheetsIn(m_Copies[i]))
				copies.push_back(m_Sheets[sheet].Id);
		}
		for (PlacedSheet& moved : m_MovedSheets)
			if (const size_t at = size_t(std::ranges::find(copies, moved.Id) - copies.begin()); at < corners.size())
				moved.Corner = corners[at];
	}
	GatherSheetGuides();
}

// Those Canvases that stay where they are, and the grid.
void InterfacePanel::GatherSheetGuides()
{
	const InterfaceSettings& settings = m_Workspace.Settings().Interface;
	m_Guides.Clear();
	m_LinesOn = s_OnPaper;
	m_Guides.SetGrid(settings.SnapGrid ? settings.GridStep : 0);
	for (const PlacedSheet& sheet : m_Sheets)
		if (settings.SnapCanvas && std::ranges::find(m_MovedSheets, sheet.Id, &PlacedSheet::Id) == m_MovedSheets.end())
			m_Guides.Add({sheet.Corner, sheet.Room});
}

void InterfacePanel::SendSheets(std::span<const PlacedSheet> sheets, bool hasSizes)
{
	Json entities = Json::MakeArray();
	for (const PlacedSheet& sheet : sheets) // The paper may show another shape, where they are farther apart.
	{
		Json one = Json::MakeObject(
			{{"Entity", sheet.Id.ToText()}, {"Low", ToJson(glm::round(sheet.Corner / m_Map->Stretch()))}});
		if (hasSizes)
			one.Set("Size", ToJson(sheet.Room));
		entities.Append(std::move(one));
	}
	Do("Interface.Place", Json::MakeObject({{"Entities", std::move(entities)}}), true);
}

void InterfacePanel::MoveSheets(vec2 by)
{
	const ImGuiIO& io = ImGui::GetIO();
	if (io.KeyShift)
		by[std::abs(by.x) < std::abs(by.y) ? 0 : 1] = 0;
	const BoxSpot before = FrameOf(m_MovedSheets);
	const bool snaps = m_Workspace.Settings().Interface.Snap != io.KeyCtrl;
	const vec2 snap = snaps ? m_Guides.Snap({before.Low + by, before.Size}, {}, Reach(s_SnapPoints)) : vec2(0);
	for (int axis = 0; axis < 2; axis++)
		if (by[axis] != 0)
			by[axis] =
				snap[axis] != 0 ? by[axis] + snap[axis] : std::round(before.Low[axis] + by[axis]) - before.Low[axis];
	m_Lines = snaps ? m_Guides.Touched({before.Low + by, before.Size}, {}) : std::vector<BoxGuide>();
	if (m_By == by || (by == vec2(0) && !m_HasPulled))
		return;
	m_By = by;
	m_HasPulled = true;
	std::vector<PlacedSheet> now = m_MovedSheets;
	for (PlacedSheet& sheet : now)
		sheet.Corner += by;
	SendSheets(now, false);
}

// Esc: also those that only got the place at which they stood get rid of it again.
void InterfacePanel::PutCanvasesBack()
{
	for (const auto& [id, before] : std::vector(m_CanvasesBefore))
	{
		const Entity entity = Scene().Find(id); // Copies are gone by then.
		const Engine::Canvas* now = entity == Entity::None ? nullptr : Scene().TryGet<Engine::Canvas>(entity);
		if (now && ToJson(*now) != ToJson(before))
			Do("Component.Set",
				Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", "Canvas"},
					{"Values", ToJson(before)}}),
				true);
	}
}

void InterfacePanel::NudgeSheets(vec2 by)
{
	std::vector<PlacedSheet> sheets;
	for (const size_t i : PickedSheets())
	{
		sheets.push_back(m_Sheets[i]);
		sheets.back().Corner += by * m_Map->Stretch();
	}
	if (sheets.empty())
		return;
	SendSheets(sheets, false);
	m_IsNudging = true;
}

void InterfacePanel::PullSheet(vec2 at, bool isOver, bool isTakenBack)
{
	const ImGuiIO& io = ImGui::GetIO();
	if (isTakenBack || m_MovedSheets.size() != 1)
		return EndChange(isTakenBack);
	if (m_HasPulled || DistanceOf(io.MousePos, m_FromScreen) > Pixels(2))
	{
		const PlacedSheet& start = m_MovedSheets[0];
		const BoxSpot before{start.Corner, start.Room};
		BoxPull pull{.Side = m_Hold.Side,
			.By = at - ToVec(m_From),
			.KeepsShape = io.KeyShift,
			.IsFromMiddle = io.KeyAlt,
			.IsWhole = true};
		const bool snaps = m_Workspace.Settings().Interface.Snap != io.KeyCtrl && !pull.KeepsShape;
		if (snaps)
			pull.By += m_Guides.Snap(PulledFrame(before, pull), pull.Side, Reach(s_SnapPoints));
		BoxSpot now = PulledFrame(before, pull);
		const vec2 high = now.Low + now.Size;
		now.Size = glm::round(glm::clamp(now.Size, vec2(s_LeastSize), vec2(s_MostSize)));
		for (int axis = 0; axis < 2; axis++) // Pulled by its first edge, the other one stays where it is.
			now.Low[axis] = std::round(pull.Side[axis] < 0 ? high[axis] - now.Size[axis] : now.Low[axis]);
		m_Lines = snaps ? m_Guides.Touched(now, pull.Side) : std::vector<BoxGuide>();
		m_HasPulled = true;
		const PlacedSheet pulled{start.Id, now.Low, now.Size};
		SendSheets({&pulled, 1}, true);
	}
	if (isOver)
		EndChange(false);
}

// Beside what they are copies of, past whatever lies there already.
void InterfacePanel::PutCanvasesAside()
{
	std::vector<PlacedSheet> copies;
	BeginSheets();
	copies.swap(m_MovedSheets);
	m_Lines.clear();
	if (copies.empty())
		return;
	const BoxSpot from = FrameOf(copies);
	const float gap = GapFor(copies.front().Room);
	const auto isCopy = [&](EntityId id) { return std::ranges::find(copies, id, &PlacedSheet::Id) != copies.end(); };
	float by = from.Size.x + gap;
	for (bool isFree = false; !isFree;)
	{
		isFree = true;
		for (const PlacedSheet& copy : copies)
			for (const PlacedSheet& other : m_Sheets)
				if (const float left = copy.Corner.x + by; !isCopy(other.Id) && isFree &&
														   left < other.Corner.x + other.Room.x + gap / 2 &&
														   other.Corner.x < left + copy.Room.x + gap / 2 &&
														   copy.Corner.y < other.Corner.y + other.Room.y + gap / 2 &&
														   other.Corner.y < copy.Corner.y + copy.Room.y + gap / 2)
				{
					by = other.Corner.x + other.Room.x + gap - copy.Corner.x;
					isFree = false;
				}
	}
	for (PlacedSheet& copy : copies)
		copy.Corner.x += by;
	SendSheets(copies, false);
}

// --- what is done with whole ones ---

const char* InterfacePanel::WhyNoCanvas() const
{
	return !CanEdit()                        ? "The game is played. Stop it to change something"
		   : m_Workspace.Edited.OpenPrefab() ? "A prefab begins with one item only. Close it to make a Canvas"
											 : nullptr;
}

bool InterfacePanel::IsClear(vec2 low, vec2 size) const
{
	return std::ranges::none_of(m_Sheets,
		[&](const PlacedSheet& other)
		{
			return glm::all(glm::lessThan(low, other.Corner + other.Room)) &&
				   glm::all(glm::lessThan(other.Corner, low + size));
		});
}

EntityId InterfacePanel::PutCanvas(vec2 size, bool hasWholeSteps, std::optional<vec2> low)
{
	Json arguments = Json::MakeObject({{"Kind", "Canvas"}, {"Size", ToJson(size)}});
	if (const Entity active = EntityOf(m_View.Active); active != Entity::None) // Into the folder that is in use.
		if (const Entity folder = m_Parts->IsFolder(active) ? active : m_Parts->FolderOf(active);
			folder != Entity::None)
			arguments.Set("Parent", Scene().IdOf(folder).ToText());
	if (low)
		arguments.Set("Low", ToJson(glm::round(*low / m_Map->Stretch())));
	const std::optional<Json> made = Do("Interface.Create", std::move(arguments), true);
	m_Tool = Tool::Select;
	if (!made)
		return {};
	const EntityId id = EntityId::Parse(made->Find("Entity")->AsString()).value_or(EntityId());
	if (hasWholeSteps)
		Do("Component.Set",
			Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", "Canvas"},
				{"Values", Json::MakeObject({{"HasWholeSteps", true}})}}),
			true);
	return id;
}

void InterfacePanel::MakeUsualCanvas(vec2 low)
{
	const vec2 size = Engine::Canvas::UsualSize;
	MakeCanvas(size, false, IsClear(low, size) ? std::optional(low) : std::nullopt);
}

void InterfacePanel::MakeCanvas(vec2 size, bool hasWholeSteps, std::optional<vec2> low)
{
	const EntityId id = PutCanvas(size, hasWholeSteps, low);
	m_Workspace.EndDrag();
	if (!id)
		return;
	Choose({id});
	const size_t sheet = SheetOf(id);
	// Where somebody drew it they see it, and the first one is brought to the middle anyway.
	if (low || sheet == m_Sheets.size() || m_Sheets.size() == 1)
		return;
	const ImVec2 from = ToScreen(sheet, vec2(0)), to = ToScreen(sheet, m_Sheets[sheet].Room);
	m_View.WantsPicked =
		from.x < m_Paper.Low.x || from.y < m_Paper.Low.y || to.x > m_Paper.High.x || to.y > m_Paper.High.y;
}

void InterfacePanel::MakeFolder()
{
	const std::vector<EntityId> picked = PickedOnPaper();
	const std::optional<Json> made =
		picked.empty() ? Do("Interface.Create", Json::MakeObject({{"Kind", "Folder"}}))
					   : Do("Interface.Wrap", Json::MakeObject({{"Entities", ToJson(picked)}, {"Kind", "Folder"}}));
	if (!made)
		return;
	Choose({EntityId::Parse(made->Find("Entity")->AsString()).value_or(EntityId())});
	OpenRename();
}

void InterfacePanel::MoveToFolder(EntityId folder)
{
	const World& world = Scene();
	std::vector<EntityId> moved = PickedOnPaper();
	const Entity target = world.Find(folder);
	std::erase_if(moved, [&](EntityId id)
		{ return world.ParentOf(world.Find(id)) == target || (folder && world.IsInside(target, world.Find(id))); });
	if (moved.empty())
		return;
	// Those that nobody placed would go to another place with it.
	std::vector<PlacedSheet> sheets;
	for (const PlacedSheet& sheet : m_Sheets)
		if (world.Has<Engine::Canvas>(world.Find(sheet.Id)))
			sheets.push_back(sheet);
	SendSheets(sheets, false);
	Do("Entity.Reparent", Json::MakeObject({{"Entities", ToJson(moved)}, {"Parent", ToJson(folder)}}), true);
	m_Workspace.EndDrag();
}

void InterfacePanel::TakeApart(Workspace& workspace, EntityId id)
{
	const World& world = workspace.Edited.Shown();
	const Entity folder = world.Find(id);
	if (folder == Entity::None)
		return;
	const Entity parent = world.ParentOf(folder);
	std::vector<EntityId> inside;
	for (const Entity child : world.ChildrenOf(folder))
		inside.push_back(world.IdOf(child));
	Json places = Json::MakeArray(); // Without its folder one that nobody placed would go elsewhere.
	for (const CanvasSpot& spot : SpotsOnPaper(world))
		if (world.IsInside(spot.Top, folder) && world.Has<Engine::Canvas>(spot.Top))
			places.Append(Json::MakeObject(
				{{"Entity", world.IdOf(spot.Top).ToText()}, {"Low", ToJson(glm::round(spot.Corner))}}));
	const auto run = [&](const char* command, const Json& arguments)
	{ return workspace.Run(command, arguments, {.MergeKey = workspace.DragKey()}).has_value(); };
	if (!places.AsArray().empty())
		run("Interface.Place", Json::MakeObject({{"Entities", std::move(places)}}));
	const bool isDone =
		inside.empty() ||
		run("Entity.Reparent", Json::MakeObject({{"Entities", ToJson(inside)},
								   {"Parent", ToJson(parent == Entity::None ? EntityId() : world.IdOf(parent))},
								   {"Index", static_cast<int64_t>(world.IndexOf(folder))}}));
	if (isDone)
		run("Entity.Delete", Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}}));
	workspace.EndDrag();
	if (isDone)
		workspace.Select(std::move(inside));
}

// --- the menus ---

void InterfacePanel::DrawFolderChoices()
{
	const World& world = Scene();
	const std::vector<EntityId> picked = PickedOnPaper();
	const Entity now = picked.empty() ? Entity::None : m_Parts->FolderOf(world.Find(picked.back()));
	std::optional<EntityId> chosen; // Moved after the loop, since that changes the outline.
	for (const World::OutlineEntry& entry : world.Outline())
	{
		if (!m_Parts->IsFolder(entry.At) ||
			std::ranges::any_of(picked, [&](EntityId id) { return world.IsInside(entry.At, world.Find(id)); }))
			continue;
		ImGui::PushID(int(entry.At));
		if (MenuItem(world.NameOf(entry.At).c_str(), Icon::Folder, nullptr, entry.At == now))
			chosen = world.IdOf(entry.At);
		ImGui::PopID();
	}
	if (chosen)
		return MoveToFolder(*chosen);
	if (now != Entity::None && MenuItem("Out of the Folder", Icon::Up))
		MoveToFolder({});
	if (MenuItem("A New Folder", Icon::Plus, "Ctrl+G"))
		MakeFolder();
}

void InterfacePanel::DrawSheetMenu()
{
	const EntityId id = IdOf(m_View.Active);
	const Entity entity = Scene().Find(id);
	const Engine::Canvas* canvas = entity == Entity::None ? nullptr : Scene().TryGet<Engine::Canvas>(entity);
	if (!canvas)
		return;
	const bool canEdit = CanEdit(), isShown = canvas->IsShown;
	if (MenuItem("Frame", Icon::Target, "F"))
		Frame(false);
	if (MenuItem("Rename", Icon::Rename, "F2", false, canEdit))
		OpenRename();
	if (MenuItem("Shown", Icon::Eye, nullptr, isShown, canEdit))
		Do("Component.Set", Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", "Canvas"},
								{"Values", Json::MakeObject({{"IsShown", !isShown}})}}));
	Hint("Whether it is seen when the game begins. Scripts can change it");
	if (BeginMenu("Link To", Icon::Link, canEdit))
	{
		DrawLinkTargets(id, {});
		EndMenu();
	}
	if (BeginMenu("Folder", Icon::Folder, canEdit && !m_Workspace.Edited.OpenPrefab()))
	{
		DrawFolderChoices();
		EndMenu();
	}
	ImGui::Separator();
	if (MenuItem("Duplicate", Icon::Duplicate, "Ctrl+D", false, canEdit))
		Duplicate();
	if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, canEdit && !m_Copied.empty()))
		PasteInto({.Parent = id});
	if (MenuItem("Delete", Icon::Trash, "Del", false, canEdit))
		Remove(false);
}

void InterfacePanel::DrawFolderMenu()
{
	const bool canEdit = CanEdit();
	if (MenuItem("Frame", Icon::Target, "F"))
		Frame(false);
	if (MenuItem("Rename", Icon::Rename, "F2", false, canEdit))
		OpenRename();
	if (BeginMenu("New Canvas in It", Icon::Screen, canEdit))
	{
		DrawNewCanvases();
		EndMenu();
	}
	if (BeginMenu("Folder", Icon::Folder, canEdit))
	{
		DrawFolderChoices();
		EndMenu();
	}
	ImGui::Separator();
	if (MenuItem("Duplicate", Icon::Duplicate, "Ctrl+D", false, canEdit))
		Duplicate();
	if (MenuItem("Take Apart", Icon::Arrange, nullptr, false, canEdit))
	{
		TakeApart(m_Workspace, IdOf(m_View.Active));
		m_IsOld = true;
		Refresh();
		FollowSelection();
	}
	Hint("The folder goes, and its Canvases stay");
	if (MenuItem("Delete With All in It", Icon::Trash, "Del", false, canEdit))
		Remove(false);
}

} // namespace Engine::Editor::Ui
