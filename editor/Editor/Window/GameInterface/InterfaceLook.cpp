// How the canvas of the Interface page looks: the picture of the Screens, and over it what is selected and what the
// mouse is doing.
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

constexpr ImU32 s_LineColor = IM_COL32(255, 92, 160, 255); // Of what is in line, and how far apart things are.

std::string NumberOfUnits(float value)
{
	const float shown = std::round(value * 10) / 10;
	return shown == std::round(shown) ? std::format("{:.0f}", shown) : std::format("{:.1f}", shown);
}

void DrawDashes(ImDrawList* list, ImVec2 from, ImVec2 to, ImU32 color)
{
	const float length = DistanceOf(from, to), step = Pixels(4);
	const ImVec2 way(length > 0 ? (to.x - from.x) / length : 0, length > 0 ? (to.y - from.y) / length : 0);
	for (float at = 0; at < length; at += 2 * step)
	{
		const float end = std::min(at + step, length);
		list->AddLine({from.x + way.x * at, from.y + way.y * at}, {from.x + way.x * end, from.y + way.y * end}, color,
			std::max(1.0f, Pixels(1)));
	}
}

} // namespace

ImVec2 InterfacePanel::ToScreen(size_t sheet, vec2 point) const
{
	const ImVec2 corner = m_Paper.ToScreen(m_Sheets[sheet].Corner.x, m_Sheets[sheet].Corner.y);
	return {std::round(corner.x) + point.x * m_Paper.Unit, std::round(corner.y) + point.y * m_Paper.Unit};
}

void InterfacePanel::DrawThings()
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float line = std::max(1.0f, std::round(ThemeScale()));
	ImTextureID picture = ImTextureID_Invalid;
	if (m_Workspace.Frame.HasCard)
	{
		InterfacePictures::Wish wish{.Size = uvec2(std::max(m_Size.x, 1.0f), std::max(m_Size.y, 1.0f)),
			.Selected = m_Workspace.Selected(),
			.Ground = m_Workspace.Settings().Interface.Ground,
			.Around = s_CanvasGround,
			.IsStill = IsBusy()};
		for (size_t i = 0; i < m_Sheets.size(); i++)
		{
			const ImVec2 at = ToScreen(i, vec2(0));
			wish.Sheets.push_back({m_Sheets[i].Id, m_Sheets[i].Room,
				{.X = {m_Paper.Unit, 0}, .Y = {0, m_Paper.Unit}, .At = {at.x - m_Paper.Low.x, at.y - m_Paper.Low.y}}});
		}
		picture = m_Pictures.Prepare(m_Workspace.Edited, std::move(wish));
	}
	if (picture != ImTextureID_Invalid)
		list->AddImage(ImTextureRef(picture), m_Paper.Low, m_Paper.High);
	for (size_t i = 0; i < m_Sheets.size(); i++)
	{
		const ImVec2 low = ToScreen(i, vec2(0)), high = ToScreen(i, m_Sheets[i].Room);
		if (picture == ImTextureID_Invalid)
		{
			list->AddRectFilled(low, high, s_NodeBody);
			for (const BoxPlace& box : m_Map->Sheets()[i].Layout.Boxes)
				if (box.IsShown)
					DrawOutline(i, box.Place, box.Size, s_Colors.EdgeHot, line);
		}
		list->AddRect({low.x - 1, low.y - 1}, {high.x + 1, high.y + 1}, s_Colors.Edge, 0, 1);
		DrawTitle(i);
	}

	// What the pointer is over, and what is selected.
	const auto outline = [&](uint32_t number, ImU32 color, float width)
	{
		const Entity entity = EntityOf(number);
		if (entity == Entity::None)
			return;
		const size_t sheet = SheetOf(IdOf(number));
		if (sheet == m_Sheets.size())
			return;
		if (const BoxPlace* box = m_Map->Find(entity))
			DrawOutline(sheet, box->Place, box->Size, color, width);
		else
			DrawOutline(sheet, {}, m_Sheets[sheet].Room, color, width);
	};
	if (m_Hot && !m_View.IsPicked(m_Hot) && m_Act != Act::Box)
		outline(m_Hot, s_Colors.AccentHot, 2 * line);
	for (const uint32_t number : m_View.Picked)
		outline(number, s_Colors.Accent, number == m_View.Active || m_View.Picked.size() == 1 ? 2 * line : line);
	if (m_Pulling == Pulling::New)
	{
		if (m_NewTarget.Parent)
			outline(NumberOf(m_NewTarget.Parent), s_Colors.AccentHot, line);
		if (m_NewTarget.Slot)
			list->AddLine(ToScreen(m_NewSheet, m_NewTarget.Slot->From), ToScreen(m_NewSheet, m_NewTarget.Slot->To),
				s_LineColor, Pixels(3));
		const ImVec2 at = m_Paper.ToScreen(0, 0);
		const auto onPaper = [&](vec2 point)
		{
			return m_NewSheet < m_Sheets.size() && m_Tool != Tool::Screen
					   ? ToScreen(m_NewSheet, point)
					   : ImVec2(at.x + point.x * m_Paper.Unit, at.y + point.y * m_Paper.Unit);
		};
		if (m_HasPulled)
			DrawBox(list, onPaper(m_New.Low), onPaper(m_New.Low + m_New.Size));
	}
	if (m_Act == Act::Move || m_Act == Act::Grab)
		DrawTarget();
	else if (m_Pulling == Pulling::Nothing && m_Act == Act::None && ImGui::GetIO().KeyAlt)
		DrawDistances();
	if (m_LinesOn < m_Sheets.size())
		for (const BoxGuide& guide : m_Lines)
			DrawLine(m_LinesOn, guide);
	if (m_Act == Act::None || m_Act == Act::Press || m_Pulling != Pulling::Nothing)
	{
		DrawAnchor();
		DrawHolds();
	}
}

void InterfacePanel::DrawOnTop()
{
	if (!CanEdit())
	{
		const char* note = "The game that is played. Stop it to change something";
		const ImVec2 low(m_Paper.Low.x + Pixels(8), m_Paper.High.y - Pixels(32)),
			high(low.x + TextWidth(note) + Pixels(20), low.y + Pixels(24));
		ImDrawList* list = ImGui::GetWindowDrawList();
		list->AddRectFilled(low, high, s_Colors.Glass, Pixels(12));
		TextIn(list, {low.x + Pixels(10), low.y}, high, note, s_Colors.Text);
	}
	if (m_Written)
		DrawTextField();
}

void InterfacePanel::DrawHint()
{
	if (m_Pulling == Pulling::New && m_HasPulled)
	{
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		DrawTag({mouse.x, mouse.y + Pixels(28)},
			std::format("{} x {}", NumberOfUnits(m_New.Size.x), NumberOfUnits(m_New.Size.y)), s_Colors.Accent);
	}
	if (m_Pulling == Pulling::Turn && m_Changed.size() == 1)
		if (const Engine::Box* box = Scene().TryGet<Engine::Box>(Scene().Find(m_Changed[0].Id)))
		{
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			DrawTag({mouse.x, mouse.y + Pixels(28)}, std::format("{}°", NumberOfUnits(box->Turn)), s_Colors.Accent);
		}
}

std::vector<MapBox> InterfacePanel::BoxesOnMap()
{
	std::vector<MapBox> boxes;
	for (const PlacedSheet& sheet : m_Sheets)
	{
		const vec2 high = sheet.Corner + sheet.Room;
		boxes.push_back({{sheet.Corner.x, sheet.Corner.y}, {high.x, high.y},
			m_View.IsPicked(NumberOf(sheet.Id)) ? s_Colors.Accent : s_Colors.Edge});
	}
	return boxes;
}

bool InterfacePanel::NeedsMap() const
{
	// On a small page, as below the viewport, it would lie over a good part of the Screens.
	if (m_Paper.High.y - m_Paper.Low.y < Pixels(320) || m_Paper.High.x - m_Paper.Low.x < Pixels(560))
		return false;
	for (size_t i = 0; i < m_Sheets.size(); i++)
		if (const ImVec2 low = ToScreen(i, vec2(0)), high = ToScreen(i, m_Sheets[i].Room);
			low.x < m_Paper.Low.x || low.y < m_Paper.Low.y || high.x > m_Paper.High.x || high.y > m_Paper.High.y)
			return true;
	return false;
}

void InterfacePanel::DrawTitle(size_t index)
{
	const PlacedSheet& sheet = m_Sheets[index];
	const ImVec2 low = ToScreen(index, vec2(0)), high = ToScreen(index, sheet.Room);
	const float top = low.y - Pixels(24), wide = std::max(high.x - low.x, Pixels(40));
	const Entity entity = Scene().Find(sheet.Id);
	const Screen* screen = Scene().TryGet<Screen>(entity);
	const uint32_t number = NumberOf(sheet.Id);
	const ImU32 color = m_View.IsPicked(number) ? s_Colors.AccentText
						: m_Hot == number       ? s_Colors.Bright
												: s_Colors.Dim;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const std::string size = std::format("{:.0f} x {:.0f}", sheet.Room.x, sheet.Room.y);
	const float beside = TextWidth(size) + Pixels(10);
	const std::string& name = Scene().NameOf(entity);
	const bool hasSize = wide > beside + TextWidth(name) + Pixels(30);
	const Icon icon = screen && !screen->IsShown ? Icon::EyeOff : screen ? Icon::Screen : Icon::Frame;
	DrawIcon(list, icon, {low.x, top + Pixels(4)}, Pixels(15), color);
	TextIn(list, {low.x + Pixels(20), top}, {low.x + wide - (hasSize ? beside : 0), top + Pixels(23)}, name, color);
	if (hasSize)
		TextIn(list, {high.x - beside, top}, {high.x, top + Pixels(23)}, size, s_Colors.Faint, 1);
	NamePlace({low.x + Pixels(10), top + Pixels(12)}, ("sheet " + name).c_str());
	for (const BoxPlace& box : m_Map->Sheets()[index].Layout.Boxes)
		if (box.IsShown)
			NamePlace(ToScreen(index, box.Place(box.Size / 2.0f)), ("box " + Scene().NameOf(box.Source)).c_str());
}

void InterfacePanel::DrawOutline(size_t sheet, const FlatPlace& place, vec2 size, ImU32 color, float width) const
{
	const ImVec2 points[] = {ToScreen(sheet, place(vec2(0))), ToScreen(sheet, place({size.x, 0})),
		ToScreen(sheet, place(size)), ToScreen(sheet, place({0, size.y}))};
	ImDrawList* list = ImGui::GetWindowDrawList();
	if (place.IsUpright())
		list->AddRect({std::floor(points[0].x), std::floor(points[0].y)},
			{std::ceil(points[2].x), std::ceil(points[2].y)}, color, 0, width);
	else
		list->AddPolyline(points, 4, color, width, ImDrawFlags_Closed);
}

void InterfacePanel::DrawHolds() const
{
	const std::optional<Around> around = AroundPicked();
	if (!around)
		return;
	const auto at = [&](float x, float y) { return ToScreen(around->Sheet, around->Place(vec2(x, y) * around->Size)); };
	ImDrawList* list = ImGui::GetWindowDrawList();
	if (m_View.Picked.size() > 1)
		DrawOutline(
			around->Sheet, around->Place, around->Size, s_Colors.Accent, std::max(1.0f, std::round(ThemeScale())));
	if (CanEdit())
	{
		const float half = std::round(Pixels(3.5f));
		const float wide = DistanceOf(at(0, 0), at(1, 0)), high = DistanceOf(at(0, 0), at(0, 1));
		for (const float y : {0.0f, 0.5f, 1.0f})
			for (const float x : {0.0f, 0.5f, 1.0f})
			{
				const bool isMiddle = x == 0.5f || y == 0.5f;
				if ((x == 0.5f && y == 0.5f) || (x == 0.5f && wide < Pixels(48)) || (y == 0.5f && high < Pixels(48)))
					continue;
				const ImVec2 middle = at(x, y);
				NamePlace(middle, std::format("hold {:g} {:g}", x, y).c_str());
				const float r = isMiddle ? half - 1 : half;
				const ImVec2 low(std::round(middle.x) - r, std::round(middle.y) - r), top(low.x + 2 * r, low.y + 2 * r);
				list->AddRectFilled(low, top, IM_COL32_WHITE, Pixels(1));
				list->AddRect(low, top, s_Colors.Accent, Pixels(1), std::max(1.0f, Pixels(1.2f)));
			}
	}
	float lowest = -FLT_MAX, left = FLT_MAX, right = -FLT_MAX;
	for (const vec2 corner : {vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(1, 1)})
	{
		const ImVec2 point = at(corner.x, corner.y);
		lowest = std::max(lowest, point.y);
		left = std::min(left, point.x);
		right = std::max(right, point.x);
	}
	if (!m_Written)
		DrawTag({(left + right) / 2, lowest + Pixels(17)},
			std::format("{} x {}", NumberOfUnits(around->Size.x), NumberOfUnits(around->Size.y)), s_Colors.Accent);
}

// A line of dashes to each edge that it keeps its distance from, and to the middle.
void InterfacePanel::DrawAnchor() const
{
	const std::vector<Entity> picked = PickedEntities();
	if (picked.size() != 1)
		return;
	const BoxRoom room = m_Map->RoomOf(picked[0]);
	const BoxPlace& box = *m_Map->Find(picked[0]);
	const size_t sheet = SheetOf(Scene().IdOf(picked[0]));
	if (room.IsStack || sheet == m_Sheets.size())
		return;
	const AnchorSides sides = SidesOf(box.Component->Anchor);
	const vec2 low = box.Low, high = box.Low + box.Size, middle = (low + high) / 2.0f;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImU32 color = Fade(s_Colors.AccentHot, 0.8f);
	const auto line = [&](vec2 from, vec2 to)
	{
		const ImVec2 a = ToScreen(sheet, room.Place(from)), b = ToScreen(sheet, room.Place(to));
		if (DistanceOf(a, b) < Pixels(3))
			return;
		DrawDashes(list, a, b, color);
		list->AddCircleFilled(b, Pixels(2.5f), color);
	};
	if (sides.IsStretchedX || sides.At.x == 0)
		line({low.x, middle.y}, {0, middle.y});
	if (sides.IsStretchedX || sides.At.x == 1)
		line({high.x, middle.y}, {room.Size.x, middle.y});
	if (!sides.IsStretchedX && sides.At.x == 0.5f)
		line(middle, {room.Size.x / 2, middle.y});
	if (sides.IsStretchedY || sides.At.y == 0)
		line({middle.x, low.y}, {middle.x, 0});
	if (sides.IsStretchedY || sides.At.y == 1)
		line({middle.x, high.y}, {middle.x, room.Size.y});
	if (!sides.IsStretchedY && sides.At.y == 0.5f)
		line(middle, {middle.x, room.Size.y / 2});
}

void InterfacePanel::DrawTarget() const
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	if (m_Ghost && m_AroundBefore) // It goes back into its row, or somewhere else, when it is let go.
		for (const Start& start : m_Changed)
			if (start.IsInStack)
			{
				FlatPlace place = start.Pulled.Own;
				place.At += *m_Ghost;
				DrawOutline(m_AroundBefore->Sheet, place, start.Pulled.Spot.Size, s_Colors.AccentHot,
					std::max(1.0f, Pixels(1.5f)));
			}
	if (!m_Target || !m_HasPulled || (!m_Target->IsOther && !m_Target->Slot))
		return;
	const World& world = Scene();
	const Entity parent = world.Find(m_Target->Parent);
	if (parent == Entity::None)
		return;
	const BoxPlace* box = m_Map->Find(parent);
	const float width = std::max(1.0f, Pixels(2));
	if (box)
		DrawOutline(m_Target->Sheet, box->Place, box->Size, s_LineColor, width);
	else
		DrawOutline(m_Target->Sheet, {}, m_Sheets[m_Target->Sheet].Room, s_LineColor, width);
	if (m_Target->Slot)
		list->AddLine(ToScreen(m_Target->Sheet, m_Target->Slot->From), ToScreen(m_Target->Sheet, m_Target->Slot->To),
			s_LineColor, Pixels(3));
	if (m_Target->IsOther)
	{
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		DrawTag({mouse.x, mouse.y + Pixels(30)}, std::format("into {}", world.NameOf(parent)), s_LineColor);
	}
}

void InterfacePanel::DrawDistances() const
{
	const std::optional<Around> around = AroundPicked();
	if (!around || !around->Place.IsUpright())
		return;
	const vec2 low = around->Place(vec2(0)), high = around->Place(around->Size);
	vec2 from(0), to = m_Sheets[around->Sheet].Room; // To the edges of the Screen, or of what the pointer is over.
	const Entity hot = EntityOf(m_Hot);
	const BoxPlace* other = hot == Entity::None || m_View.IsPicked(m_Hot) ? nullptr : m_Map->Find(hot);
	if (other && SheetOf(IdOf(m_Hot)) == around->Sheet && other->Place.IsUpright())
	{
		from = other->Place(vec2(0));
		to = other->Place(other->Size);
	}
	ImDrawList* list = ImGui::GetWindowDrawList();
	const auto measure = [&](int axis, float a, float b, float across)
	{
		if (std::abs(a - b) < 0.05f)
			return;
		vec2 begin(across), end(across);
		begin[axis] = a;
		end[axis] = b;
		const ImVec2 one = ToScreen(around->Sheet, begin), two = ToScreen(around->Sheet, end);
		list->AddLine(one, two, s_LineColor, std::max(1.0f, Pixels(1)));
		DrawTag({(one.x + two.x) / 2, (one.y + two.y) / 2}, NumberOfUnits(std::abs(a - b)), s_LineColor);
	};
	for (int axis = 0; axis < 2; axis++)
	{
		const int across = 1 - axis;
		const float middle = (low[across] + high[across]) / 2;
		if (high[axis] <= from[axis]) // It lies before the other one,
			measure(axis, high[axis], from[axis], middle);
		else if (low[axis] >= to[axis]) // or after it,
			measure(axis, to[axis], low[axis], middle);
		else // or they are inside of each other.
		{
			measure(axis, from[axis], low[axis], middle);
			measure(axis, high[axis], to[axis], middle);
		}
	}
}

void InterfacePanel::DrawLine(size_t sheet, const BoxGuide& guide) const
{
	const vec2 from = guide.Axis == 0 ? vec2(guide.At, guide.From) : vec2(guide.From, guide.At),
			   to = guide.Axis == 0 ? vec2(guide.At, guide.To) : vec2(guide.To, guide.At);
	ImGui::GetWindowDrawList()->AddLine(
		ToScreen(sheet, from), ToScreen(sheet, to), s_LineColor, std::max(1.0f, Pixels(1)));
}

void InterfacePanel::DrawTag(ImVec2 middle, std::string_view text, ImU32 color) const
{
	const float width = TextWidth(text) + Pixels(10), height = Pixels(18);
	const ImVec2 low(std::floor(middle.x - width / 2), std::floor(middle.y - height / 2)),
		high(low.x + width, low.y + height);
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRectFilled(low, high, color, Pixels(4));
	TextIn(list, low, high, text, IM_COL32_WHITE, 0.5f);
}

} // namespace Engine::Editor::Ui
