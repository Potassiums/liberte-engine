// The arrows on the paper of the Interface page: from what a player clicks to the Canvas that this opens in the game.
// Here they are drawn, made and changed. What they do is the business of InterfacePlay, and what is known about them
// without a window that of CanvasLinks.
#include "Editor/Window/GameInterface/InterfacePanel.h"

#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <format>
#include <tuple>

namespace Engine::Editor::Ui
{

namespace
{

constexpr ImU32 s_LinkColor = IM_COL32(158, 134, 255, 255);  // Nothing else on the page has it.
constexpr float s_Head = 9, s_HandleAway = 22, s_Label = 20; // Points.

struct Edge // Of a rectangle on the screen.
{
	int Axis = 0;
	int Sign = 1;

	Edge Opposite() const { return {Axis, -Sign}; }
	ImVec2 Way() const { return Axis == 0 ? ImVec2(float(Sign), 0) : ImVec2(0, float(Sign)); } // Out of it.
	float At(const ImVec4& rect) const
	{
		return Axis == 0 ? (Sign > 0 ? rect.z : rect.x) : (Sign > 0 ? rect.w : rect.y);
	}
	ImVec2 Point(const ImVec4& rect, float along) const
	{
		return Axis == 0 ? ImVec2(At(rect), along) : ImVec2(along, At(rect));
	}
	float Low(const ImVec4& rect) const { return Axis == 0 ? rect.y : rect.x; } // Where it begins and ends.
	float High(const ImVec4& rect) const { return Axis == 0 ? rect.w : rect.z; }
	float Middle(const ImVec4& rect) const { return (Low(rect) + High(rect)) / 2; }
	float Within(const ImVec4& rect, float along) const // Not right at a corner.
	{
		const float middle = Middle(rect), edge = Pixels(14);
		return std::clamp(along, std::min(middle, Low(rect) + edge), std::max(middle, High(rect) - edge));
	}
};

// Where one leaves the first for the second.
Edge Towards(const ImVec4& from, const ImVec4& to)
{
	const float gaps[] = {to.x - from.z, from.x - to.z, to.y - from.w, from.y - to.w};
	const auto widest = int(std::ranges::max_element(gaps) - std::begin(gaps));
	return {widest / 2, widest % 2 == 0 ? 1 : -1};
}

ImVec2 Away(ImVec2 from, ImVec2 way, float by)
{
	return {from.x + way.x * by, from.y + way.y * by};
}

// Up to where the head begins. `out`: from the edge that it comes to.
std::vector<ImVec2> CurveBetween(ImVec2 from, ImVec2 way, ImVec2 to, ImVec2 out)
{
	const ImVec2 end = Away(to, out, Pixels(s_Head) * 0.8f);
	const float distance = DistanceOf(from, end), reach = std::clamp(distance * 0.4f, Pixels(10), Pixels(180));
	const int count = std::clamp(int(distance / 9), 10, 56);
	std::vector<ImVec2> line;
	for (int i = 0; i <= count; i++)
		line.push_back(
			ImBezierCubicCalc(from, Away(from, way, reach), Away(end, out, reach), end, float(i) / float(count)));
	return line;
}

void DrawArrow(ImDrawList* list, std::span<const ImVec2> line, ImVec2 out, ImU32 color, float points, bool isDashed)
{
	const float width = std::max(1.5f, Pixels(points)), head = Pixels(s_Head);
	const auto pass = [&](ImU32 ink, float wide)
	{
		if (!isDashed)
			return list->AddPolyline(line.data(), int(line.size()), ink, wide);
		float gone = 0;
		for (size_t i = 0; i + 1 < line.size(); i++)
		{
			if (std::fmod(gone, Pixels(16)) < Pixels(9))
				list->AddLine(line[i], line[i + 1], ink, wide);
			gone += DistanceOf(line[i], line[i + 1]);
		}
	};
	const ImVec2 tip = Away(line.back(), out, -head * 0.8f), base = Away(tip, out, head), side(out.y, out.x);
	const auto triangle = [&](ImU32 ink, float more)
	{
		const ImVec2 back = Away(base, out, more);
		list->AddTriangleFilled(Away(tip, out, -more * 1.5f), Away(back, side, head * 0.55f + more),
			Away(back, side, -head * 0.55f - more), ink);
	};
	constexpr ImU32 shade = IM_COL32(8, 8, 9, 150); // It goes over Canvases of any colour.
	pass(shade, width + Pixels(2));
	triangle(shade, Pixels(1));
	pass(color, width);
	triangle(color, 0);
	list->AddCircleFilled(line.front(), width + Pixels(2), shade);
	list->AddCircleFilled(line.front(), width + Pixels(1), color);
}

struct Port // Where an arrow touches the edge of a Canvas.
{
	size_t Sheet = 0;
	Edge At;
	float* Along = nullptr;
	float Low = 0, High = 0;
};

// Those at the same edge go apart, so that one can tell them from each other and click on them.
void Spread(std::vector<Port>& ports)
{
	const auto edgeOf = [](const Port& port) { return std::tuple(port.Sheet, port.At.Axis, port.At.Sign); };
	std::ranges::stable_sort(
		ports, {}, [&](const Port& port) { return std::tuple_cat(edgeOf(port), std::tuple(*port.Along)); });
	for (size_t first = 0, end = 0; first < ports.size(); first = end)
	{
		while (end < ports.size() && edgeOf(ports[end]) == edgeOf(ports[first]))
			end++;
		const float room = ports[first].High - ports[first].Low,
					apart = std::min(Pixels(18), room / float(std::max<size_t>(end - first - 1, 1)));
		for (size_t i = first + 1; i < end; i++)
			*ports[i].Along = std::max(*ports[i].Along, *ports[i - 1].Along + apart);
		*ports[end - 1].Along = std::min(*ports[end - 1].Along, ports[first].High);
		for (size_t i = end - 1; i-- > first;)
			*ports[i].Along = std::min(*ports[i].Along, *ports[i + 1].Along - apart);
	}
}

} // namespace

// --- where they are ---

InterfacePanel::LinkRef InterfacePanel::RefTo(EntityId from, size_t index) const
{
	const std::vector<CanvasLink>& links = Scene().TryGet<Engine::Canvas>(Scene().Find(from))->Links;
	return {from, index, links[index].To, links.size()};
}

const CanvasLink* InterfacePanel::LinkOf(const LinkRef& ref) const
{
	const Entity from = Scene().Find(ref.From);
	const Engine::Canvas* canvas = from == Entity::None ? nullptr : Scene().TryGet<Engine::Canvas>(from);
	if (!canvas || canvas->Links.size() != ref.Count || ref.Index >= ref.Count ||
		canvas->Links[ref.Index].To != ref.To || Scene().Find(ref.To) == Entity::None)
		return nullptr;
	return &canvas->Links[ref.Index];
}

ImVec4 InterfacePanel::BoundsOnScreen(EntityId id) const
{
	const size_t sheet = SheetOf(id);
	const BoxPlace* box = m_Map->Find(Scene().Find(id));
	ImVec2 low(FLT_MAX, FLT_MAX), high(-FLT_MAX, -FLT_MAX);
	for (const vec2 corner : {vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(1, 1)})
	{
		const ImVec2 at = ToScreen(sheet, box ? box->Place(corner * box->Size) : corner * m_Sheets[sheet].Room);
		low = ImMin(low, at);
		high = ImMax(high, at);
	}
	return {low.x, low.y, high.x, high.y};
}

void InterfacePanel::PlaceArrows()
{
	const LinkRef hot = m_HotArrow ? m_Arrows[*m_HotArrow].Of : LinkRef();
	m_Arrows.clear();
	if (m_PickedArrow && (!m_Workspace.Selected().empty() || !LinkOf(*m_PickedArrow)))
		m_PickedArrow.reset();
	if (m_LinkToFill && !LinkOf(*m_LinkToFill))
		m_LinkToFill.reset();
	if (EntityOf(m_Hot) == Entity::None) // A key may have deleted what is under the pointer.
		m_Hot = 0;
	const World& world = Scene();
	struct Ends
	{
		Edge Leaves;
		ImVec4 From, To, Item;
		bool IsFromItem = false;
		float Start = 0, End = 0;
	};
	std::vector<Ends> all;
	std::vector<std::pair<size_t, size_t>> sheets;
	const auto rectOf = [&](size_t sheet) { return BoundsOnScreen(m_Sheets[sheet].Id); };
	for (size_t i = 0; i < m_Sheets.size(); i++)
	{
		const Entity from = world.Find(m_Sheets[i].Id);
		const Engine::Canvas* canvas = world.TryGet<Engine::Canvas>(from);
		for (size_t k = 0; canvas && k < canvas->Links.size(); k++)
		{
			const CanvasLink& link = canvas->Links[k];
			const size_t to = size_t(std::ranges::find(m_Sheets, link.To, &PlacedSheet::Id) - m_Sheets.begin());
			if (to == m_Sheets.size() || to == i)
				continue;
			const Entity item = world.Find(link.By);
			const bool isThere = item != Entity::None && CanvasAround(world, item) == from;
			m_Arrows.push_back({.Of = RefTo(m_Sheets[i].Id, k), .To = link.To, .By = isThere ? link.By : EntityId()});
			Ends ends{.From = rectOf(i), .To = rectOf(to)};
			ends.Leaves = Towards(ends.From, ends.To);
			if (ends.Leaves.Axis == 1) // Their titles are above them.
			{
				ends.From.y -= Pixels(s_TitlePoints);
				ends.To.y -= Pixels(s_TitlePoints);
			}
			const BoxPlace* box = isThere ? m_Map->Find(item) : nullptr;
			ends.IsFromItem = box && box->IsShown;
			if (ends.IsFromItem)
				ends.Item = BoundsOnScreen(link.By);
			ends.Start = ends.Leaves.Middle(ends.IsFromItem ? ends.Item : ends.From);
			ends.End = ends.Leaves.Within(ends.To, ends.Start);
			all.push_back(ends);
			sheets.emplace_back(i, to);
		}
	}
	std::vector<Port> ports;
	for (size_t i = 0; i < all.size(); i++)
	{
		Ends& ends = all[i];
		const auto port = [&](size_t sheet, Edge edge, const ImVec4& rect, float& along)
		{ ports.push_back({sheet, edge, &along, edge.Within(rect, -FLT_MAX), edge.Within(rect, FLT_MAX)}); };
		if (!ends.IsFromItem)
			port(sheets[i].first, ends.Leaves, ends.From, ends.Start);
		port(sheets[i].second, ends.Leaves.Opposite(), ends.To, ends.End);
	}
	Spread(ports);
	for (size_t i = 0; i < all.size(); i++)
	{
		const Ends& ends = all[i];
		PlacedArrow& arrow = m_Arrows[i];
		const Edge comes = ends.Leaves.Opposite();
		arrow.Out = comes.Way();
		arrow.Line = CurveBetween(ends.Leaves.Point(ends.IsFromItem ? ends.Item : ends.From, ends.Start),
			ends.Leaves.Way(), comes.Point(ends.To, ends.End), arrow.Out);
		// Between the two Canvases, where it covers nothing.
		const float a = ends.Leaves.At(ends.From), b = comes.At(ends.To), gap = (b - a) * float(ends.Leaves.Sign);
		const auto coordinate = [&](ImVec2 at) { return ends.Leaves.Axis == 0 ? at.x : at.y; };
		arrow.Middle = *std::ranges::min_element(
			arrow.Line, {}, [&](ImVec2 at) { return std::abs(coordinate(at) - (a + b) / 2); });
		arrow.Words = arrow.By ? WordsOn(world, world.Find(arrow.By)) : "Choose an Item";
		const float label = Pixels(s_Label), wide = TextWidth(arrow.Words) + Pixels(34);
		arrow.HasWords = gap >= (ends.Leaves.Axis == 0 ? wide : label) + Pixels(24);
		if (gap < label + Pixels(8))
			continue;
		const ImVec2 half((arrow.HasWords ? wide : label) / 2, label / 2);
		arrow.Low = {std::floor(arrow.Middle.x - half.x), std::floor(arrow.Middle.y - half.y)};
		arrow.High = {arrow.Low.x + 2 * half.x, arrow.Low.y + 2 * half.y};
	}
	// It is still the one under the pointer, if a key has not taken it away.
	if (const size_t at = size_t(std::ranges::find(m_Arrows, hot, &PlacedArrow::Of) - m_Arrows.begin());
		at < m_Arrows.size())
		m_HotArrow = at;
	else
		m_HotArrow.reset();
}

std::optional<size_t> InterfacePanel::ArrowAt(ImVec2 screen) const
{
	std::optional<size_t> found;
	float nearest = Pixels(6);
	for (size_t i = 0; i < m_Arrows.size(); i++)
	{
		if (IsInside(screen, m_Arrows[i].Low, m_Arrows[i].High))
			return i;
		if (const float distance = DistanceTo(m_Arrows[i].Line, screen); distance < nearest)
		{
			nearest = distance;
			found = i;
		}
	}
	return found;
}

std::optional<ImVec2> InterfacePanel::LinkHandle() const
{
	if (!CanEdit() || m_Tool != Tool::Select || m_Written || m_LinkToFill || m_View.Picked.size() != 1 ||
		(m_Act != Act::None && m_Act != Act::Press) || (m_Sheets.size() < 2 && WhyNoCanvas()))
		return {};
	const EntityId id = IdOf(m_View.Active);
	if (CanvasAround(Scene(), Scene().Find(id)) == Entity::None || SheetOf(id) == m_Sheets.size())
		return {};
	const ImVec4 rect = BoundsOnScreen(id);
	const ImVec2 low = m_Paper.Low, high(m_Paper.High.x, m_Paper.High.y - CoveredBelow());
	const float edge = Pixels(14);
	if (rect.z < low.x || rect.x > high.x || rect.w < low.y || rect.y > high.y)
		return {};
	return ImVec2(std::min(rect.z + Pixels(s_HandleAway), high.x - edge),
		std::max(low.y + edge, std::min((rect.y + rect.w) / 2, high.y - edge)));
}

// --- the mouse ---

bool InterfacePanel::AimForLinks(ImVec2 screen, vec2 paper)
{
	const World& world = Scene();
	const std::optional<size_t> sheet = SheetAt(paper);
	const std::vector<Entity> boxes =
		sheet ? BoxesAt(m_Map->Sheets()[*sheet], OnSheet(*sheet, paper)) : std::vector<Entity>();
	const Entity item = boxes.empty() ? Entity::None : ClickedAt(world, boxes.back());
	if (m_LinkToFill)
	{
		if (item != Entity::None && m_Sheets[*sheet].Id == m_LinkToFill->From)
			m_Hot = NumberOf(world.IdOf(item));
		return true;
	}
	if (m_Tool == Tool::Link)
	{
		const std::optional<size_t> title = TitleAt(screen);
		const size_t on = title ? *title : sheet.value_or(m_Sheets.size());
		if (item != Entity::None && world.Has<Engine::Button>(item))
			m_Hot = NumberOf(world.IdOf(item));
		else if (on < m_Sheets.size() && world.Has<Engine::Canvas>(world.Find(m_Sheets[on].Id)))
			m_Hot = NumberOf(m_Sheets[on].Id);
		return true;
	}
	const std::optional<ImVec2> handle = LinkHandle();
	m_IsHandleHot = handle && DistanceOf(screen, *handle) < Pixels(12);
	return m_IsHandleHot;
}

std::optional<Canvas::Act> InterfacePanel::PressLinks()
{
	if (const std::optional<LinkRef> filled = std::exchange(m_LinkToFill, {}))
	{
		if (m_Hot)
		{
			ChangeLink(*filled, "By", IdOf(m_Hot).ToText());
			PickArrow(*filled);
		}
		return Act::None;
	}
	if (m_Tool == Tool::Link && !m_Hot)
	{
		m_Workspace.Say("Begin on a button, or on a Canvas", LogLevel::Warning);
		return Act::None;
	}
	if (m_Tool == Tool::Link || m_IsHandleHot)
	{
		const Entity from = EntityOf(m_Tool == Tool::Link ? m_Hot : m_View.Active);
		BeginLink(Scene().Has<Engine::Canvas>(from) ? from : ClickedAt(Scene(), from));
		return Act::Own;
	}
	if (m_HotArrow)
	{
		PickArrow(m_Arrows[*m_HotArrow].Of);
		m_SheetsBefore = m_Sheets;
		m_Pulling = Pulling::Arrow;
		return Act::Own;
	}
	m_PickedArrow.reset();
	return {};
}

void InterfacePanel::BeginLink(Entity from)
{
	const World& world = Scene();
	m_LinkFrom = world.IdOf(CanvasAround(world, from));
	m_LinkBy = world.Has<Engine::Canvas>(from) ? EntityId() : world.IdOf(from);
	m_LinkTo = {};
	m_SheetsBefore = m_Sheets;
	m_Pulling = Pulling::Link;
}

void InterfacePanel::PullLink(vec2 at, bool isOver, bool isTakenBack)
{
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	m_HasPulled |= DistanceOf(mouse, m_FromScreen) > Pixels(4);
	const std::optional<size_t> title = TitleAt(mouse), sheet = title ? title : SheetAt(at);
	const EntityId over = sheet ? m_Sheets[*sheet].Id : EntityId();
	m_LinkTo = over && over != m_LinkFrom && Scene().Has<Engine::Canvas>(Scene().Find(over)) ? over : EntityId();
	if (!isOver)
		return;
	const std::optional<vec2> spot = SpotForNew();
	m_Tool = Tool::Select;
	if (isTakenBack)
		return;
	if (!m_HasPulled) // Who only clicks there is asked where to.
		return Open(Menu::LinkTo, mouse);
	if (m_LinkTo)
		MakeLink(m_LinkFrom, m_LinkTo, m_LinkBy);
	else if (spot)
		MakeLinkedCanvas(m_LinkFrom, m_LinkBy, spot);
}

// Over nothing there would be another Canvas, right at the end of the arrow.
std::optional<vec2> InterfacePanel::SpotForNew() const
{
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const vec2 paper = ToVec(m_Paper.ToPaper(mouse));
	const Engine::Canvas* from = Scene().TryGet<Engine::Canvas>(Scene().Find(m_LinkFrom));
	if (m_LinkTo || WhyNoCanvas() || !from)
		return {};
	const vec2 size = from->Size;
	const Edge leaves = Towards(BoundsOnScreen(m_LinkFrom), {mouse.x, mouse.y, mouse.x, mouse.y});
	vec2 low = paper - size / 2.0f;
	low[leaves.Axis] = paper[leaves.Axis] - (leaves.Sign > 0 ? 0.0f : size[leaves.Axis]);
	if (leaves.Axis == 1 && leaves.Sign > 0)
		low.y += Reach(s_TitlePoints);
	return IsClear(low, size) ? std::optional(glm::round(low)) : std::nullopt;
}

// --- what is done ---

void InterfacePanel::PickArrow(const LinkRef& ref)
{
	Choose({});
	m_PickedArrow = ref;
}

void InterfacePanel::MakeLink(EntityId from, EntityId to, EntityId by)
{
	const World& world = Scene();
	const Entity canvas = world.Find(from);
	const Engine::Canvas* parent = canvas == Entity::None ? nullptr : world.TryGet<Engine::Canvas>(canvas);
	if (!parent)
		return m_Workspace.EndDrag();
	std::optional<LinkRef> made;
	for (size_t i = 0; !by && i < parent->Links.size(); i++) // One that still waits for its item is enough.
		if (parent->Links[i].To == to && world.Find(parent->Links[i].By) == Entity::None)
			made = RefTo(from, i);
	if (!made)
	{
		Json arguments = Json::MakeObject({{"From", from.ToText()}, {"To", to.ToText()}});
		if (by)
			arguments.Set("By", by.ToText());
		if (const std::optional<size_t> before = LinkBy(world, canvas, world.Find(by)))
			arguments.Set("Index", static_cast<int64_t>(*before));
		if (const std::optional<Json> answer = Do("Interface.Link", std::move(arguments), true))
			made = RefTo(from, size_t(answer->Find("Index")->AsInteger()));
	}
	m_Workspace.EndDrag();
	if (!made || by)
		return;
	PickArrow(*made);
	Open(Menu::Link, ImGui::GetIO().MousePos);
}

void InterfacePanel::MakeLinkedCanvas(EntityId from, EntityId by, std::optional<vec2> low)
{
	const Engine::Canvas like = *Scene().TryGet<Engine::Canvas>(Scene().Find(from));
	if (const EntityId made = PutCanvas(like.Size, like.HasWholeSteps, low))
		return MakeLink(from, made, by);
	m_Workspace.EndDrag();
}

void InterfacePanel::ChangeLink(const LinkRef& ref, const char* name, Json value)
{
	Json arguments = Json::MakeObject({{"From", ref.From.ToText()}, {"Index", static_cast<int64_t>(ref.Index)}});
	arguments.Set(name, std::move(value));
	Do("Interface.Link", std::move(arguments));
}

void InterfacePanel::MakeButtonFor(const LinkRef& ref)
{
	const std::string words = Scene().NameOf(Scene().Find(LinkOf(ref)->To));
	const std::optional<Json> made = Do("Interface.Create",
		Json::MakeObject({{"Kind", "Button"}, {"Parent", ref.From.ToText()}, {"Text", words}}), true);
	const EntityId id = made ? EntityId::Parse(made->Find("Entity")->AsString()).value_or(EntityId()) : EntityId();
	if (id)
	{
		PutAside({&id, 1});
		Do("Interface.Link",
			Json::MakeObject(
				{{"From", ref.From.ToText()}, {"Index", static_cast<int64_t>(ref.Index)}, {"By", id.ToText()}}),
			true);
		Choose({id});
	}
	m_Workspace.EndDrag();
}

void InterfacePanel::RemoveLink(LinkRef ref)
{
	m_PickedArrow.reset();
	Do("Interface.Unlink", Json::MakeObject({{"From", ref.From.ToText()}, {"Index", static_cast<int64_t>(ref.Index)}}));
}

// --- how they look ---

void InterfacePanel::DrawArrows()
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const World& world = Scene();
	for (size_t i = 0; i < m_Arrows.size(); i++)
	{
		const PlacedArrow& arrow = m_Arrows[i];
		if (m_LinkToFill == arrow.Of && m_Hot) // It is drawn from there.
			continue;
		const bool isPicked = m_PickedArrow == arrow.Of || m_LinkToFill == arrow.Of, isHot = m_HotArrow == i;
		const ImU32 plain = isPicked   ? s_Colors.Accent
							: arrow.By ? s_LinkColor
									   : s_Colors.Warning,
					color = isHot ? Mixed(plain, IM_COL32_WHITE, 0.35f) : plain;
		DrawArrow(list, arrow.Line, arrow.Out, color, isHot || isPicked ? 2.8f : 2.0f, !arrow.By);
		NamePlace(arrow.Middle,
			std::format("arrow {} {}", world.NameOf(world.Find(arrow.Of.From)), world.NameOf(world.Find(arrow.To)))
				.c_str());
		if (arrow.Low.x == arrow.High.x)
			continue;
		const float side = Pixels(13), height = arrow.High.y - arrow.Low.y, edge = (height - side) / 2;
		list->AddRectFilled(arrow.Low, arrow.High, isHot || isPicked ? color : s_Colors.Popup, height / 2);
		list->AddRect(arrow.Low, arrow.High, color, height / 2, std::max(1.0f, Pixels(1.2f)));
		const ImU32 ink = !isHot && !isPicked    ? (arrow.By ? s_Colors.Text : s_Colors.Warning)
						  : arrow.By || isPicked ? IM_COL32_WHITE
												 : IM_COL32(20, 21, 23, 255);
		DrawIcon(list, arrow.By ? Icon::PushButton : Icon::Help,
			{arrow.Low.x + edge + (arrow.HasWords ? Pixels(3) : 0), arrow.Low.y + edge}, side, ink);
		if (arrow.HasWords)
			TextIn(list, {arrow.Low.x + Pixels(24), arrow.Low.y}, arrow.High, arrow.Words, ink);
	}
}

void InterfacePanel::DrawLinkHandle()
{
	const std::optional<ImVec2> at = LinkHandle();
	if (!at)
		return;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float radius = Pixels(m_IsHandleHot ? 10.0f : 8.0f), side = Pixels(m_IsHandleHot ? 13.0f : 11.0f);
	list->AddCircleFilled(*at, radius + Pixels(1.5f), IM_COL32(8, 8, 9, 150));
	list->AddCircleFilled(*at, radius, m_IsHandleHot ? Mixed(s_LinkColor, IM_COL32_WHITE, 0.25f) : s_LinkColor);
	DrawIcon(list, Icon::Forward, {at->x - side / 2, at->y - side / 2}, side, IM_COL32_WHITE);
	NamePlace(*at, "link handle");
}

void InterfacePanel::DrawPulledLink()
{
	const World& world = Scene();
	const bool isPulled = m_Pulling == Pulling::Link && m_HasPulled;
	if (!isPulled && !(m_LinkToFill && m_Hot))
		return;
	const EntityId from = isPulled ? m_LinkFrom : m_LinkToFill->From, by = isPulled ? m_LinkBy : IdOf(m_Hot),
				   to = isPulled ? m_LinkTo : LinkOf(*m_LinkToFill)->To;
	if (world.Find(from) == Entity::None || (by && !m_Map->Find(world.Find(by))))
		return;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const size_t sheet = to ? SheetOf(to) : m_Sheets.size();
	const bool isOver = sheet < m_Sheets.size();
	const ImVec4 start = BoundsOnScreen(by ? by : from),
				 end = isOver ? BoundsOnScreen(to) : ImVec4(mouse.x, mouse.y, mouse.x, mouse.y);
	const Edge leaves = Towards(BoundsOnScreen(from), end), comes = leaves.Opposite();
	const float along = leaves.Middle(start);
	const ImVec2 tip = isOver ? comes.Point(end, comes.Within(end, along)) : mouse;
	if (isOver)
		DrawOutline(sheet, {}, m_Sheets[sheet].Room, s_LinkColor, Pixels(2.5f));
	else if (const std::optional<vec2> spot = SpotForNew())
	{
		const vec2 high = *spot + world.TryGet<Engine::Canvas>(world.Find(from))->Size;
		list->AddRectFilled(ToScreen(s_OnPaper, *spot), ToScreen(s_OnPaper, high), Fade(s_LinkColor, 0.08f));
		list->AddRect(ToScreen(s_OnPaper, *spot), ToScreen(s_OnPaper, high), Fade(s_LinkColor, 0.7f), 0, Pixels(1.5f));
	}
	DrawArrow(list, CurveBetween(leaves.Point(start, along), leaves.Way(), tip, comes.Way()), comes.Way(), s_LinkColor,
		2.4f, false);
}

void InterfacePanel::DrawLinkHint() const
{
	const World& world = Scene();
	const auto nameOf = [&](EntityId id) { return world.NameOf(world.Find(id)); };
	std::string words;
	if (m_LinkToFill)
		words = m_Hot ? std::format("{} opens {}", WordsOn(world, EntityOf(m_Hot)), nameOf(LinkOf(*m_LinkToFill)->To))
					  : std::format("Click on what opens {}", nameOf(LinkOf(*m_LinkToFill)->To));
	else if (m_Pulling == Pulling::Link && m_HasPulled)
		words = m_LinkTo ? "opens " + nameOf(m_LinkTo) : SpotForNew() ? "opens a new Canvas" : "";
	else if (m_HotArrow && m_Act == Act::None)
	{
		const PlacedArrow& arrow = m_Arrows[*m_HotArrow];
		words = arrow.By ? std::format("{} opens {}", arrow.Words, nameOf(arrow.To))
						 : std::format("Choose what opens {}", nameOf(arrow.To));
	}
	else if (m_IsHandleHot && m_Act == Act::None)
		words = "Drag to the Canvas that it opens";
	if (words.empty() || !ImGui::IsMouseHoveringRect(m_Paper.Low, m_Paper.High, false))
		return;
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	DrawTag({mouse.x, mouse.y + Pixels(30)}, words, Mixed(s_LinkColor, IM_COL32_BLACK, 0.35f));
}

// --- the menus ---

void InterfacePanel::DrawLinkMenu()
{
	const World& world = Scene();
	const LinkRef ref = *m_PickedArrow;
	const CanvasLink link = *LinkOf(ref); // A copy: every choice changes it.
	const Entity from = world.Find(ref.From), to = world.Find(link.To), by = world.Find(link.By);
	const std::string target = to == Entity::None ? "?" : world.NameOf(to);
	bool isChosen = false;
	const auto row = [&](Entity item, Icon icon, float width)
	{
		const std::optional<size_t> other = LinkBy(world, from, item);
		const bool isIt = item == by, isTaken = other && !isIt;
		const std::string words = WordsOn(world, item), &name = world.NameOf(item);
		ImGui::PushID(int(item));
		ImGui::BeginDisabled(isTaken);
		if (ChoiceRow(name.c_str(), icon, isIt, {}, width, words == name ? nullptr : words.c_str()))
		{
			if (!isIt)
				ChangeLink(ref, "By", world.IdOf(item).ToText());
			isChosen = true;
		}
		ImGui::EndDisabled();
		if (isTaken)
			Hint(std::format(
				"It opens {} already", world.NameOf(world.Find(world.TryGet<Engine::Canvas>(from)->Links[*other].To))));
		ImGui::PopID();
	};
	MenuHeading(std::format("A Click on This Opens {}", target).c_str());
	const std::vector<Entity> buttons = ButtonsOn(world, from);
	for (const Entity button : buttons)
		if (!isChosen)
			row(button, Icon::PushButton, Pixels(260));
	if (isChosen)
		return ImGui::CloseCurrentPopup();
	std::vector<Entity> others;
	for (const Entity one : world.InOrder(from))
		if (m_Map->Find(one) && ClickedAt(world, one) == one && !world.Has<Engine::Button>(one))
			others.push_back(one);
	if (!others.empty() && BeginMenu("Something Else", Icon::Frame))
	{
		for (const Entity one : others)
			if (!isChosen)
				row(one, Icon::Frame, Pixels(220));
		if (isChosen)
			ImGui::CloseCurrentPopup();
		EndMenu();
	}
	if (MenuItem("A New Button", Icon::Plus))
		return MakeButtonFor(ref);
	if (MenuItem("Pick It on the Canvas", Icon::Select, nullptr, false, !buttons.empty() || !others.empty()))
		m_LinkToFill = ref;
	ImGui::Separator();
	const auto opens = [&](const char* name, Icon icon, CanvasOpening how, const char* note)
	{
		if (MenuItem(name, icon, nullptr, link.Opens == how) && link.Opens != how)
			ChangeLink(ref, "Opens", ToJson(how));
		Hint(note);
	};
	opens("In Its Place", Icon::Screen, CanvasOpening::InItsPlace, "This Canvas is hidden meanwhile");
	opens("On Top of It", Icon::Layers, CanvasOpening::OnTop, "This Canvas can still be seen behind it");
	ImGui::Separator();
	if (MenuItem("Remove the Link", Icon::Trash, "Del"))
		RemoveLink(ref);
}

void InterfacePanel::DrawLinkTargets(EntityId from, EntityId by)
{
	const World& world = Scene();
	const Entity canvas = world.Find(from), item = world.Find(by);
	if (canvas == Entity::None || !world.Has<Engine::Canvas>(canvas))
		return;
	const std::optional<size_t> now = LinkBy(world, canvas, item);
	const EntityId opened = now ? world.TryGet<Engine::Canvas>(canvas)->Links[*now].To : EntityId();
	bool isAny = false;
	for (const Entity other : CanvasesOf(world))
	{
		if (other == canvas)
			continue;
		isAny = true;
		ImGui::PushID(int(other));
		const bool isPressed =
			MenuItem(world.NameOf(other).c_str(), Icon::Screen, nullptr, opened == world.IdOf(other));
		ImGui::PopID();
		if (isPressed)
			return MakeLink(from, world.IdOf(other), by);
	}
	if (isAny)
		ImGui::Separator();
	const char* problem = WhyNoCanvas();
	if (MenuItem("A New Canvas", Icon::Plus, nullptr, false, !problem))
		return MakeLinkedCanvas(from, by, {});
	if (problem)
		Hint(problem);
	if (now && MenuItem("Remove the Link", Icon::Trash))
		RemoveLink({from, *now});
}

} // namespace Engine::Editor::Ui
