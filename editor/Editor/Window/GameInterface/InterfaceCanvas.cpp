// What the mouse and the keys do on the paper of the Interface page.
#include "Editor/Window/GameInterface/InterfacePanel.h"

#include "Engine/Assets/Texture.h"
#include "Engine/Interface/Font.h"
#include "Engine/World/PrefabAsset.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_Zooms[] = {0.03f, 0.05f, 0.07f, 0.1f, 0.15f, 0.2f, 0.25f, 0.33f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f,
	1, 1.25f, 1.5f, 2, 2.5f, 3, 4, 5, 6, 8, 10, 12, 16, 24, 32};
constexpr float s_MostToFit = 8;  // Framing something small does not go closer than that.
constexpr float s_SnapPoints = 6; // On the screen: so near something stops in line with another.

BoxSpot BoundsOf(const FlatPlace& place, vec2 size)
{
	vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
	for (const vec2 corner : {vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(1, 1)})
	{
		const vec2 at = place(corner * size);
		low = glm::min(low, at);
		high = glm::max(high, at);
	}
	return {low, high - low};
}

BoxSpot Joined(const BoxSpot& a, const BoxSpot& b)
{
	const vec2 low = glm::min(a.Low, b.Low), high = glm::max(a.Low + a.Size, b.Low + b.Size);
	return {low, high - low};
}

float FromSegment(ImVec2 point, ImVec2 a, ImVec2 b)
{
	return DistanceOf(point, ImLineClosestPoint(a, b, point));
}

ImGuiMouseCursor CursorOf(ivec2 side)
{
	return side.x == 0        ? ImGuiMouseCursor_ResizeNS
		   : side.y == 0      ? ImGuiMouseCursor_ResizeEW
		   : side.x == side.y ? ImGuiMouseCursor_ResizeNWSE
							  : ImGuiMouseCursor_ResizeNESW;
}

} // namespace

// --- the view ---

float InterfacePanel::NextZoom(float zoom, int by) const
{
	if (by > 0)
	{
		const auto next = std::ranges::find_if(s_Zooms, [&](float one) { return one > zoom * 1.01f; });
		return next == std::end(s_Zooms) ? zoom : *next;
	}
	float before = zoom;
	for (const float one : s_Zooms)
		if (one < zoom * 0.99f)
			before = one;
	return before;
}

float InterfacePanel::FittingZoom(float most) const
{
	return std::clamp(most, s_Zooms[0], s_MostToFit);
}

void InterfacePanel::Measure()
{
	Refresh();
	// The paper lies on whole pixels, so that a point of it is where it is drawn.
	const float unit = m_View.Zoom * ThemeScale();
	m_View.Corner = {std::round(m_View.Corner.x * unit) / unit, std::round(m_View.Corner.y * unit) / unit};
	Follow();
	PlaceFolders();
	PlaceArrows();
}

void InterfacePanel::Frame(bool isAll)
{
	vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
	const auto add = [&](vec2 from, vec2 to)
	{
		low = glm::min(low, from);
		high = glm::max(high, to);
	};
	for (const PlacedSheet& sheet : m_Sheets) // One that begins with a Box is seen as that Box below.
		if (isAll || (m_View.IsPicked(NumberOf(sheet.Id)) && !m_Map->Find(Scene().Find(sheet.Id))))
			add(sheet.Corner, sheet.Corner + sheet.Room);
	if (!isAll)
		for (const EntityId id : PickedOnPaper())
			for (const size_t sheet : SheetsIn(id))
				add(m_Sheets[sheet].Corner, m_Sheets[sheet].Corner + m_Sheets[sheet].Room);
	if (!isAll)
		for (const EntityId id : PickedBoxes())
		{
			const BoxPlace& box = *m_Map->Find(Scene().Find(id));
			const BoxSpot bounds = BoundsOf(box.Place, glm::max(box.Size, vec2(1)));
			const vec2 corner = m_Sheets[SheetOf(id)].Corner;
			add(corner + bounds.Low, corner + bounds.Low + bounds.Size);
		}
	if (m_Sheets.empty()) // There is room for the first one.
		add(vec2(0), Engine::Canvas::UsualSize);
	FrameBox(low, high, {});
}

// --- what is where ---

// Where two of them overlap the later one is on top.
std::optional<size_t> InterfacePanel::SheetAt(vec2 paper) const
{
	for (size_t i = m_Sheets.size(); i-- > 0;)
	{
		const vec2 at = OnSheet(i, paper);
		if (at.x >= 0 && at.y >= 0 && at.x < m_Sheets[i].Room.x && at.y < m_Sheets[i].Room.y)
			return i;
	}
	return {};
}

std::optional<size_t> InterfacePanel::TitleAt(ImVec2 screen) const
{
	for (size_t i = m_Sheets.size(); i-- > 0;)
	{
		const ImVec2 low = ToScreen(i, vec2(0)), high = ToScreen(i, m_Sheets[i].Room);
		if (IsInside(screen, low, high)) // It lies over the title of another one.
			return {};
		if (IsInside(screen, {low.x, low.y - Pixels(s_TitlePoints)}, {std::max(high.x, low.x + Pixels(40)), low.y}))
			return i;
	}
	return {};
}

size_t InterfacePanel::SheetOf(EntityId id) const
{
	const Entity entity = Scene().Find(id);
	if (entity == Entity::None)
		return m_Sheets.size();
	const EntityId top =
		m_Map->Find(entity)
			? Scene().IdOf(m_Map->RoomOf(entity).Top == Entity::None ? entity : m_Map->RoomOf(entity).Top)
			: id;
	return size_t(std::ranges::find(m_Sheets, top, &PlacedSheet::Id) - m_Sheets.begin());
}

std::optional<vec2> InterfacePanel::PositionOf(uint32_t id) const
{
	const Entity entity = EntityOf(id);
	if (!CanEdit() || entity == Entity::None)
		return {};
	if (const std::optional<BoxSpot> spot = m_Map->SpotOf(entity))
		return spot->Low;
	std::vector<PlacedSheet> sheets;
	for (const size_t sheet : SheetsIn(IdOf(id)))
		sheets.push_back(m_Sheets[sheet]);
	if (sheets.empty())
		return {};
	return FrameOf(sheets).Low;
}

std::optional<InterfacePanel::Around> InterfacePanel::AroundPicked() const
{
	const std::vector<Entity> picked = PickedEntities();
	if (picked.empty())
		return {};
	const size_t sheet = SheetOf(Scene().IdOf(picked[0]));
	const BoxPlace& first = *m_Map->Find(picked[0]);
	if (sheet == m_Sheets.size())
		return {};
	if (picked.size() == 1)
		return Around{sheet, first.Place, first.Size};
	BoxSpot all = BoundsOf(first.Place, first.Size);
	for (const Entity entity : picked)
	{
		if (SheetOf(Scene().IdOf(entity)) != sheet)
			return {};
		const BoxPlace& box = *m_Map->Find(entity);
		all = Joined(all, BoundsOf(box.Place, box.Size));
	}
	return Around{sheet, FlatPlace{.At = all.Low}, all.Size};
}

InterfacePanel::Hold InterfacePanel::HoldAt(ImVec2 screen) const
{
	const std::optional<Around> around = CanEdit() ? AroundAll() : std::nullopt;
	if (!around)
		return {};
	const auto at = [&](float x, float y) { return ToScreen(around->Sheet, around->Place(vec2(x, y) * around->Size)); };
	const ImVec2 corners[2][2] = {{at(0, 0), at(1, 0)}, {at(0, 1), at(1, 1)}};
	const float wide = DistanceOf(corners[0][0], corners[0][1]), high = DistanceOf(corners[0][0], corners[1][0]);
	const std::optional<FlatPlace> back = around->Place.Inverse();
	const ImVec2 paper = m_Paper.ToPaper(screen);
	const vec2 own = back ? (*back)(OnSheet(around->Sheet, ToVec(paper))) : vec2(-1);
	const bool isInside = own.x > 0 && own.y > 0 && own.x < around->Size.x && own.y < around->Size.y;
	// In something small there has to be room left to take hold of it itself.
	const float reach = isInside && std::min(wide, high) < Pixels(28) ? Pixels(1) : Pixels(6);
	// The nearest one. Of something that is hardly more than a dot all are as near, and the last one makes it larger.
	Hold nearest;
	float distance = std::numeric_limits<float>::max();
	for (int y = 0; y < 2; y++)
		for (int x = 0; x < 2; x++)
			if (const float to = DistanceOf(screen, corners[y][x]);
				to < reach + Pixels(1) && to < distance + Pixels(0.25f))
			{
				distance = std::min(distance, to);
				nearest.Side = {x * 2 - 1, y * 2 - 1};
			}
	if (nearest)
		return nearest;
	if (wide > Pixels(20))
		for (int y = 0; y < 2; y++)
			if (FromSegment(screen, corners[y][0], corners[y][1]) < reach - Pixels(1))
				return {.Side = {0, y * 2 - 1}};
	if (high > Pixels(20))
		for (int x = 0; x < 2; x++)
			if (FromSegment(screen, corners[0][x], corners[1][x]) < reach - Pixels(1))
				return {.Side = {x * 2 - 1, 0}};
	if (!isInside && PickedBoxes().size() == 1)
		for (int y = 0; y < 2; y++)
			for (int x = 0; x < 2; x++)
				if (DistanceOf(screen, corners[y][x]) < Pixels(20))
					return {.Side = {x * 2 - 1, y * 2 - 1}, .Turns = true};
	return {};
}

InterfacePanel::Target InterfacePanel::TargetAt(size_t sheet, vec2 point, std::span<const Entity> moved) const
{
	const World& world = Scene();
	const InterfaceMap::Sheet& laid = m_Map->Sheets()[sheet];
	const std::vector<Entity> inUse = moved.empty() ? PickedEntities() : std::vector(moved.begin(), moved.end());
	const Entity holder = OutOfStack(world, *m_Map, HolderAt(world, laid, point, inUse, !moved.empty()), point, moved);
	const Entity parent = holder == Entity::None ? laid.Top : holder;
	Target target{.Parent = world.IdOf(parent), .Sheet = sheet};
	// What lies in an entity without a Box, which is there for order only, belongs to the Box around that.
	const auto holderOf = [&](Entity one)
	{
		Entity at = world.ParentOf(one);
		while (at != Entity::None && at != parent && !m_Map->Find(at) && !world.Has<Engine::Canvas>(at))
			at = world.ParentOf(at);
		return at;
	};
	target.IsOther = std::ranges::any_of(moved, [&](Entity one) { return holderOf(one) != parent; });
	if (world.Has<Stack>(parent) && m_Map->Find(parent))
		target.Slot = SlotIn(world, *m_Map, parent, point, moved);
	return target;
}

// The edges and the middle of the Canvas, of what they lie in and of what lies beside them, and the grid: as much of
// that as is wanted.
void InterfacePanel::GatherGuides(size_t sheet, EntityId parent, std::span<const Entity> moved)
{
	const World& world = Scene();
	const InterfaceSettings& settings = m_Workspace.Settings().Interface;
	m_Guides.Clear();
	m_LinesOn = sheet;
	m_Guides.SetGrid(settings.SnapGrid ? settings.GridStep : 0);
	if (settings.SnapCanvas)
		m_Guides.Add({vec2(0), m_Sheets[sheet].Room});
	const Entity around = world.Find(parent);
	if (around == Entity::None || !settings.SnapItems)
		return;
	if (const BoxPlace* box = m_Map->Find(around))
		m_Guides.Add(BoundsOf(box->Place, box->Size));
	for (const Entity sibling : world.ChildrenOf(around))
		if (const BoxPlace* box = m_Map->Find(sibling);
			box && box->IsShown && std::ranges::find(moved, sibling) == moved.end())
			m_Guides.Add(BoundsOf(box->Place, box->Size));
}

// --- the mouse ---

void InterfacePanel::Aim(bool isFree)
{
	m_Hot = 0;
	m_HotHold = {};
	m_HotArrow.reset();
	m_IsHandleHot = false;
	if (!isFree)
		return;
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const vec2 paper = ToVec(m_Paper.ToPaper(mouse));
	const std::optional<size_t> sheet = SheetAt(paper);
	if (AimForLinks(mouse, paper))
		return ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
	if (m_Tool != Tool::Select)
	{
		ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
		if (sheet && m_Tool != Tool::Canvas)
			m_Hot = NumberOf(TargetAt(*sheet, OnSheet(*sheet, paper), {}).Parent);
		return;
	}
	m_HotHold = HoldAt(mouse);
	if (m_HotHold)
	{
		ImGui::SetMouseCursor(m_HotHold.Turns ? ImGuiMouseCursor_Hand : CursorOf(m_HotHold.Side));
		return;
	}
	m_HotArrow = CanEdit() ? ArrowAt(mouse) : std::nullopt;
	if (m_HotArrow)
		return ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
	m_Hot = HotAt(mouse);
}

uint32_t InterfacePanel::HotAt(ImVec2 screen)
{
	if (const std::optional<size_t> title = TitleAt(screen))
		return NumberOf(m_Sheets[*title].Id);
	const vec2 paper = ToVec(m_Paper.ToPaper(screen));
	const std::optional<size_t> sheet = SheetAt(paper);
	if (!sheet)
	{
		const std::optional<EntityId> folder = FolderAt(screen);
		return folder ? NumberOf(*folder) : 0;
	}
	const std::vector<Entity> boxes = BoxesAt(m_Map->Sheets()[*sheet], OnSheet(*sheet, paper));
	const Entity taken = boxes.empty()            ? Entity::None
						 : ImGui::GetIO().KeyCtrl ? boxes.back()
												  : TakenOf(Scene(), boxes, PickedEntities());
	if (taken != Entity::None)
		return NumberOf(Scene().IdOf(taken));
	// The ground of one that is selected takes hold of it. Of the others it is there to draw a frame on.
	const uint32_t own = NumberOf(m_Sheets[*sheet].Id);
	return m_View.IsPicked(own) ? own : 0;
}

Canvas::Act InterfacePanel::Press(ImVec2 at)
{
	const ImGuiIO& io = ImGui::GetIO();
	const vec2 paper = ToVec(at);
	m_IsMore = io.KeyShift; // Ctrl goes through to what is on top, however deep it lies.
	m_HasPulled = false;
	m_Lines.clear();
	if (const std::optional<Act> begun = PressLinks())
		return *begun;
	if (m_Tool != Tool::Select)
	{
		const std::optional<size_t> sheet = SheetAt(paper);
		if (m_Tool != Tool::Canvas && !sheet)
		{
			m_Workspace.Say("Draw it on a Canvas: only what lies there is seen in the game", LogLevel::Warning);
			return Act::None;
		}
		m_Pulling = Pulling::New;
		m_NewSheet = sheet.value_or(m_Sheets.size());
		m_NewTarget = {};
		m_New = {paper, vec2(0)};
		m_SheetsBefore = m_Sheets;
		if (m_Tool != Tool::Canvas)
		{
			m_NewTarget = io.KeyCtrl ? Target{.Parent = m_Sheets[*sheet].Id, .Sheet = *sheet}
									 : TargetAt(*sheet, OnSheet(*sheet, paper), {});
			GatherGuides(*sheet, m_NewTarget.Parent, {});
		}
		else
			GatherSheetGuides();
		return Act::Own;
	}
	if (m_HotHold)
	{
		m_Hold = m_HotHold;
		m_Pulling = m_Hold.Turns ? Pulling::Turn : Pulling::Size;
		m_Beneath = m_Hold.Turns ? HotAt(io.MousePos) : 0;
		BeginChange();
		return Act::Own;
	}
	if (m_Hot && ImGui::IsMouseDoubleClicked(0) && !m_IsMore)
	{
		const Entity hot = EntityOf(m_Hot);
		if (!m_Map->Find(hot)) // A Canvas, on its title or on its ground, or a folder.
		{
			if (CanEdit() && (m_Parts->IsFolder(hot) || TitleAt(io.MousePos)))
				OpenRename();
			return Act::None;
		}
		if (const EntityId label = LabelOf(Scene(), hot); label && CanEdit())
		{
			EditText(label);
			return Act::None;
		}
		const size_t sheet = SheetOf(IdOf(m_Hot));
		const std::vector<Entity> boxes = BoxesAt(m_Map->Sheets()[sheet], OnSheet(sheet, paper));
		if (const auto here = std::ranges::find(boxes, hot); here != boxes.end() && here + 1 != boxes.end())
			m_Hot = NumberOf(Scene().IdOf(*(here + 1)));
	}
	m_Pressed = m_Hot;
	return m_Hot ? Act::Press : Act::Box;
}

void InterfacePanel::PickInBox(vec2 low, vec2 high)
{
	std::vector<uint32_t> found = m_IsMore ? m_View.Picked : std::vector<uint32_t>();
	const World& world = Scene();
	// Whoever draws around whole Canvases means those, and not what lies on them.
	const auto isAround = [&](const PlacedSheet& sheet)
	{
		return glm::all(glm::lessThanEqual(low, sheet.Corner)) &&
			   glm::all(glm::greaterThanEqual(high, sheet.Corner + sheet.Room));
	};
	if (std::ranges::any_of(m_Sheets, isAround))
	{
		for (const PlacedSheet& sheet : m_Sheets)
			if (const uint32_t number = NumberOf(sheet.Id);
				isAround(sheet) && std::ranges::find(found, number) == found.end())
				found.push_back(number);
		return m_View.PickAll(std::move(found));
	}
	for (size_t i = 0; i < m_Sheets.size(); i++)
	{
		const vec2 from = OnSheet(i, low), to = OnSheet(i, high);
		// What holds others together over the whole Canvas with nothing to see is looked through.
		std::vector<Entity> open{m_Map->Sheets()[i].Top};
		for (size_t j = 0; j < open.size(); j++)
			for (const Entity child : world.ChildrenOf(open[j]))
			{
				const BoxPlace* box = m_Map->Find(child);
				if (!box || !box->IsShown)
					continue;
				const BoxSpot bounds = BoundsOf(box->Place, box->Size);
				if (!box->Fill && !box->Writing && bounds.Size.x >= m_Sheets[i].Room.x * 0.95f &&
					bounds.Size.y >= m_Sheets[i].Room.y * 0.95f)
				{
					open.push_back(child);
					continue;
				}
				const uint32_t number = NumberOf(world.IdOf(child));
				if (bounds.Low.x < to.x && bounds.Low.y < to.y && bounds.Low.x + bounds.Size.x > from.x &&
					bounds.Low.y + bounds.Size.y > from.y && std::ranges::find(found, number) == found.end())
					found.push_back(number);
			}
	}
	m_View.PickAll(std::move(found));
}

// --- something new ---

void InterfacePanel::Pull(ImVec2 at, bool isOver, bool isTakenBack)
{
	if (m_Pulling == Pulling::New)
		PullNew(ToVec(at), isOver, isTakenBack);
	else if (m_Pulling == Pulling::Size)
		PullSize(ToVec(at), isOver, isTakenBack);
	else if (m_Pulling == Pulling::Turn)
		PullTurn(ToVec(at), isOver, isTakenBack);
	else if (m_Pulling == Pulling::Link)
		PullLink(ToVec(at), isOver, isTakenBack);
	else if (m_Pulling == Pulling::Arrow && isOver && !isTakenBack)
		Open(Menu::Link, ImGui::GetIO().MousePos);
	if (isOver)
	{
		m_Pulling = Pulling::Nothing;
		m_Lines.clear();
	}
}

void InterfacePanel::PullNew(vec2 at, bool isOver, bool isTakenBack)
{
	const ImGuiIO& io = ImGui::GetIO();
	const Tool tool = m_Tool;
	m_HasPulled |= DistanceOf(io.MousePos, m_FromScreen) > Pixels(4);
	if (isTakenBack)
	{
		m_Tool = Tool::Select;
		return;
	}
	const bool isCanvas = tool == Tool::Canvas;
	const vec2 corner = isCanvas ? vec2(0) : m_Sheets[m_NewSheet].Corner;
	const bool snaps = m_Workspace.Settings().Interface.Snap != io.KeyCtrl;
	const auto onLines = [&](vec2 point)
	{
		const vec2 by = snaps ? m_Guides.Snap({point, vec2(0)}, {}, Reach(s_SnapPoints)) : vec2(0);
		return vec2(by.x != 0 ? point.x + by.x : std::round(point.x), by.y != 0 ? point.y + by.y : std::round(point.y));
	};
	vec2 from = onLines(ToVec(m_From) - corner), to = onLines(at - corner);
	if (io.KeyShift)
	{
		const float side = std::max(std::abs(to.x - from.x), std::abs(to.y - from.y));
		to = from + vec2(std::copysign(side, to.x - from.x), std::copysign(side, to.y - from.y));
	}
	if (io.KeyAlt)
		from = from * 2.0f - to;
	m_New = {glm::min(from, to), glm::abs(to - from)};
	m_Lines = snaps && m_HasPulled ? m_Guides.Touched(m_New, {}) : std::vector<BoxGuide>();
	if (!isOver)
		return;
	const bool isDrawn = m_HasPulled && std::min(m_New.Size.x, m_New.Size.y) >= 1;
	if (isCanvas)
	{
		if (isDrawn && std::min(m_New.Size.x, m_New.Size.y) >= 16)
			MakeCanvas(m_New.Size, false, m_New.Low);
		else
		{
			Open(Menu::NewCanvas, io.MousePos);
			m_NewCanvasAt = ToVec(m_From);
		}
		m_Tool = Tool::Select;
	}
	else if (!isDrawn)
		MakeAt(tool, ToVec(m_From), {}, &m_NewTarget);
	else
	{
		Make(tool, m_NewSheet, m_NewTarget.Parent, m_NewTarget.Slot ? m_NewTarget.Slot->Index : -1, m_New.Low,
			m_New.Size);
		m_Workspace.EndDrag();
	}
}

// --- sizes and turns ---

void InterfacePanel::BeginChange()
{
	if (MovesSheets())
		return BeginSheets();
	m_Changed.clear();
	m_By.reset();
	m_SheetsBefore = m_Sheets;
	m_AroundBefore = AroundPicked();
	m_AreSpread = false;
	for (const Entity entity : PickedEntities())
		m_Changed.push_back({.Id = Scene().IdOf(entity),
			.Before = *Scene().TryGet<Engine::Box>(entity),
			.Pulled = PulledFrom(Scene(), *m_Map, entity),
			.IsInStack = m_Map->RoomOf(entity).IsStack});
	const std::vector<Entity> moved = PickedEntities();
	if (!m_AroundBefore && !moved.empty()) // They lie on several Canvases. The one that was taken hold of leads.
		if (const size_t sheet = SheetOf(Scene().IdOf(moved.back())); sheet < m_Sheets.size())
		{
			const BoxPlace& lead = *m_Map->Find(moved.back());
			m_AroundBefore = Around{sheet, lead.Place, lead.Size};
			m_AreSpread = true;
		}
	if (!m_AroundBefore)
		return;
	const Entity parent = Scene().ParentOf(moved.back());
	GatherGuides(m_AroundBefore->Sheet, parent == Entity::None ? EntityId() : Scene().IdOf(parent), moved);
}

// An agent works in the same scene, and may delete something while the user has hold of it.
bool InterfacePanel::HasLostHold() const
{
	if (m_Pulling == Pulling::Nothing && m_Changed.empty() && m_MovedSheets.empty())
		return false;
	const auto isGone = [&](const Start& start)
	{
		const Entity entity = Scene().Find(start.Id);
		return entity == Entity::None || !m_Map->Find(entity);
	};
	return !CanEdit() || std::ranges::any_of(m_Changed, isGone) ||
		   !std::ranges::equal(m_Sheets, m_SheetsBefore, {}, &PlacedSheet::Id, &PlacedSheet::Id);
}

void InterfacePanel::EndChange(bool isTakenBack)
{
	// To the very numbers it had, so that nothing is left of it, not even a step in the history.
	if (isTakenBack && m_IsCopy)
	{
		Do("Entity.Delete", Json::MakeObject({{"Entities", ToJson(m_Copies)}}), true);
		Choose(m_CopiedFrom);
	}
	else if (isTakenBack && m_HasPulled)
		for (const Start& start : m_Changed)
			PutBack(start.Id, start.Before);
	if (isTakenBack)
		PutCanvasesBack();
	m_Workspace.EndDrag();
	m_Changed.clear();
	m_MovedSheets.clear();
	m_CanvasesBefore.clear();
	m_Lines.clear();
	m_Wrapped.clear();
	m_IsCopy = false;
	m_HasPulled = false;
	m_Target.reset();
	m_Ghost.reset();
}

void InterfacePanel::PutBack(EntityId id, const Engine::Box& before)
{
	const auto set = [&](const char* component, Json values)
	{
		Do("Component.Set",
			Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", component},
				{"Values", std::move(values)}}),
			true);
	};
	set("Box", ToJson(before));
	if (std::ranges::find(m_Wrapped, id) != m_Wrapped.end())
		set("Label", Json::MakeObject({{"Wraps", false}}));
}

void InterfacePanel::PullSize(vec2 at, bool isOver, bool isTakenBack)
{
	const ImGuiIO& io = ImGui::GetIO();
	if (!m_MovedSheets.empty())
		return PullSheet(at, isOver, isTakenBack);
	if (isTakenBack || !m_AroundBefore)
		return EndChange(isTakenBack);
	ivec2 side = m_Hold.Side;
	const Around& around = *m_AroundBefore;
	// A text at its corner gets another width, and is as high as its lines are then.
	const bool isText = m_Changed.size() == 1 && side.x != 0 && FitsHeight(m_Changed[0].Before.Fits) &&
						Scene().Has<Label>(Scene().Find(m_Changed[0].Id));
	if (isText)
		side.y = 0;
	BoxPull pull{
		.Side = side, .By = at - ToVec(m_From), .KeepsShape = io.KeyShift && !isText, .IsFromMiddle = io.KeyAlt};
	const bool isMoved = m_HasPulled || DistanceOf(io.MousePos, m_FromScreen) > Pixels(2);
	if (isMoved)
	{
		const bool isUpright = around.Place.IsUpright() && around.Place.X.x > 0 && around.Place.Y.y > 0;
		const vec2 scale(around.Place.X.x, around.Place.Y.y);
		pull.IsWhole = !isUpright || pull.KeepsShape; // Else its edges are put on whole units, one by one.
		const BoxSpot before{around.Place.At, isUpright ? around.Size * scale : around.Size};
		const auto edgeOf = [&](const BoxSpot& spot, int axis)
		{ return spot.Low[axis] + (side[axis] > 0 ? spot.Size[axis] : 0); };
		if (isUpright)
		{
			const BoxSpot now = PulledFrame(before, pull);
			const bool snaps = m_Workspace.Settings().Interface.Snap != io.KeyCtrl && !pull.KeepsShape;
			const vec2 snap = snaps ? m_Guides.Snap(now, side, Reach(s_SnapPoints)) : vec2(0);
			for (int axis = 0; axis < 2; axis++)
				if (side[axis] != 0)
					pull.By[axis] += snap[axis] != 0 ? snap[axis] : std::round(edgeOf(now, axis)) - edgeOf(now, axis);
		}
		const BoxSpot now = PulledFrame(before, pull);
		std::vector<std::pair<EntityId, BoxSpot>> spots;
		for (const Start& start : m_Changed)
		{
			BoxSpot spot = m_Changed.size() == 1 ? Pulled(start.Pulled, pull) : Pulled(start.Pulled.Spot, before, now);
			if (m_Changed.size() > 1 && pull.IsWhole)
			{
				const vec2 low = glm::round(spot.Low);
				spot = {low, glm::round(spot.Low + spot.Size) - low};
			}
			if (m_Changed.size() == 1 && side.x != 0)
				WrapText(Scene().Find(start.Id));
			// What was not pulled stays as large as it is by itself: a text gets higher when it gets narrower.
			const vec2 size = m_Map->SpotOf(Scene().Find(start.Id))->Size;
			for (int axis = 0; axis < 2; axis++)
				if (side[axis] == 0 && !pull.KeepsShape)
					spot.Size[axis] = size[axis];
			spots.push_back({start.Id, spot});
		}
		m_HasPulled = true;
		Send(spots);
		m_Lines = isUpright && !pull.KeepsShape ? m_Guides.Touched(now, side) : std::vector<BoxGuide>();
	}
	if (isOver)
		EndChange(false);
}

void InterfacePanel::WrapText(Entity entity)
{
	const Label* label = Scene().TryGet<Label>(entity);
	if (!label || label->Wraps)
		return;
	m_Wrapped.push_back(Scene().IdOf(entity));
	Do("Component.Set",
		Json::MakeObject({{"Entities", Json::MakeArray({m_Wrapped.back().ToText()})}, {"Component", "Label"},
			{"Values", Json::MakeObject({{"Wraps", true}})}}),
		true);
}

void InterfacePanel::PullTurn(vec2 at, bool isOver, bool isTakenBack)
{
	const ImGuiIO& io = ImGui::GetIO();
	if (isTakenBack || m_Changed.size() != 1 || !m_AroundBefore)
		return EndChange(isTakenBack);
	const Start& start = m_Changed[0];
	const vec2 middle = start.Pulled.Own(start.Before.Pivot * start.Pulled.Spot.Size),
			   from = OnSheet(m_AroundBefore->Sheet, ToVec(m_From)) - middle,
			   to = OnSheet(m_AroundBefore->Sheet, at) - middle;
	if (m_HasPulled || DistanceOf(io.MousePos, m_FromScreen) > Pixels(2))
	{
		const float by = glm::degrees(std::atan2(to.y, to.x) - std::atan2(from.y, from.x)),
					step = io.KeyShift ? 15.0f : 1.0f;
		const float turn = std::remainder(std::round((start.Before.Turn + by) / step) * step, 360.0f);
		m_HasPulled = true;
		Do("Component.Set",
			Json::MakeObject({{"Entities", Json::MakeArray({start.Id.ToText()})}, {"Component", "Box"},
				{"Values", Json::MakeObject({{"Turn", turn}})}}),
			true);
	}
	if (!isOver)
		return;
	const bool wasClick = !m_HasPulled;
	EndChange(false);
	if (wasClick) // On what lies there, as if there were no corner beside it.
		m_View.Pick(m_Beneath, m_IsMore);
}

// --- moving ---

bool InterfacePanel::BeginsWire() // It begins to be moved.
{
	if (!ImGui::GetIO().KeyAlt || !m_View.IsPicked(m_Pressed) || !PositionOf(m_Pressed))
		return false;
	CopyPicked();
	m_Pressed = m_View.Active;
	return false;
}

void InterfacePanel::MoveBy(vec2 by)
{
	const ImGuiIO& io = ImGui::GetIO();
	if (m_Starts.empty())
		return;
	if (m_Changed.empty() && m_MovedSheets.empty())
		BeginChange();
	if (!m_MovedSheets.empty())
		return MoveSheets(by);
	if (m_Changed.empty() || !m_AroundBefore)
		return;
	if (io.KeyShift)
		by[std::abs(by.x) < std::abs(by.y) ? 0 : 1] = 0;
	const std::vector<Entity> moved = PickedEntities();
	const vec2 pointer = ToVec(m_Paper.ToPaper(io.MousePos));
	const std::optional<size_t> sheet = SheetAt(pointer);
	// Whoever holds the space bar leaves it where it belongs, whatever it is put on.
	m_Target.reset();
	if (sheet && !m_AreSpread && !ImGui::IsKeyDown(ImGuiKey_Space))
	{
		Target target = TargetAt(*sheet, OnSheet(*sheet, pointer), moved);
		// A Box at the top, as in a prefab, is all there is: it goes into nothing.
		if (const Entity parent = Scene().Find(target.Parent);
			std::ranges::none_of(moved, [&](Entity one) { return Scene().IsInside(parent, one); }))
			m_Target = std::move(target);
	}

	const BoxSpot before = BoundsOf(m_AroundBefore->Place, m_AroundBefore->Size);
	const bool areInStack = std::ranges::all_of(m_Changed, &Start::IsInStack),
			   snaps = m_Workspace.Settings().Interface.Snap != io.KeyCtrl && !areInStack;
	const vec2 snap = snaps ? m_Guides.Snap({before.Low + by, before.Size}, {}, Reach(s_SnapPoints)) : vec2(0),
			   lead = m_Changed.back().Pulled.Spot.Low;
	for (int axis = 0; axis < 2; axis++)
		if (by[axis] != 0)
			by[axis] = snap[axis] != 0 ? by[axis] + snap[axis] : std::round(lead[axis] + by[axis]) - lead[axis];
	m_Lines = snaps ? m_Guides.Touched({before.Low + by, before.Size}, {}) : std::vector<BoxGuide>();
	if (m_By == by)
		return;
	m_By = by;
	m_HasPulled |= by != vec2(0);
	std::vector<std::pair<EntityId, BoxSpot>> spots;
	for (const Start& start : m_Changed)
		if (!start.IsInStack)
			spots.push_back({start.Id, {start.Pulled.Spot.Low + by, m_Map->SpotOf(Scene().Find(start.Id))->Size}});
	if (!spots.empty())
		Send(spots);
	if (std::ranges::any_of(m_Changed, &Start::IsInStack))
		m_Ghost = by;
}

void InterfacePanel::EndMove(std::span<const uint32_t>, bool, bool, bool isTakenBack)
{
	const std::optional<Target> target = m_Target;
	if (m_Changed.empty() && m_MovedSheets.empty()) // It was let go before it moved.
		BeginChange();
	if (!isTakenBack && m_HasPulled && !m_Changed.empty() && target && (target->IsOther || target->Slot) &&
		m_AroundBefore)
	{
		const World& world = Scene();
		// In the order they have, which is that in a row as well.
		std::vector<EntityId> moved;
		std::vector<std::pair<EntityId, BoxSpot>> spots;
		const vec2 by =
			m_By.value_or(vec2(0)) + m_Sheets[m_AroundBefore->Sheet].Corner - m_Sheets[target->Sheet].Corner;
		for (const World::OutlineEntry& entry : world.Outline())
			if (const auto start = std::ranges::find(m_Changed, world.IdOf(entry.At), &Start::Id);
				start != m_Changed.end())
			{
				moved.push_back(start->Id);
				if (start->IsInStack || target->Sheet != m_AroundBefore->Sheet)
					spots.push_back({start->Id, {start->Pulled.Spot.Low + by, start->Pulled.Spot.Size}});
			}
		Do("Entity.Reparent",
			Json::MakeObject({{"Entities", ToJson(moved)}, {"Parent", target->Parent.ToText()},
				{"Index", target->Slot ? target->Slot->Index : -1}}),
			true);
		if (!target->Slot && !spots.empty())
			Send(spots);
	}
	EndChange(isTakenBack);
}

bool InterfacePanel::IsCanvas(AssetId prefab) const
{
	const Result<std::shared_ptr<const PrefabContent>> content = m_Workspace.Edited.Prefabs().Get(prefab);
	return content && (*content)->Entities->Has<Engine::Canvas>((*content)->Root);
}

// A prefab that is a whole Canvas: it stands beside the others.
void InterfacePanel::DropCanvas(AssetId prefab)
{
	const char* problem = WhyNoCanvas();
	if (ImGui::BeginTooltip())
	{
		ImGui::TextDisabled("%s", problem ? problem : "Puts this Canvas beside the others");
		ImGui::EndTooltip();
	}
	if (!ImGui::AcceptDragDropPayload(s_AssetPayload, ImGuiDragDropFlags_AcceptNoDrawDefaultRect) || problem)
		return;
	if (const std::optional<Json> made = Do("Prefab.Place", Json::MakeObject({{"Prefab", prefab.ToText()}})))
		Choose({EntityId::Parse(made->Find("Entity")->AsString()).value_or(EntityId())});
}

// There is no Canvas yet, so one is made for it.
void InterfacePanel::DropOnNothing()
{
	const ImGuiPayload* dragged = ImGui::GetDragDropPayload();
	if (!CanEdit() || !dragged || !dragged->IsDataType(s_AssetPayload))
		return;
	const AssetId asset = *static_cast<const AssetId*>(dragged->Data);
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(asset);
	const bool isPrefab = entry && entry->Kind == Prefab::s_AssetKind,
			   isPicture = entry && entry->Kind == Texture::s_AssetKind;
	if (isPrefab && IsCanvas(asset))
		return DropCanvas(asset);
	const char* problem = WhyNoCanvas();
	if (!problem && !isPicture && !(isPrefab && HasBox(asset)))
		problem = "Only textures and prefabs with a Box can be put here";
	if (ImGui::BeginTooltip())
	{
		ImGui::TextDisabled("%s", problem ? problem : "Makes a Canvas with this in it");
		ImGui::EndTooltip();
	}
	if (!ImGui::AcceptDragDropPayload(s_AssetPayload, ImGuiDragDropFlags_AcceptNoDrawDefaultRect) || problem)
		return;
	if (!Do("Interface.Create", Json::MakeObject({{"Kind", "Canvas"}}), true) || m_Sheets.empty())
		return;
	const vec2 middle = m_Sheets[0].Room / 2.0f; // Whoever puts them there ends the step.
	if (isPrefab)
		PutPrefab(asset, 0, middle);
	else
		MakeAt(Tool::Picture, m_Sheets[0].Corner + middle, asset);
}

// Something out of the Content Browser.
void InterfacePanel::AcceptDrop()
{
	if (m_Sheets.empty())
		return DropOnNothing();
	const ImGuiPayload* dragged = ImGui::GetDragDropPayload();
	if (!CanEdit() || !dragged || !dragged->IsDataType(s_AssetPayload))
		return;
	const AssetId asset = *static_cast<const AssetId*>(dragged->Data);
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(asset);
	if (entry && entry->Kind == Prefab::s_AssetKind && IsCanvas(asset)) // It lies on none.
		return DropCanvas(asset);
	const vec2 paper = ToVec(m_Paper.ToPaper(ImGui::GetIO().MousePos));
	const std::optional<size_t> sheet = SheetAt(paper);
	const bool isPrefab = entry && entry->Kind == Prefab::s_AssetKind,
			   isKnown = entry && (isPrefab || entry->Kind == Texture::s_AssetKind || entry->Kind == Font::s_AssetKind);
	const auto labelHere = [&]
	{
		const std::vector<Entity> boxes =
			sheet ? BoxesAt(m_Map->Sheets()[*sheet], OnSheet(*sheet, paper)) : std::vector<Entity>();
		return boxes.empty() ? EntityId() : LabelOf(Scene(), boxes.back());
	};
	const bool isFont = entry && entry->Kind == Font::s_AssetKind;
	const char* note = !isKnown                 ? "Only textures, fonts and prefabs with a Box can be put here"
					   : !sheet                 ? "Drop it on a Canvas"
					   : isFont && !labelHere() ? "Drop it on a text"
					   : isFont                 ? "The text gets this font"
					   : isPrefab               ? "Puts a copy here"
												: "Makes a Picture of it";
	if (ImGui::BeginTooltip()) // Goes on in the one that hangs on the pointer.
	{
		ImGui::TextDisabled("%s", note);
		ImGui::EndTooltip();
	}
	if (!ImGui::AcceptDragDropPayload(s_AssetPayload, ImGuiDragDropFlags_AcceptNoDrawDefaultRect) || !isKnown || !sheet)
		return;
	if (isFont)
	{
		if (const EntityId label = labelHere())
			Do("Component.Set", Json::MakeObject({{"Entities", Json::MakeArray({label.ToText()})},
									{"Component", "Label"}, {"Values", Json::MakeObject({{"Font", asset.ToText()}})}}));
	}
	else if (isPrefab)
		PutPrefab(asset, *sheet, OnSheet(*sheet, paper));
	else
		MakeAt(Tool::Picture, paper, asset);
}

bool InterfacePanel::HasBox(AssetId prefab) const // Or cannot be read, which is said when it is put somewhere.
{
	const Result<std::shared_ptr<const PrefabContent>> content = m_Workspace.Edited.Prefabs().Get(prefab);
	return !content || (*content)->Entities->Has<Engine::Box>((*content)->Root);
}

void InterfacePanel::PutPrefab(AssetId prefab, size_t sheet, vec2 point)
{
	if (!HasBox(prefab))
	{
		const AssetEntry* entry = m_Workspace.Edited.Assets().Find(prefab);
		m_Workspace.Say(std::format("{} has no Box, so it belongs into the world and not on a Canvas",
							entry ? entry->Name : "This prefab"),
			LogLevel::Warning);
		return;
	}
	const Target target = TargetAt(sheet, point, {});
	const std::optional<Json> made =
		Do("Prefab.Place", Json::MakeObject({{"Prefab", prefab.ToText()}, {"Parent", target.Parent.ToText()}}), true);
	const std::optional<EntityId> id = made ? EntityId::Parse(made->Find("Entity")->AsString()) : std::nullopt;
	if (id)
	{
		if (target.Slot)
			Do("Entity.Reparent",
				Json::MakeObject({{"Entities", Json::MakeArray({id->ToText()})}, {"Parent", target.Parent.ToText()},
					{"Index", target.Slot->Index}}),
				true);
		else if (const std::optional<BoxSpot> spot = m_Map->SpotOf(Scene().Find(*id)))
		{
			Send({{*id, {glm::round(point - spot->Size / 2.0f), spot->Size}}});
			AnchorByPlace(*id);
		}
		Choose({*id});
	}
	m_Workspace.EndDrag();
}

// --- the keys and what the menus do ---

void InterfacePanel::PickAll()
{
	const World& world = Scene();
	std::vector<uint32_t> all;
	const Entity active = EntityOf(m_View.Active);
	const auto add = [&](Entity parent)
	{
		for (const Entity child : world.ChildrenOf(parent))
			if (const BoxPlace* box = m_Map->Find(child); box && box->IsShown)
				all.push_back(NumberOf(world.IdOf(child)));
	};
	if (active != Entity::None && m_Map->Find(active) && world.ParentOf(active) != Entity::None)
		add(world.ParentOf(active));
	else if (active != Entity::None && m_Parts->IsFolder(active))
	{
		for (const size_t sheet : SheetsIn(IdOf(m_View.Active)))
			all.push_back(NumberOf(m_Sheets[sheet].Id));
	}
	else if (active != Entity::None)
		add(active);
	else
		for (const InterfaceMap::Sheet& sheet : m_Map->Sheets())
			add(sheet.Top);
	if (!all.empty())
		m_View.PickAll(std::move(all));
}

void InterfacePanel::CopyPicked()
{
	m_CopiedFrom = PickedIds();
	const std::optional<Json> made =
		Do("Entity.Duplicate", Json::MakeObject({{"Entities", ToJson(m_CopiedFrom)}}), true);
	if (!made)
		return;
	std::vector<EntityId> ids;
	for (const Json& id : made->Find("Entities")->AsArray())
		ids.push_back(EntityId::Parse(id.AsString()).value_or(EntityId()));
	m_Copies = ids;
	Choose(std::move(ids));
	Refresh();
	m_IsCopy = true;
}

void InterfacePanel::Duplicate()
{
	CopyPicked();
	if (!m_IsCopy || !PickedBoxes().empty())
		return;
	PutCanvasesAside();
	m_IsCopy = false;
	m_Workspace.EndDrag();
}

// Out of the menu nothing hangs on the pointer afterwards.
void InterfacePanel::DuplicateAside()
{
	Duplicate();
	if (!std::exchange(m_IsCopy, false))
		return;
	PutAside(PickedBoxes());
	m_Workspace.EndDrag();
}

void InterfacePanel::PutAside(std::span<const EntityId> ids)
{
	const World& world = Scene();
	std::vector<std::pair<EntityId, BoxSpot>> spots;
	for (const EntityId id : ids)
		if (const Entity entity = world.Find(id); m_Map->Find(entity) && !m_Map->RoomOf(entity).IsStack)
			spots.push_back({id, *m_Map->SpotOf(entity)});
	const size_t sheet = spots.empty() ? m_Sheets.size() : SheetOf(spots[0].first);
	if (sheet == m_Sheets.size())
		return;
	const float step = std::max(std::round(m_Sheets[sheet].Room.y / 54), 2.0f);
	const auto coversAnother = [&](float by)
	{
		return std::ranges::any_of(spots,
			[&](const auto& one)
			{
				return std::ranges::any_of(world.ChildrenOf(world.ParentOf(world.Find(one.first))),
					[&](Entity sibling)
					{
						const std::optional<BoxSpot> spot = m_Map->SpotOf(sibling);
						return spot && std::ranges::find(ids, world.IdOf(sibling)) == ids.end() &&
							   glm::all(glm::lessThan(glm::abs(spot->Low - one.second.Low - by), vec2(0.5f))) &&
							   glm::all(glm::lessThan(glm::abs(spot->Size - one.second.Size), vec2(0.5f)));
					});
			});
	};
	float by = 0;
	while (coversAnother(by))
		by += step;
	if (by == 0)
		return;
	for (auto& [id, spot] : spots)
		spot.Low += by;
	Send(spots);
}

void InterfacePanel::Remove(bool isCut)
{
	if (m_PickedArrow)
		return RemoveLink(*m_PickedArrow);
	if (isCut)
		return Cut();
	const std::vector<EntityId> ids = PickedIds();
	if (!ids.empty())
		Do("Entity.Delete", Json::MakeObject({{"Entities", ToJson(ids)}}));
	m_View.Pick(0);
}

void InterfacePanel::Copy() const
{
	const std::vector<EntityId> boxes = PickedBoxes();
	if (boxes.empty()) // What was copied before stays.
	{
		if (m_View.Active)
			m_Workspace.Say("A Canvas lies in nothing, so it cannot be pasted. Duplicate (Ctrl+D) makes another one");
		return;
	}
	m_Copied = boxes;
	m_IsCut = false;
	m_Workspace.Say(m_Copied.size() == 1 ? "Copied" : std::format("Copied {} items", m_Copied.size()));
}

void InterfacePanel::Cut()
{
	Copy();
	if (PickedBoxes().empty())
		return;
	m_IsCut = true;
	m_Workspace.Say("It goes where it is pasted");
}

InterfacePanel::Target InterfacePanel::TargetForPaste() const
{
	const Entity active = EntityOf(m_View.Active);
	if (active != Entity::None && m_Map->Find(active) && Scene().ParentOf(active) != Entity::None)
		return {.Parent = Scene().IdOf(Scene().ParentOf(active))};
	return {.Parent = IdOf(m_View.Active)};
}

void InterfacePanel::Paste(vec2 at)
{
	if (m_Sheets.empty())
		return;
	const std::optional<size_t> sheet = SheetAt(at);
	Target target = TargetForPaste();
	if (!target.Parent || (sheet && *sheet != SheetOf(target.Parent)))
		target.Parent = m_Sheets[sheet.value_or(0)].Id;
	PasteInto(target);
}

void InterfacePanel::PasteAt(vec2 paper)
{
	const std::optional<size_t> sheet = SheetAt(paper);
	if (!sheet)
		return Paste(paper);
	const vec2 point = OnSheet(*sheet, paper);
	PasteInto(TargetAt(*sheet, point, {}), point);
}

void InterfacePanel::PasteInto(const Target& target, std::optional<vec2> middle)
{
	const World& world = Scene();
	std::vector<EntityId> ids = m_Copied;
	std::erase_if(ids, [&](EntityId id) { return world.Find(id) == Entity::None; });
	if (ids.empty() || world.Find(target.Parent) == Entity::None)
		return;
	if (!m_IsCut)
	{
		const std::optional<Json> made = Do("Entity.Duplicate", Json::MakeObject({{"Entities", ToJson(ids)}}), true);
		if (!made)
			return;
		ids.clear();
		for (const Json& id : made->Find("Entities")->AsArray())
			ids.push_back(EntityId::Parse(id.AsString()).value_or(EntityId()));
	}
	// The same numbers in another Canvas or Box are the same place there.
	const bool isThere = Do("Entity.Reparent",
		Json::MakeObject({{"Entities", ToJson(ids)}, {"Parent", target.Parent.ToText()},
			{"Index", target.Slot ? target.Slot->Index : -1}, {"KeepPlace", false}}),
		true)
							 .has_value();
	if (!isThere) // That was said. What was cut waits for a better place.
	{
		if (!m_IsCut)
			Do("Entity.Delete", Json::MakeObject({{"Entities", ToJson(ids)}}), true);
		m_Workspace.EndDrag();
		return;
	}
	if (m_IsCut)
		m_Copied.clear();
	if (middle)
	{
		std::vector<std::pair<EntityId, BoxSpot>> spots;
		for (const EntityId id : ids)
			if (const Entity entity = world.Find(id); m_Map->Find(entity) && !m_Map->RoomOf(entity).IsStack)
				spots.push_back({id, *m_Map->SpotOf(entity)});
		if (!spots.empty())
		{
			BoxSpot all = spots[0].second;
			for (const auto& [id, spot] : spots)
				all = Joined(all, spot);
			const vec2 by = glm::round(*middle - all.Size / 2.0f) - all.Low;
			for (auto& [id, spot] : spots)
				spot.Low += by;
			Send(spots);
		}
	}
	else
		PutAside(ids);
	m_Workspace.EndDrag();
	Choose(std::move(ids));
}

void InterfacePanel::OpenMenuFor(ImVec2 at)
{
	if (const std::optional<size_t> arrow = !HoldAt(at) && CanEdit() ? ArrowAt(at) : std::nullopt)
	{
		PickArrow(m_Arrows[*arrow].Of);
		return Open(Menu::Link, at);
	}
	m_HotHold = {};
	m_Hot = HotAt(at); // What lies there, and not the handle of something beside it,
	if (const Hold hold = HoldAt(at); !m_Hot && hold && !hold.Turns)
		m_Hot = m_View.Active; // unless there is only that.
	if (m_Hot && !m_View.IsPicked(m_Hot))
		m_View.Pick(m_Hot);
	if (m_Hot && m_Map->Find(EntityOf(m_Hot)))
		Open(Menu::Boxes, at);
	else if (m_Hot)
		Open(m_Parts->IsFolder(EntityOf(m_Hot)) ? Menu::Folder : Menu::Canvas, at);
	else if (CanEdit())
		Open(Menu::Add, at);
}

void InterfacePanel::OpenRename()
{
	m_Workspace.WantsToRename = CanEdit(); // Not with the action, which would bring this page to the front once more.
}

bool InterfacePanel::PutToolAway()
{
	const bool wasUsed = m_Tool != Tool::Select || m_LinkToFill || m_PickedArrow;
	m_Tool = Tool::Select;
	m_LinkToFill.reset();
	m_PickedArrow.reset();
	return wasUsed;
}

void InterfacePanel::PickParent()
{
	const Entity active = EntityOf(m_View.Active);
	if (active == Entity::None)
		return;
	if (const Entity parent = Scene().ParentOf(active); parent != Entity::None && m_Parts->Contains(parent))
		Choose({Scene().IdOf(parent)});
}

void InterfacePanel::PickChild()
{
	const Entity active = EntityOf(m_View.Active);
	if (active == Entity::None)
		return;
	if (const EntityId label = LabelOf(Scene(), active); label == IdOf(m_View.Active) && CanEdit())
		return EditText(label);
	for (const Entity child : Scene().ChildrenOf(active))
		if (m_Map->Find(child) || m_Parts->IsFolder(child) || Scene().Has<Engine::Canvas>(child))
			return m_View.Pick(NumberOf(Scene().IdOf(child)));
}

void InterfacePanel::PickNext(int by)
{
	const World& world = Scene();
	const Entity active = EntityOf(m_View.Active);
	if (active == Entity::None)
		return;
	std::vector<Entity> siblings;
	for (const Entity sibling : world.ChildrenOf(world.ParentOf(active)))
		if (m_Map->Find(sibling) || m_Parts->IsFolder(sibling) ||
			std::ranges::find(m_Sheets, world.IdOf(sibling), &PlacedSheet::Id) != m_Sheets.end())
			siblings.push_back(sibling);
	const auto at = std::ranges::find(siblings, active);
	if (at == siblings.end())
		return;
	const auto count = std::ptrdiff_t(siblings.size());
	m_View.Pick(NumberOf(world.IdOf(siblings[size_t(((at - siblings.begin()) + by + count) % count)])));
}

void InterfacePanel::GoThroughBoxes()
{
	const auto isPressed = [](ImGuiKeyChord keys) { return ImGui::IsKeyChordPressed(keys); };
	if (isPressed(ImGuiMod_Shift | ImGuiKey_Enter) || isPressed(ImGuiKey_Backspace))
		PickParent();
	else if (isPressed(ImGuiKey_Enter))
		PickChild();
	else if (isPressed(ImGuiKey_Tab))
		PickNext(1);
	else if (isPressed(ImGuiMod_Shift | ImGuiKey_Tab))
		PickNext(-1);
}

void InterfacePanel::UseOwnKeys()
{
	const auto isPressed = [](ImGuiKeyChord keys) { return ImGui::IsKeyChordPressed(keys); };
	const bool isListInUse = IsListInUse(); // Then those keys go through the outliner.
	if (!isListInUse)
		GoThroughBoxes();
	if (!CanEdit())
		return;
	for (int i = 0; i < int(Tool::Count); i++)
		if (const ToolText& text = TextOfTool(Tool(i)); text.Key != ImGuiKey_None && isPressed(text.Key))
		{
			if (const char* problem = Tool(i) == Tool::Canvas ? WhyNoCanvas() : nullptr)
				m_Workspace.Say(problem, LogLevel::Warning);
			else
				ChooseTool(Tool(i));
		}
	if (isPressed(ImGuiMod_Ctrl | ImGuiKey_G) && m_View.Active)
	{
		if (!MovesSheets())
			Wrap("Box");
		else if (const char* problem = WhyNoCanvas())
			m_Workspace.Say(problem, LogLevel::Warning);
		else
			MakeFolder();
	}
	if (isPressed(ImGuiKey_RightBracket))
		Order(1);
	else if (isPressed(ImGuiKey_LeftBracket))
		Order(-1);
	else if (isPressed(ImGuiMod_Shift | ImGuiKey_RightBracket))
		Order(1, true);
	else if (isPressed(ImGuiMod_Shift | ImGuiKey_LeftBracket))
		Order(-1, true);
	// The arrow keys, which go on for as long as they are held.
	vec2 by(0);
	const auto add = [&](ImGuiKey key, vec2 way)
	{
		if (ImGui::IsKeyPressed(key, true))
			by += way;
	};
	add(ImGuiKey_LeftArrow, {-1, 0});
	add(ImGuiKey_RightArrow, {1, 0});
	add(ImGuiKey_UpArrow, {0, -1});
	add(ImGuiKey_DownArrow, {0, 1});
	if (by == vec2(0) || isListInUse || !m_View.Active)
		return;
	if (MovesSheets())
		return NudgeSheets(by * (ImGui::GetIO().KeyShift ? 10.0f : 1.0f));
	const std::vector<Entity> picked = PickedEntities();
	if (picked.empty())
		return;
	if (m_Map->RoomOf(picked.back()).IsStack)
		return StepInStack(by);
	std::vector<std::pair<EntityId, BoxSpot>> spots;
	for (const Entity entity : picked)
		if (!m_Map->RoomOf(entity).IsStack)
		{
			const BoxSpot spot = *m_Map->SpotOf(entity);
			spots.push_back(
				{Scene().IdOf(entity), {spot.Low + by * (ImGui::GetIO().KeyShift ? 10.0f : 1.0f), spot.Size}});
		}
	Send(spots);
	m_IsNudging = true;
}

// There they change places: by one along the row, and by a whole line across a grid.
void InterfacePanel::StepInStack(vec2 way)
{
	const World& world = Scene();
	const Entity moved = PickedEntities().back(), parent = world.ParentOf(moved);
	const Stack& stack = *world.TryGet<Stack>(parent);
	const int along = stack.Direction == StackDirection::Row ? 0 : 1, line = std::max(stack.PerLine, 0);
	int by = int(way[along]);
	if (by == 0 && line > 0)
	{
		by = int(way[1 - along]) * line;
		const int now = int(world.IndexOf(moved)), last = int(world.ChildrenOf(parent).size()) - 1;
		if (std::clamp(now + by, 0, last) / line == now / line) // It is in the first line, or in the last.
			return;
	}
	if (by == 0)
		return;
	Order(by, false, true);
	m_IsNudging = true;
}

void InterfacePanel::EndNudge() // All of one press is one step.
{
	const bool isHeld = ImGui::IsKeyDown(ImGuiKey_LeftArrow) || ImGui::IsKeyDown(ImGuiKey_RightArrow) ||
						ImGui::IsKeyDown(ImGuiKey_UpArrow) || ImGui::IsKeyDown(ImGuiKey_DownArrow);
	if (m_IsNudging && !isHeld)
	{
		m_IsNudging = false;
		m_Workspace.EndDrag();
	}
}

} // namespace Engine::Editor::Ui
