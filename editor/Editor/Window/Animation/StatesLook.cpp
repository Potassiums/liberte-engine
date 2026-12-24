// How the states, the arrows between them and the signs on those look.
#include "Editor/Window/Animation/GraphLook.h"
#include "Editor/Window/Animation/StatesPanel.h"
#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr ImU32 s_ArrowInk = IM_COL32(178, 183, 190, 255), s_SignInk = IM_COL32(28, 30, 32, 255);
constexpr float s_HeadLength = 11;  // Points.
constexpr float s_Afterglow = 0.9f; // Seconds that an arrow stays bright after it was taken.

float LengthOf(std::span<const ImVec2> line)
{
	float length = 0;
	for (size_t i = 0; i + 1 < line.size(); i++)
		length += DistanceOf(line[i], line[i + 1]);
	return length;
}

// What lies between these two, in pixels from its beginning.
std::vector<ImVec2> PartOf(std::span<const ImVec2> line, float from, float to)
{
	std::vector<ImVec2> part;
	float at = 0;
	for (size_t i = 0; i + 1 < line.size() && at < to; i++)
	{
		const ImVec2 a = line[i], b = line[i + 1];
		const float length = DistanceOf(a, b);
		const auto put = [&](float along)
		{
			const float share = length > 0 ? std::clamp((along - at) / length, 0.0f, 1.0f) : 0;
			part.push_back({a.x + (b.x - a.x) * share, a.y + (b.y - a.y) * share});
		};
		if (at + length > from)
		{
			if (part.empty())
				put(from);
			put(to);
		}
		at += length;
	}
	return part;
}

struct ArrowLook
{
	ImU32 Color = 0;
	float Width = 2; // Pixels.
	float Dash = 0;  // How long each piece is. 0: it is whole.
	float Gone = 0;  // So much of it is drawn in the colour of what is under way, from its beginning on.
};

void DrawArrowAlong(ImDrawList* list, std::span<const ImVec2> line, float unit, const ArrowLook& look)
{
	const float all = LengthOf(line);
	if (all < 1)
		return;
	const float head = std::min(std::max(Pixels(7), s_HeadLength * unit), all), shaft = all - 0.75f * head;
	const auto draw = [&](float from, float to, ImU32 color, float width)
	{
		if (const std::vector<ImVec2> part = PartOf(line, from, to); part.size() > 1)
			list->AddPolyline(part.data(), static_cast<int>(part.size()), color, width);
	};
	draw(0, shaft, Fade(s_CanvasGround, 0.8f), look.Width + std::max(2.0f, 3 * unit));
	if (look.Dash <= 0)
		draw(0, shaft, look.Color, look.Width);
	for (float at = 0; look.Dash > 0 && at < shaft; at += 2 * look.Dash)
		draw(at, std::min(at + look.Dash, shaft), look.Color, look.Width);
	if (look.Gone > 0)
		draw(0, shaft * look.Gone, s_Colors.AccentHot, look.Width + std::max(1.0f, unit));
	const ImVec2 tip = line.back(), behind = PartOf(line, 0, std::max(all - head, 0.5f)).back();
	const float length = std::max(DistanceOf(tip, behind), 0.001f), x = (tip.x - behind.x) / length,
				y = (tip.y - behind.y) / length, half = head * 0.44f;
	const std::array corners = {tip, ImVec2(tip.x - x * head - y * half, tip.y - y * head + x * half),
		ImVec2(tip.x - x * head * 0.78f, tip.y - y * head * 0.78f),
		ImVec2(tip.x - x * head + y * half, tip.y - y * head - x * half)};
	list->AddConcavePolyFilled(
		corners.data(), static_cast<int>(corners.size()), look.Gone >= 1 ? s_Colors.AccentHot : look.Color);
}

// Two arrows, each its own way: it goes on when a condition holds.
void DrawWays(ImDrawList* list, ImVec2 middle, float radius, ImU32 color)
{
	const auto whole = [&](float share, float least) { return std::max(least, std::floor(radius * share + 0.5f)); };
	const float half = whole(0.58f, 1), up = whole(0.16f, 1), thick = whole(0.17f, 1), barb = whole(0.36f, 2);
	for (const float way : {1.0f, -1.0f})
	{
		const float near = middle.y - way * up, far = near - way * thick, tip = middle.x + way * half,
					back = tip - way * (barb + thick);
		list->AddRectFilled({middle.x - half, std::min(near, far)}, {middle.x + half, std::max(near, far)}, color);
		list->AddTriangleFilled({tip, near}, {back, near}, {back, near - way * (barb + thick)}, color);
	}
}

std::string TimeText(float seconds)
{
	const int whole = static_cast<int>(seconds);
	return whole < 60 ? std::format("{:.1f} s", seconds) : std::format("{}:{:02} min", whole / 60, whole % 60);
}

float SharedBy(const ImVec4& one, const ImVec4& other) // How much two boxes cover of each other.
{
	return std::max(0.0f, std::min(one.z, other.z) - std::max(one.x, other.x)) *
		   std::max(0.0f, std::min(one.w, other.w) - std::max(one.y, other.y));
}

} // namespace

// --- what it does just now ---

float StatesPanel::WeightOfMachine() const
{
	const GraphNodePlay* live = m_Desk.Live().Find(m_Desk.Machine());
	return live ? live->Weight : 0;
}

float StatesPanel::ShareOf(uint32_t state) const
{
	const GraphMachinePlay* live = Live();
	float share = 0;
	if (live && WeightOfMachine() > 0)
		for (const GraphStay& stay : live->Stays)
			share += stay.State == state ? stay.Share : 0;
	return std::min(share, 1.0f);
}

const GraphStay* StatesPanel::StayNow() const
{
	const GraphMachinePlay* live = Live();
	return live && !live->Stays.empty() && WeightOfMachine() > 0 ? &live->Stays.back() : nullptr;
}

ImU32 StatesPanel::WrongOf(const GraphTransition& transition) const
{
	if (transition.IsOff || transition.Wait != TransitionWait::Condition)
		return 0;
	return transition.Condition.empty()                 ? s_Colors.Warning
		   : m_Desk.ProblemOf(transition.Id) != nullptr ? s_Colors.Bad
														: 0;
}

// --- all of it ---

void StatesPanel::DrawThings()
{
	for (const StateArrow& arrow : m_Seen)
		DrawArrow(arrow);
	for (const StateArrow& arrow : m_Seen)
		if (const GraphTransition* transition = m_Desk.Graph.FindTransition(arrow.Id); transition && arrow.IsSeen())
		{
			const ImVec2 at = SignOf(arrow);
			DrawSign(
				at, SignRadius(), *transition, View().IsPicked(arrow.Id), m_Over.Id == arrow.Id && m_Act == Act::None);
			NamePlace(at, ("arrow " + m_Desk.NameOfPart(arrow.Id)).c_str());
			const vec2 head = arrow.At(arrow.Comes);
			NamePlace({head.x, head.y}, ("head of " + m_Desk.NameOfPart(arrow.Id)).c_str());
		}
	for (const StateBox& box : m_Boxes)
		m_Desk.Graph.FindState(box.Id) ? DrawState(box) : DrawSource(box);
	if (m_Act == Act::Wire)
		DrawLooseArrow();
	DrawLanding();
}

void StatesPanel::DrawOnTop()
{
	DrawOnSheet(m_Paper.Low, m_Paper.High, m_OnTop);
	if (m_Boxes.size() == 2) // There are only the two that every machine has.
	{
		const StateBox entry = Shown(*FindBox(s_EntryId)), any = Shown(*FindBox(s_AnyId));
		const float x = std::max(entry.High.x, any.High.x) + Pixels(24), row = Pixels(22),
					y = std::floor((entry.Low.y + any.High.y) / 2 - row);
		ImDrawList* list = ImGui::GetWindowDrawList();
		TextIn(list, {x, y}, {m_Paper.High.x, y + row}, "No states yet", s_Colors.Text);
		TextIn(list, {x, y + row}, {m_Paper.High.x, y + 2 * row}, "Double-click to make one, or drag a clip here",
			s_Colors.Dim);
	}
	for (const StateBox& box : m_Boxes)
		DrawBubble(box);
	DrawNameField();
}

std::vector<MapBox> StatesPanel::BoxesOnMap()
{
	std::vector<MapBox> boxes;
	for (const StateBox& box : m_Boxes)
	{
		const bool isState = m_Desk.Graph.FindState(box.Id) != nullptr;
		const ImU32 plain = isState ? IM_COL32(112, 117, 124, 255) : IM_COL32(70, 74, 79, 255);
		boxes.push_back({{box.Low.x, box.Low.y}, {box.High.x, box.High.y},
			View().IsPicked(box.Id) ? s_Colors.AccentHot : Mixed(plain, s_Colors.Accent, ShareOf(box.Id))});
	}
	return boxes;
}

// --- arrows ---

void StatesPanel::DrawArrow(const StateArrow& arrow)
{
	if (!arrow.IsSeen())
		return;
	const GraphTransition* transition = m_Desk.Graph.FindTransition(arrow.Id);
	const bool isPicked = transition && View().IsPicked(arrow.Id), isOff = transition && transition->IsOff,
			   isHot = m_Over.Id == arrow.Id && (m_Over.At == Spot::Part::Line || m_Over.At == Spot::Part::Head) &&
					   m_Act == Act::None,
			   isTaken = m_Act == Act::Wire && m_Taken == arrow.Id; // The loose one stands for it.
	ArrowLook look{.Color = isPicked ? s_Colors.AccentHot
							: isHot  ? s_Colors.Bright
							: isOff  ? s_Colors.Faint
									 : s_ArrowInk,
		.Width = std::max(1.3f, (isPicked ? 2.4f : 2.0f) * m_Paper.Unit),
		.Dash = isOff ? std::max(3.0f, 5 * m_Paper.Unit) : 0};
	if (const GraphStay* now = StayNow(); transition && now && now->Transition == arrow.Id)
	{
		if (now->Faded < 1)
			look.Gone = std::max(now->Faded, 0.01f);
		else if (!isPicked)
			look.Color = Mixed(s_Colors.AccentHot, look.Color,
				std::clamp((now->Seconds - now->FadeSeconds) / s_Afterglow, 0.0f, 1.0f));
	}
	if (isTaken)
		look.Color = Fade(look.Color, 0.35f);
	DrawArrowAlong(ImGui::GetWindowDrawList(), LineOf(arrow), m_Paper.Unit, look);
}

void StatesPanel::DrawLooseArrow()
{
	const StateBox* from = FindBox(m_Loose.Id);
	if (!from)
		return;
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const uint32_t to = BoxAt(mouse, Pixels(7)).Id;
	ImDrawList* list = ImGui::GetWindowDrawList();
	StateArrow loose{.From = m_Loose.Id};
	if (to != m_Loose.Id && m_Desk.Graph.FindState(to)) // It jumps to where it would go.
	{
		const StateBox goal = Shown(*FindBox(to));
		loose.Lay(Shown(*from), goal, m_Paper.Unit);
		const float by = Pixels(3);
		list->AddRect({goal.Low.x - by, goal.Low.y - by}, {goal.High.x + by, goal.High.y + by}, s_Colors.AccentHot,
			goal.Rounding + by, Pixels(2));
	}
	else
	{
		loose.Lay(Shown(*from), {0, ToVec(mouse), ToVec(mouse)}, m_Paper.Unit);
		loose.Comes = 1;
	}
	if (loose.IsSeen())
		DrawArrowAlong(list, LineOf(loose), m_Paper.Unit,
			{.Color = s_Colors.AccentHot, .Width = std::max(1.3f, 2.2f * m_Paper.Unit)});
}

void StatesPanel::DrawSign(ImVec2 at, float radius, const GraphTransition& transition, bool isPicked, bool isHot) const
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float unit = m_Paper.Unit;
	const ImU32 wrong = WrongOf(transition),
				plate = isPicked           ? s_Colors.Accent
						: transition.IsOff ? IM_COL32(58, 61, 65, 255)
						: wrong            ? Mixed(s_CanvasGround, wrong, 0.16f)
						: isHot            ? s_Colors.Bright
										   : s_Colors.Knob,
				ink = isPicked           ? s_Colors.Bright
					  : transition.IsOff ? s_Colors.Dim
					  : wrong            ? wrong
										 : s_SignInk;
	if (isHot)
		list->AddCircleFilled(
			at, radius + std::max(1.0f, 2.5f * unit), Fade(isPicked ? s_Colors.AccentHot : s_Colors.Bright, 0.35f));
	list->AddCircleFilled(at, radius + 1.5f, s_CanvasGround);
	list->AddCircleFilled(at, radius, plate);
	if (wrong && !isPicked)
		list->AddCircle(at, radius - 0.5f, wrong, 0, std::max(1.0f, 1.4f * unit));
	if (radius < Pixels(6)) // The names can't be read any more either.
		return;
	const float half = std::floor(radius * 0.7f);
	if (transition.Wait == TransitionWait::Finished)
		DrawIcon(list, Icon::ToEnd, {at.x - half, at.y - half}, 2 * half, ink);
	else
		DrawWays(list, at, radius, ink);
}

// --- boxes ---

void StatesPanel::DrawEdge(const StateBox& shown) const
{
	const float by = std::max(1.0f, 1.5f * m_Paper.Unit);
	ImGui::GetWindowDrawList()->AddRect({shown.Low.x - by, shown.Low.y - by}, {shown.High.x + by, shown.High.y + by},
		Fade(s_Colors.Bright, 0.8f), shown.Rounding + by, std::max(2.0f, 3 * m_Paper.Unit));
}

void StatesPanel::NameBox(const StateBox& shown, const std::string& name) const
{
	const float y = std::floor((shown.Low.y + shown.High.y) / 2);
	NamePlace({std::floor((shown.Low.x + shown.High.x) / 2), y}, name.c_str());
	NamePlace({shown.High.x - 1, y}, ("edge of " + name).c_str());
}

void StatesPanel::DrawSource(const StateBox& box)
{
	const StateBox shown = Shown(box);
	if (!shown.IsOver(ToVec(m_Paper.Low), ToVec(m_Paper.High)))
		return;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 low{shown.Low.x, shown.Low.y}, high{shown.High.x, shown.High.y};
	const float unit = m_Paper.Unit;
	const bool isPicked = View().IsPicked(box.Id), isHot = m_Over.Id == box.Id && m_Act == Act::None &&
														   m_Over.At != Spot::Part::Line &&
														   m_Over.At != Spot::Part::Head;
	list->AddRectFilled(low, high, isHot ? IM_COL32(44, 47, 50, 255) : IM_COL32(31, 33, 35, 255), shown.Rounding);
	list->AddRect(low, high, isPicked ? s_Colors.AccentHot : s_Colors.EdgeHot, shown.Rounding,
		isPicked ? std::max(1.5f, 2.2f * unit) : 1.0f);
	if (isHot && m_Over.At == Spot::Part::Edge)
		DrawEdge(shown);
	// From far away only the name, as large as it can be.
	const std::string name = m_Desk.NameOfPart(box.Id);
	const float glyph = IsDistant() ? 0 : 11 * unit, gap = IsDistant() ? 0 : 5 * unit, room = high.x - low.x;
	const Zoomed zoomed(std::max(View().Zoom, std::min(0.8f, (0.84f * room - glyph - gap) / TextWidth(name))));
	const float width = TextWidth(name) + gap + glyph, x = std::floor((low.x + high.x - width) / 2);
	TextIn(list, {x, low.y}, {high.x, high.y - 1}, name, s_Colors.Text);
	if (glyph > 0)
		DrawIcon(list, Icon::Play, {x + width - glyph, std::floor((low.y + high.y - glyph) / 2)}, glyph, s_Colors.Text);
	NameBox(shown, name);
}

bool StatesPanel::IsNameCut(const std::string& name, const StateBox& shown) const
{
	PushFace(Face::Strong, s_TextSize * m_NameSize);
	const float words = TextWidth(name);
	PopFace();
	return words > shown.High.x - shown.Low.x - BesideName();
}

void StatesPanel::DrawState(const StateBox& box)
{
	const StateBox shown = Shown(box);
	const float around = Pixels(8);
	if (!shown.IsOver(ToVec(m_Paper.Low) - around, ToVec(m_Paper.High) + around))
		return;
	const GraphState& state = *m_Desk.Graph.FindState(box.Id);
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 low{shown.Low.x, shown.Low.y}, high{shown.High.x, shown.High.y};
	const float unit = m_Paper.Unit, width = high.x - low.x, share = ShareOf(state.Id);
	const bool isPicked = View().IsPicked(state.Id), isHot = m_Over.Id == state.Id && m_Act == Act::None;
	const Playing playing = PlayingOf(state.Id);
	const bool isMissing = playing.Only && m_Desk.ProblemOf(playing.Only->Id);

	list->AddRectFilled({low.x - 1, low.y}, {high.x + 1, high.y + 2}, IM_COL32(0, 0, 0, 70), shown.Rounding + 1);
	list->AddRectFilled(low, high,
		Mixed(isHot ? IM_COL32(48, 51, 54, 255) : s_NodeBody, s_Colors.Selected, share * 0.62f), shown.Rounding);
	list->AddRect(low, high,
		isPicked    ? s_Colors.AccentHot
		: share > 0 ? Mixed(s_Colors.Edge, s_Colors.Accent, 0.35f + 0.65f * share)
					: s_Colors.Edge,
		shown.Rounding,
		isPicked    ? std::max(1.5f, 2.4f * unit)
		: share > 0 ? std::max(1.0f, 1.5f * unit)
					: 1.0f);
	if (isHot && m_Over.At == Spot::Part::Edge && m_Renamed != state.Id)
		DrawEdge(shown);

	// Its name, which can be read from farther away than all else, and how far its clip is.
	const float bar = playing.Only && !isMissing ? std::max(2.0f, std::floor(3 * unit)) : 0;
	if (m_Renamed != state.Id)
	{
		const Icon icon = isMissing ? Icon::Warning : playing.Only ? Icon::Animation : Icon::Nodes;
		const float glyph = IsDistant() ? 0 : 14 * unit, gap = glyph > 0 ? 7 * unit : 0,
					bottom = high.y - (bar > 0 ? 6 * unit : 0);
		PushFace(Face::Strong, s_TextSize * m_NameSize);
		const float words = std::min(TextWidth(state.Name), width - BesideName()),
					x = std::floor((low.x + high.x - words - glyph - gap) / 2);
		if (glyph > 0)
			DrawIcon(list, icon, {x, std::floor((low.y + bottom - glyph) / 2)}, glyph,
				isMissing           ? s_Colors.Warning
				: playing.IsNothing ? s_Colors.Faint
				: share > 0         ? s_Colors.Bright
									: s_Colors.Dim);
		TextIn(list, {x + glyph + gap, low.y}, {x + glyph + gap + words + 1, bottom}, state.Name,
			isPicked || share > 0 ? s_Colors.Bright : s_Colors.Text);
		PopFace();
	}
	if (bar > 0 && View().Zoom >= 0.35f)
	{
		const GraphNodePlay* clip = m_Desk.Live().Find(playing.Only->Id);
		const float x = low.x + 12 * unit, y = high.y - std::floor(8 * unit), length = width - 24 * unit;
		list->AddRectFilled(
			{x, y}, {x + length, y + bar}, share > 0 ? Fade(IM_COL32_BLACK, 0.45f) : s_Colors.Well, bar / 2);
		if (share > 0 && clip)
			list->AddRectFilled({x, y}, {x + std::max(bar, length * std::clamp(clip->Phase, 0.0f, 1.0f)), y + bar},
				s_Colors.AccentHot, bar / 2);
	}
	NameBox(shown, state.Name);
}

// Over a state that is seen: how much of it, and for how long it has been the one.
void StatesPanel::DrawBubble(const StateBox& box)
{
	const float share = ShareOf(box.Id);
	if (share <= 0.004f || !m_Desk.Graph.FindState(box.Id))
		return;
	const StateBox state = Shown(box);
	const GraphStay* now = StayNow();
	std::string text = PercentText(share);
	const std::string whole = now && now->State == box.Id ? text + " for " + TimeText(now->Seconds) : text;
	const Zoomed zoomed(std::max(View().Zoom, 0.9f));
	PushFace(Face::Plain, s_SmallTextSize);
	const float height = Pixels(22), tail = Pixels(5), gap = tail + Pixels(3), padding = Pixels(16);

	// Above it at the left, or else at its right or in the middle; below it; beside it: wherever it hides nothing.
	constexpr int places = 8;
	const auto cornerAt = [&](int place, float width)
	{
		if (place >= 6)
			return ImVec2(place == 6 ? state.Low.x - width - gap : state.High.x + gap,
				std::floor((state.Low.y + state.High.y - height) / 2));
		const float x = place % 3 == 0   ? state.Low.x
						: place % 3 == 1 ? state.High.x - width
										 : std::floor((state.Low.x + state.High.x - width) / 2);
		return ImVec2(x, place < 3 ? state.Low.y - height - gap : state.High.y + gap);
	};
	const float piece = Pixels(8) * Pixels(8); // Of an arrow counts least, a name most.
	const auto hidden = [&](int place, float width)
	{
		const ImVec2 low = cornerAt(place, width), high(low.x + width, low.y + height + Pixels(3));
		const ImVec4 own(low.x, low.y, high.x, high.y);
		const float radius = SignRadius();
		float all = 0;
		for (const ImVec4& other : m_OnTop)
			all += 3 * SharedBy(own, other);
		for (const StateArrow& arrow : m_Seen)
		{
			if (arrow.IsSeen() && EntersBox(LineOf(arrow), low, high) >= 0)
				all += piece;
			if (const ImVec2 at = SignOf(arrow); arrow.Id != s_EntryId)
				all += SharedBy(own, {at.x - radius, at.y - radius, at.x + radius, at.y + radius});
		}
		for (const StateBox& other : m_Boxes)
			if (const StateBox one = Shown(other); other.Id != box.Id)
				all += 3 * SharedBy(own, {one.Low.x, one.Low.y, one.High.x, one.High.y});
		return all;
	};
	int place = 0;
	const auto find = [&](float width) // How much it hides there.
	{
		float least = FLT_MAX;
		for (int i = 0; i < places; i++)
			if (const float hides = hidden(i, width); hides < least - 0.5f)
			{
				least = hides;
				place = i;
			}
		return least;
	};
	// Where there is no such place it says only the share, which takes less room.
	if (find(std::max(TextWidth(whole), TextWidth("100 % for 88.8 s")) + padding) <= piece)
		text = whole;
	else
		find(TextWidth("100 %") + padding);
	const float width = std::ceil(TextWidth(text)) + padding;
	const ImVec2 low = cornerAt(place, width), high(low.x + width, low.y + height);
	const ImU32 color = Mixed(s_CanvasGround, s_Colors.Selected, 0.45f + 0.55f * share);
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRectFilled(low, high, color, Pixels(4));
	if (place < 6)
	{
		const float x = place % 3 == 0   ? low.x + Pixels(15)
						: place % 3 == 1 ? high.x - Pixels(15)
										 : std::floor((low.x + high.x) / 2),
					y = place < 3 ? high.y : low.y;
		list->AddTriangleFilled({x - tail, y}, {x + tail, y}, {x, place < 3 ? y + tail : y - tail}, color);
	}
	else
	{
		const float x = place == 6 ? high.x : low.x, y = (low.y + high.y) / 2;
		list->AddTriangleFilled({x, y - tail}, {x, y + tail}, {place == 6 ? x + tail : x - tail, y}, color);
	}
	TextIn(list, {low.x + Pixels(8), low.y}, {high.x, high.y - 1}, text, s_Colors.Bright);
	PopFace();
	NamePlace({(low.x + high.x) / 2, (low.y + high.y) / 2}, ("share of " + m_Desk.NameOfPart(box.Id)).c_str());
}

void StatesPanel::DrawNameField()
{
	const GraphState* state = m_Desk.Graph.FindState(m_Renamed);
	const StateBox* box = FindBox(m_Renamed);
	if (!state || !box)
	{
		m_Renamed = 0;
		return;
	}
	const StateBox shown = Shown(*box);
	const Zoomed zoomed(std::max(View().Zoom, 0.8f));
	const float width = std::max(Pixels(130), shown.High.x - shown.Low.x - Pixels(16)), height = FieldHeight();
	const ImVec2 at{
		std::floor((shown.Low.x + shown.High.x - width) / 2), std::floor((shown.Low.y + shown.High.y - height) / 2)};
	m_OnTop.push_back({at.x, at.y, at.x + width, at.y + height});
	ImGui::SetCursorScreenPos(at);
	if (m_StartsName)
	{
		m_NewName = state->Name;
		if (!ImGui::IsMouseDown(0)) // The click that asked for it is over.
		{
			ImGui::SetKeyboardFocusHere();
			m_StartsName = false;
			m_NamePictures = 0;
		}
	}
	const Edit edit = TextField("##state name", m_NewName, width);
	const bool hasEnded = ImGui::IsItemDeactivated(), isActive = ImGui::IsItemActive();
	if (edit.IsDone)
		RenameState(m_Renamed, m_NewName);
	if (hasEnded || (!m_StartsName && !isActive && ++m_NamePictures > 4))
		m_Renamed = 0;
}

void StatesPanel::DrawLanding()
{
	if (!m_Landing)
		return;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const StateBox* box = FindBox(m_Landing->On);
	if (box || !m_Landing->On) // A ring round the state that takes it, or the outline of the one it becomes.
	{
		const StateBox shown = Shown(box ? *box : StateBox{0, m_Landing->At, m_Landing->At + m_Landing->Size, 8});
		const float by = box ? Pixels(3) : 0;
		const ImVec2 low(shown.Low.x - by, shown.Low.y - by), high(shown.High.x + by, shown.High.y + by);
		if (!box)
		{
			list->AddRectFilled(low, high, Fade(s_Colors.Accent, 0.16f), shown.Rounding);
			NamePlace({(low.x + high.x) / 2, (low.y + high.y) / 2}, "outline");
		}
		list->AddRect(low, high, s_Colors.AccentHot, shown.Rounding + by, Pixels(2));
		return;
	}
	for (const StateArrow& arrow : m_Seen) // Or round the sign of an arrow.
		if (arrow.Id == m_Landing->On)
			list->AddCircle(SignOf(arrow), SignRadius() + Pixels(4), s_Colors.AccentHot, 0, Pixels(2));
}

// --- what hovering tells ---

void StatesPanel::DrawHint()
{
	if (m_Act != Act::None || !m_Over.Id || m_Rested < 0.45f || m_Renamed ||
		ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		return;
	std::string title, text, last;
	ImU32 ink = s_Colors.Dim;
	const GraphState* state = m_Desk.Graph.FindState(m_Over.Id);
	if (const GraphTransition* transition = m_Desk.Graph.FindTransition(m_Over.Id))
	{
		title = m_Desk.NameOfPart(transition->Id);
		const std::string from = transition->From ? m_Desk.NameOfPart(transition->From) : "the state it is in";
		if (transition->Wait == TransitionWait::Finished)
			text =
				(transition->When == TransitionMoment::AtTheEnd ? "At the end of " : "Just before the end of ") + from;
		else
			text = transition->Condition.empty() ? "It has no condition yet, so it is never taken"
												 : "When " + transition->Condition;
		text += std::format("\nIt takes {:.2f} s", transition->Seconds);
		const std::string* problem = m_Desk.ProblemOf(transition->Id);
		if (transition->IsOff)
			last = "Off: it is never taken";
		else if (problem && !transition->Condition.empty())
		{
			last = Sentence(*problem);
			ink = s_Colors.Bad;
		}
		else if (transition->Wait == TransitionWait::Condition && !transition->Condition.empty())
		{
			const bool holds = Holds(*transition);
			last = holds ? "Holds now" : "Does not hold now";
			ink = holds ? s_Colors.Text : s_Colors.Dim;
		}
	}
	else if (m_Over.Id == s_EntryId)
		text = m_Over.At == Spot::Part::Middle ? "Where it begins" : "Drag onto another state: it begins there";
	else if (m_Over.At == Spot::Part::Edge)
		text = "Drag to another state: a transition\nInto the open: a new state";
	else if (m_Over.Id == s_AnyId)
		text = "Its transitions can be taken from whichever state it is in";
	else if (state)
	{
		const Playing playing = PlayingOf(state->Id);
		const std::string* problem = playing.Only ? m_Desk.ProblemOf(playing.Only->Id) : nullptr;
		if (playing.IsNothing)
			text = "It plays nothing yet\nDouble-click: its graph";
		else if (problem)
		{
			last = Sentence(*problem);
			ink = s_Colors.Warning;
		}
	}
	if (const StateBox* box = FindBox(m_Over.Id); state && box && IsNameCut(state->Name, Shown(*box)))
		title = state->Name;
	if ((title.empty() && text.empty() && last.empty()) || !ImGui::BeginTooltip())
		return;
	ImGui::PushTextWrapPos(Pixels(360));
	if (!title.empty())
	{
		PushFace(Face::Strong);
		ImGui::TextUnformatted(title.c_str());
		PopFace();
	}
	if (!text.empty())
		ImGui::TextUnformatted(text.c_str());
	if (!last.empty())
	{
		ImGui::PushStyleColor(ImGuiCol_Text, ink);
		ImGui::TextUnformatted(last.c_str());
		ImGui::PopStyleColor();
	}
	ImGui::PopTextWrapPos();
	ImGui::EndTooltip();
}

} // namespace Engine::Editor::Ui
