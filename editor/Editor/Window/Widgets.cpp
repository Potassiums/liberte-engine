#include "Editor/Window/Widgets.h"

#include "Editor/Window/ItemBook.h"
#include "Engine/Math/Color.h"

#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>
#include <vector>

namespace Engine::Editor::Ui
{

namespace
{

std::string_view ShownPart(const char* label)
{
	return {label, static_cast<size_t>(ImGui::FindRenderedTextEnd(label) - label)};
}

bool IsDisabled()
{
	return (ImGui::GetCurrentContext()->LastItemData.ItemFlags & ImGuiItemFlags_Disabled) != 0;
}

float Middle(float low, float high, float size)
{
	return std::floor((low + high - size) / 2);
}

std::string Folded(std::string_view text)
{
	std::string folded(text);
	std::ranges::transform(folded, folded.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	for (const auto& [british, american] : {std::pair("colour", "color"), {"grey", "gray"}, {"centre", "center"},
			 {"metre", "meter"}, {"modelling", "modeling"}})
		for (size_t at = folded.find(british); at != std::string::npos; at = folded.find(british, at))
			folded.replace(at, std::string_view(british).size(), american);
	return folded;
}

} // namespace

// --- text ---

float TextWidth(std::string_view text)
{
	return ImGui::CalcTextSize(text.data(), text.data() + text.size()).x;
}

bool TextIn(ImDrawList* list, ImVec2 low, ImVec2 high, std::string_view text, ImU32 color, float alignment)
{
	const float room = high.x - low.x;
	if (room <= 0 || text.empty())
		return false;
	const char* begin = text.data();
	const ImVec2 size = ImGui::CalcTextSize(begin, begin + text.size());
	const float y = Middle(low.y, high.y, size.y);
	if (size.x <= room + 0.5f)
	{
		list->AddText({std::floor(low.x + (room - size.x) * alignment), y}, color, begin, begin + text.size());
		return false;
	}
	constexpr std::string_view dots = "...";
	const float left = room - TextWidth(dots);
	size_t fits = 0, tooMany = text.size();
	while (fits + 1 < tooMany)
	{
		const size_t middle = (fits + tooMany) / 2;
		(TextWidth(text.substr(0, middle)) <= left ? fits : tooMany) = middle;
	}
	while (fits > 0 && (static_cast<unsigned char>(text[fits]) & 0xC0) == 0x80) // Not in the middle of a letter.
		fits--;
	list->AddText({low.x, y}, color, begin, begin + fits);
	if (left > 0)
		list->AddText({low.x + TextWidth(text.substr(0, fits)), y}, color, dots.data(), dots.data() + dots.size());
	return true;
}

bool HasWords(std::string_view text, std::string_view words)
{
	const std::string whole = Folded(text), wanted = Folded(words);
	for (size_t at = 0; at < wanted.size();)
	{
		const size_t end = std::min(wanted.find(' ', at), wanted.size());
		if (whole.find(std::string_view(wanted).substr(at, end - at)) == std::string::npos)
			return false;
		at = end + 1;
	}
	return true;
}

void DrawIconIn(ImDrawList* list, Icon icon, ImVec2 low, ImVec2 high, float size, ImU32 color)
{
	DrawIcon(
		list, icon, {std::floor((low.x + high.x - size) / 2), std::floor((low.y + high.y - size) / 2)}, size, color);
}

ImU32 ColorOnScreen(vec3 light, float opacity)
{
	const vec3 screen = ToSrgb(light / std::max({light.r, light.g, light.b, 1.0f}));
	return ImGui::ColorConvertFloat4ToU32({screen.r, screen.g, screen.b, opacity});
}

void DrawWell(ImDrawList* list, ImVec2 low, ImVec2 high, bool isHovered)
{
	list->AddRectFilled(low, high, isHovered ? s_Colors.WellHot : s_Colors.Well, Pixels(3));
	list->AddRect(low, high, isHovered ? s_Colors.EdgeHot : s_Colors.Edge, Pixels(3));
}

void EmptyNote(Icon icon, const char* text, const char* more, float button)
{
	const ImVec2 at = ImGui::GetCursorScreenPos(), room = ImGui::GetContentRegionAvail();
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float size = Pixels(32), line = ImGui::GetTextLineHeight() + Pixels(2),
				height = size + Pixels(8) + line * (more ? 2.0f : 1.0f) + (button > 0 ? Pixels(12) + FieldHeight() : 0);
	float y = std::floor(at.y + std::max(Pixels(8), (room.y - height) * 0.42f));
	DrawIcon(list, icon, {at.x + (room.x - size) / 2, y}, size, s_Colors.Faint);
	y += size + Pixels(8);
	const float left = at.x + Pixels(8), right = at.x + room.x - Pixels(8);
	TextIn(list, {left, y}, {right, y + line}, text, s_Colors.Text, 0.5f);
	NamePlace({(left + right) / 2, y + line / 2}, text);
	if (more)
		TextIn(list, {left, y + line}, {right, y + 2 * line}, more, s_Colors.Dim, 0.5f);
	if (button > 0)
		ImGui::SetCursorScreenPos(
			{std::floor(at.x + (room.x - button) / 2), y + line * (more ? 2.0f : 1.0f) + Pixels(12)});
}

void Hint(std::string_view text, const char* keys)
{
	if (text.empty() || !ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
		return;
	const Unzoomed whole; // On a canvas too.
	if (!ImGui::BeginTooltip())
		return;
	ImGui::PushTextWrapPos(Pixels(360));
	ImGui::TextUnformatted(text.data(), text.data() + text.size());
	ImGui::PopTextWrapPos();
	if (keys && *keys)
	{
		ImGui::SameLine(0, Pixels(10));
		ImGui::TextDisabled("%s", keys);
	}
	ImGui::EndTooltip();
}

// --- at the side of a canvas ---

void DrawDetailsHead(Icon icon, std::string_view name, std::string_view remark, float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float height = Pixels(26), beside = remark.empty() ? 0 : TextWidth(remark) + Pixels(8);
	ImDrawList* list = ImGui::GetWindowDrawList();
	DrawIcon(list, icon, {at.x, at.y + Pixels(5)}, Pixels(16), s_Colors.Dim);
	PushFace(Face::Strong);
	TextIn(list, {at.x + Pixels(23), at.y}, {at.x + width - beside, at.y + height}, name, s_Colors.Bright);
	PopFace();
	TextIn(list, {at.x + width - beside, at.y}, {at.x + width, at.y + height}, remark, s_Colors.Text, 1);
	ImGui::Dummy({width, height + Pixels(3)});
	ImGui::SetCursorScreenPos({at.x, at.y + height + Pixels(3)});
}

void DrawWords(std::string_view text, ImU32 color, float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
	ImGui::PushStyleColor(ImGuiCol_Text, color);
	ImGui::TextUnformatted(text.data(), text.data() + text.size());
	ImGui::PopStyleColor();
	ImGui::PopTextWrapPos();
	ImGui::SetCursorScreenPos({at.x, ImGui::GetItemRectMax().y + Pixels(6)});
}

void DrawHelp(std::initializer_list<std::pair<const char*, const char*>> lines, float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float row = Pixels(22);
	float names = 0, y = at.y;
	for (const auto& [keys, what] : lines)
		names = std::max(names, TextWidth(keys));
	names = std::min(names + Pixels(12), width * 0.55f);
	ImDrawList* list = ImGui::GetWindowDrawList();
	for (const auto& [keys, what] : lines)
	{
		TextIn(list, {at.x, y}, {at.x + names - Pixels(6), y + row}, keys, s_Colors.Text);
		TextIn(list, {at.x + names, y}, {at.x + width, y + row}, what, s_Colors.Dim);
		y += row;
	}
	ImGui::Dummy({width, y - at.y});
	ImGui::SetCursorScreenPos({at.x, y});
}

// --- buttons ---

bool Button(const char* label, Icon icon, const ButtonLook& look, std::string_view hint, const char* keys)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (window->SkipItems)
		return false;
	const ImGuiID id = window->GetID(label);
	const std::string_view shown = ShownPart(label);
	const bool hasWords = !shown.empty();
	const float height = look.Height > 0 ? look.Height : FieldHeight(),
				glyph = icon == Icon::None ? 0 : Pixels(look.IconSize),
				padding = hasWords ? Pixels(8) : std::floor((height - Pixels(look.IconSize)) / 2),
				gap = icon != Icon::None && hasWords ? Pixels(6) : 0, arrow = look.Opens ? Pixels(14) : 0;
	float digits = 0, well = 0;
	if (look.Count)
	{
		PushFace(Face::Strong, 14);
		digits = TextWidth(look.Count);
		PopFace();
		well = std::max(Pixels(20), std::ceil(digits) + Pixels(10));
	}
	const float natural = 2 * padding + glyph + gap + TextWidth(shown) + arrow + (look.Count ? well + Pixels(4) : 0);
	const ImVec2 at = window->DC.CursorPos;
	const ImRect box(at, {at.x + (look.Width > 0 ? look.Width : std::ceil(natural)), at.y + height});
	ImGui::ItemSize(box, std::max(0.0f, (height - ImGui::GetTextLineHeight()) / 2));
	// Or because all around it is.
	const bool isEnabled = look.IsEnabled && !(ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled);
	ImGui::BeginDisabled(!isEnabled);
	bool isPressed = false;
	if (ImGui::ItemAdd(box, id))
	{
		bool isHovered = false, isHeld = false;
		isPressed = ImGui::ButtonBehavior(box, id, &isHovered, &isHeld);
		NameItem(id, label);
		ImDrawList* list = window->DrawList;
		const bool isLit = look.IsOn && !look.IsQuiet;
		ImU32 body = 0;
		if (isLit)
			body = isHovered ? Mixed(s_Colors.Selected, s_Colors.Accent, 0.35f) : s_Colors.Selected;
		else if (isHeld && isHovered)
			body = s_Colors.ButtonDown;
		else if (look.IsQuiet && !look.IsOn)
			body = isHovered ? s_Colors.Hover : 0;
		else if (isHovered)
			body = s_Colors.ButtonHot;
		else if (!look.IsFlat || look.IsOn)
			body = s_Colors.Button;
		const float solid = isEnabled ? 1.0f : 0.5f;
		if (body)
			list->AddRectFilled(box.Min, box.Max, Fade(body, solid), Pixels(3), look.Corners);
		if (isLit)
			list->AddRect(box.Min, box.Max, Fade(s_Colors.Accent, 0.75f * solid), Pixels(3), 1.0f, look.Corners);
		ImGui::RenderNavCursor(box, id);

		const float opacity = !isEnabled ? 0.35f : look.IsQuiet && !look.IsOn ? 0.62f : 1.0f;
		const ImU32 ink = Fade(look.IsOn || isHovered ? s_Colors.Bright : s_Colors.Text, opacity);
		float x = box.Min.x + padding;
		if (look.Width > natural && !look.Opens)
			x += std::floor((look.Width - natural) / 2);
		if (icon != Icon::None)
			DrawIcon(list, icon, {x, Middle(box.Min.y, box.Max.y, glyph)}, glyph,
				look.IconColor ? Fade(isLit ? Mixed(look.IconColor, IM_COL32_WHITE, 0.45f) : look.IconColor, opacity)
							   : ink);
		x += glyph + gap;
		TextIn(list, {x, box.Min.y},
			{box.Max.x - (look.Opens      ? arrow
							 : look.Count ? well + Pixels(4)
										  : Pixels(2)),
				box.Max.y},
			shown, ink);
		if (look.Count)
		{
			const ImVec2 low{box.Max.x - Pixels(4) - well, box.Min.y + Pixels(4)},
				high{box.Max.x - Pixels(4), box.Max.y - Pixels(4)};
			list->AddRectFilled(low, high, s_Colors.Well, Pixels(3));
			PushFace(Face::Strong, 14);
			TextIn(list, low, high, look.Count, look.CountColor ? Fade(look.CountColor, opacity) : ink, 0.5f);
			PopFace();
		}
		if (look.Opens)
			DrawIcon(list, Icon::Down, {box.Max.x - Pixels(16), Middle(box.Min.y, box.Max.y, Pixels(10))}, Pixels(10),
				Fade(s_Colors.Text, opacity));
	}
	ImGui::EndDisabled();
	Hint(hint, keys);
	return isPressed && isEnabled;
}

void ToolGap()
{
	ImGui::SameLine(0, Pixels(7));
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImGui::GetWindowDrawList()->AddRectFilled(
		{at.x, at.y + Pixels(3)}, {at.x + 1, at.y + FieldHeight() - Pixels(3)}, s_Colors.Edge);
	ImGui::Dummy({1, FieldHeight()});
	ImGui::SameLine(0, Pixels(7));
}

float PillWidth(Icon icon, std::string_view text, const PillLook& look)
{
	const bool isJoined = look.Corners != ImDrawFlags_RoundAll;
	const float padding = Pixels(!text.empty() ? 9.0f : look.Opens || isJoined ? 8.0f : 5.0f);
	float width = 2 * padding + TextWidth(text) + (look.Opens ? Pixels(13) : 0);
	if (icon != Icon::None)
		width += Pixels(15) + (text.empty() ? 0 : Pixels(6));
	return std::ceil(width);
}

bool Pill(
	const char* id, Icon icon, std::string_view text, const PillLook& look, std::string_view hint, const char* keys)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	const bool isJoined = look.Corners != ImDrawFlags_RoundAll;
	const float height = FieldHeight(), glyph = Pixels(15), width = PillWidth(icon, text, look),
				padding = Pixels(!text.empty()            ? 9.0f
								 : look.Opens || isJoined ? 8.0f
														  : 5.0f);
	const ImVec2 at = window->DC.CursorPos, end{at.x + width, at.y + height};
	const bool isPressed = ImGui::InvisibleButton(id, {width, height}) && look.IsEnabled,
			   isHovered = ImGui::IsItemHovered() && look.IsEnabled;
	const ImU32 ink = Fade(s_Colors.Bright, look.IsEnabled ? 1.0f : 0.4f), body = look.IsOn
																					  ? Fade(s_Colors.Selected, 0.92f)
																				  : isHovered ? s_Colors.GlassHot
																							  : s_Colors.Glass;
	ImDrawList* list = window->DrawList;
	list->AddRectFilled(at, end, body, height / 2, look.Corners);
	list->AddRect(
		at, end, isHovered ? IM_COL32(255, 255, 255, 60) : s_Colors.GlassEdge, height / 2, 1.0f, look.Corners);
	float x = at.x + padding;
	if (icon != Icon::None)
	{
		DrawIcon(list, icon, {x, Middle(at.y, end.y, glyph)}, glyph, ink);
		x += glyph + Pixels(6);
	}
	TextIn(list, {x, at.y}, end, text, ink);
	if (look.Opens)
		DrawIcon(list, Icon::Down, {end.x - padding - Pixels(8), Middle(at.y, end.y, Pixels(9))}, Pixels(9),
			Fade(ink, 0.75f));
	Hint(hint, keys);
	return isPressed;
}

// --- fields ---

std::string Sentence(std::string text)
{
	if (!text.empty())
		text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
	return text;
}

bool SearchField(const char* id, const char* hint, std::string& text, float width)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (window->SkipItems)
		return false;
	const ImVec2 at = window->DC.CursorPos;
	const float height = FieldHeight(), glyph = Pixels(14), before = Pixels(28);
	const ImRect box(at, {at.x + width, at.y + height});
	ImDrawList* list = window->DrawList;
	list->AddRectFilled(box.Min, box.Max, s_Colors.Well, height / 2);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, ImGui::GetStyle().FramePadding.y));
	ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
	for (const ImGuiCol color : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive})
		ImGui::PushStyleColor(color, 0);
	ImGui::SetCursorScreenPos({at.x + before, at.y});
	ImGui::SetNextItemWidth(std::max(Pixels(10), width - before - height));
	const std::string label = std::string("##") + id; // Its name is not shown.
	bool isChanged = ImGui::InputTextWithHint(label.c_str(), hint, &text, ImGuiInputTextFlags_EscapeClearsAll);
	// Escape clears it first. With nothing in it, it would only leave the field, and a menu would stay open.
	if (ImGui::IsItemDeactivated() && text.empty() && ImGui::IsKeyPressed(ImGuiKey_Escape, false) &&
		(window->RootWindow->Flags & ImGuiWindowFlags_Popup))
		ImGui::CloseCurrentPopup();
	const bool isActive = ImGui::IsItemActive(),
			   isHovered = ImGui::IsMouseHoveringRect(box.Min, box.Max) && ImGui::IsWindowHovered();
	ImGui::PopStyleColor(3);
	ImGui::PopStyleVar(2);
	list->AddRect(box.Min, box.Max,
		isActive    ? s_Colors.Accent
		: isHovered ? s_Colors.EdgeHot
					: s_Colors.Edge,
		height / 2);
	DrawIcon(list, Icon::Search, {at.x + Pixels(9), Middle(box.Min.y, box.Max.y, glyph)}, glyph,
		isActive ? s_Colors.Text : s_Colors.Dim);
	if (!text.empty())
	{
		ImGui::SetCursorScreenPos({box.Max.x - height, at.y});
		ImGui::PushID(id);
		if (Button("##clear", Icon::Close, {.Width = height, .IconSize = 12, .IconColor = s_Colors.Dim}, "Clear"))
		{
			text.clear();
			isChanged = true;
		}
		ImGui::PopID();
	}
	ImGui::SetCursorScreenPos(at);
	ImGui::Dummy({width, height});
	return isChanged;
}

namespace
{

bool HasBar(const NumberLook& look)
{
	const double range = look.High - look.Low;
	return look.HasBar && std::isfinite(range) && range > 0;
}

double StepOf(const NumberLook& look, double from)
{
	if (look.IsWhole)
		return std::max(1.0, look.Step);
	if (look.Step > 0)
		return look.Step;
	// 1500 goes by tens, 3 by hundredths.
	const double raw = HasBar(look) ? (look.High - look.Low) / 500 : std::max(std::abs(from) / 100, 0.05);
	const double ten = std::pow(10.0, std::floor(std::log10(raw)));
	return ten * (raw / ten < 1.5 ? 1 : raw / ten < 3.5 ? 2 : 5);
}

// The number that is being dragged. There is one mouse.
struct NumberDrag
{
	ImGuiID Id = 0;
	double From = 0, Moved = 0;
	bool IsFarEnough = false; // Else it was a click.
	bool HasChanged = false;
	bool IsOver = false; // Esc ended it, though the button is still down.
};
NumberDrag s_Drag;

// What was in the field when typing began: a number that goes on changing by itself is not one that was typed.
struct NumberTyping
{
	ImGuiID Id = 0;
	std::string Text;
};
NumberTyping s_Typing;

Edit DragNumber(double& value, const NumberLook& look)
{
	const ImGuiIO& io = ImGui::GetIO();
	Edit edit;
	if (!s_Drag.IsOver && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
	{
		s_Drag.IsOver = true;
		if (s_Drag.HasChanged)
		{
			value = s_Drag.From;
			edit.IsTakenBack = true;
		}
	}
	if (s_Drag.IsOver)
		return edit;
	// A thing of several has no number to begin from.
	s_Drag.IsFarEnough |= !look.IsMixed && ImGui::IsMouseDragPastThreshold(0, Pixels(3));
	if (!s_Drag.IsFarEnough || io.MouseDelta.x == 0)
		return edit;
	const double step = StepOf(look, s_Drag.From),
				 unit = HasBar(look) && !look.Axis ? (look.High - look.Low) / Pixels(400) : step / ThemeScale(),
				 fine = io.KeyShift && !look.IsWhole ? step * 0.1 : step;
	s_Drag.Moved += double(io.MouseDelta.x) * unit * (io.KeyShift ? 0.1 : io.KeyCtrl ? 10 : 1);
	const double wanted = std::round((s_Drag.From + s_Drag.Moved) / fine) * fine,
				 kept = std::clamp(wanted, look.Low, look.High);
	if (kept != wanted)
		s_Drag.Moved = kept - s_Drag.From; // So that it turns back at once at an end.
	if (kept != value)
	{
		value = kept;
		edit.IsChanged = s_Drag.HasChanged = true;
	}
	return edit;
}

} // namespace

std::string NumberText(double value, const NumberLook& look)
{
	if (!std::isfinite(value))
		return "-";
	if (look.IsWhole)
		return std::format("{:.0f}", value);
	const double size = std::abs(value);
	std::string text = std::format("{:.{}f}", value, size >= 1000 ? 1 : size >= 100 ? 2 : size >= 10 ? 3 : 4);
	text.erase(text.find_last_not_of('0') + 1);
	if (text.back() == '.')
		text.pop_back();
	return text == "-0" ? "0" : text;
}

bool ReadNumber(std::string_view text, const NumberLook& look, double& value)
{
	std::string whole;
	for (const char letter : text)
		if (letter != ' ')
			whole += letter == ',' ? '.' : letter;
	const char *at = whole.c_str(), *end = at + whole.size();
	const auto read = [&](double& number)
	{
		at += at != end && *at == '+';
		const auto [stop, error] = std::from_chars(at, end, number);
		const bool isGood = error == std::errc() && std::isfinite(number);
		at = stop;
		return isGood;
	};
	double number = 0;
	if (!read(number))
		return false;
	while (at != end && std::string_view("+-*/").find(*at) != std::string_view::npos)
	{
		const char sign = *at++;
		double other = 0;
		if (!read(other) || (sign == '/' && other == 0))
			return false;
		number = sign == '+'   ? number + other
				 : sign == '-' ? number - other
				 : sign == '*' ? number * other
							   : number / other;
	}
	const auto [low, high] = look.Typed.value_or(std::pair(look.Low, look.High));
	value = std::clamp(look.IsWhole ? std::round(number) : number, low, high);
	return true;
}

Edit NumberField(const char* id, double& value, const NumberLook& look, float width)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (window->SkipItems)
		return {};
	ImGuiContext& context = *ImGui::GetCurrentContext();
	const ImGuiID item = window->GetID(id);
	const ImVec2 at = window->DC.CursorPos;
	const ImRect box(at, {at.x + width, at.y + FieldHeight()});
	ImGui::ItemSize(box, context.Style.FramePadding.y);
	if (!ImGui::ItemAdd(box, item, nullptr, ImGuiItemFlags_Inputable))
		return {};
	NameItem(item, id);
	Edit edit;
	const bool isDisabled = IsDisabled(), isHovered = ImGui::ItemHoverable(box, item, context.LastItemData.ItemFlags);
	bool isTyping = ImGui::TempInputIsActive(item);
	if (!isTyping && !isDisabled)
	{
		if (isHovered && ImGui::IsMouseClicked(0, ImGuiInputFlags_None, item))
		{
			ImGui::SetKeyOwner(ImGuiKey_MouseLeft, item);
			ImGui::SetActiveID(item, window);
			ImGui::SetFocusID(item, window);
			ImGui::FocusWindow(window);
			s_Drag = {.Id = item, .From = value};
		}
		else if (context.NavActivateId == item)
			isTyping = true; // Tab came here.
		if (context.ActiveId == item && s_Drag.Id == item)
		{
			if (context.IO.MouseDown[0])
				edit = DragNumber(value, look);
			else
			{
				ImGui::ClearActiveID();
				edit.IsDone = s_Drag.HasChanged && !s_Drag.IsOver;
				if (!s_Drag.IsFarEnough && !s_Drag.IsOver)
				{
					isTyping = true;
					context.NavActivateId = item;
					context.NavActivateFlags = ImGuiActivateFlags_PreferInput;
				}
				s_Drag = {};
			}
		}
	}
	if (isHovered && !isTyping)
		ImGui::SetMouseCursor(look.IsMixed ? ImGuiMouseCursor_TextInput : ImGuiMouseCursor_ResizeEW);

	ImDrawList* list = window->DrawList;
	PushFace(Face::Strong);
	const float radius = Pixels(3), strip = look.Axis ? Pixels(4) : 0,
				letter = look.Letter ? std::max(Pixels(16), TextWidth(look.Letter) + Pixels(9)) : 0;
	PopFace();
	const bool isActive = isTyping || (context.ActiveId == item && !s_Drag.IsOver);
	list->AddRectFilled(box.Min, box.Max, isHovered ? s_Colors.WellHot : s_Colors.Well, radius);
	const auto drawAxis = [&](float opacity)
	{
		if (look.Axis)
			list->AddRectFilled(
				box.Min, {box.Min.x + strip, box.Max.y}, Fade(look.Axis, opacity), radius, ImDrawFlags_RoundLeft);
		if (!look.Letter)
			return;
		PushFace(Face::Strong);
		TextIn(list, {box.Min.x + strip, box.Min.y}, {box.Min.x + strip + letter, box.Max.y}, look.Letter,
			Fade(look.Axis ? look.Axis : s_Colors.Dim, opacity), 0.5f);
		PopFace();
	};
	if (isTyping)
	{
		if (!ImGui::TempInputIsActive(item))
		{
			s_Typing = {item, look.IsMixed ? std::string() : NumberText(value, look)};
			if (ImGuiInputTextState* old = ImGui::GetInputTextState(item))
				old->ID = 0; // Else Ctrl+Z would go through what was typed here the last time.
		}
		std::array<char, 64> buffer{};
		s_Typing.Text.copy(buffer.data(), buffer.size() - 1);
		ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
		ImGui::PushStyleColor(ImGuiCol_Border, s_Colors.Accent);
		ImGui::PushStyleVar(
			ImGuiStyleVar_FramePadding, ImVec2(look.Letter ? Pixels(5) : Pixels(8), context.Style.FramePadding.y));
		const float inside = look.Letter ? strip + letter - Pixels(3) : 0; // So that the number stays where it was.
		const ImGuiItemFlags flags = context.LastItemData.ItemFlags;
		context.LastItemData.ItemFlags = (flags | ImGuiItemFlags_NoMarkEdited) & ~ImGuiItemFlags_LiveEditOnInputText;
		const bool isTyped = ImGui::TempInputText({box.Min.x + inside, box.Min.y, box.Max.x, box.Max.y}, item, id,
			buffer.data(), int(buffer.size()), ImGuiInputTextFlags_AutoSelectAll);
		context.LastItemData.ItemFlags = flags;
		ImGui::PopStyleVar();
		ImGui::PopStyleColor(2);
		drawAxis(1);
		double typed = value;
		if (isTyped && ReadNumber(buffer.data(), look, typed) && (typed != value || look.IsMixed))
		{
			value = typed;
			edit.IsChanged = edit.IsDone = true;
		}
		return edit;
	}

	if (HasBar(look) && !look.IsMixed)
	{
		const float share = float(std::clamp((value - look.Low) / (look.High - look.Low), 0.0, 1.0));
		if (share > 0)
		{
			list->PushClipRect(box.Min, {std::floor(box.Min.x + std::max(2.0f, width * share)), box.Max.y}, true);
			list->AddRectFilled(box.Min, box.Max,
				isActive    ? Mixed(s_Colors.Well, s_Colors.Accent, 0.5f)
				: isHovered ? s_Colors.FillHot
							: s_Colors.Fill,
				radius);
			list->PopClipRect();
		}
	}
	list->AddRect(box.Min, box.Max, isActive ? s_Colors.Accent : isHovered ? s_Colors.EdgeHot : s_Colors.Edge, radius);
	drawAxis(isDisabled ? 0.6f : 1.0f);
	const float x = box.Min.x + strip + (look.Letter ? letter + Pixels(2) : Pixels(look.Axis ? 5.0f : 8.0f)),
				right = box.Max.x - Pixels(4), opacity = isDisabled ? 0.45f : 1.0f;
	if (look.IsMixed)
	{
		TextIn(list, {x, box.Min.y}, {right, box.Max.y}, "several", s_Colors.Dim);
		return edit;
	}
	const std::string text = NumberText(value, look);
	const bool isLit = isHovered || isActive;
	TextIn(list, {x, box.Min.y}, {right, box.Max.y}, text, Fade(isLit ? s_Colors.Bright : s_Colors.Text, opacity));
	const std::string_view unit = look.Unit;
	const float after = x + TextWidth(text) + (unit.starts_with('\xC2') ? 0 : Pixels(4)); // Degrees stand close.
	// In narrow fields side by side it would fit for some numbers only.
	const bool hasRoom = !look.Letter || unit.starts_with('\xC2') || width >= Pixels(84);
	if (!unit.empty() && hasRoom && after + TextWidth(unit) <= right)
		TextIn(list, {after, box.Min.y}, {right, box.Max.y}, unit, Fade(isLit ? s_Colors.Text : s_Colors.Dim, opacity));
	return edit;
}

bool CheckBox(const char* id, bool& isOn, bool isMixed)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (window->SkipItems)
		return false;
	const ImGuiID item = window->GetID(id);
	const ImVec2 at = window->DC.CursorPos;
	const float side = Pixels(17);
	const ImRect box(at, {at.x + side, at.y + FieldHeight()});
	ImGui::ItemSize(box, ImGui::GetStyle().FramePadding.y);
	if (!ImGui::ItemAdd(box, item))
		return false;
	NameItem(item, id);
	bool isHovered = false, isHeld = false;
	const bool isPressed = ImGui::ButtonBehavior(box, item, &isHovered, &isHeld);
	if (isPressed)
		isOn = isMixed || !isOn;
	const float y = Middle(box.Min.y, box.Max.y, side), opacity = IsDisabled() ? 0.5f : 1.0f;
	const bool isFull = isOn && !isMixed;
	const ImVec2 low{at.x, y}, high{at.x + side, y + side};
	ImDrawList* list = window->DrawList;
	list->AddRectFilled(low, high,
		isFull      ? Fade(s_Colors.Selected, opacity)
		: isHovered ? s_Colors.WellHot
					: s_Colors.Well,
		Pixels(3));
	list->AddRect(low, high, isHovered ? s_Colors.Knob : isFull ? s_Colors.Accent : s_Colors.EdgeHot, Pixels(3));
	if (isMixed)
		list->AddRectFilled(
			{low.x + Pixels(4), y + side / 2 - 1}, {high.x - Pixels(4), y + side / 2 + 1}, s_Colors.Dim);
	else if (isOn)
		DrawIcon(list, Icon::Check, {low.x + Pixels(2), y + Pixels(2)}, side - 2 * Pixels(2),
			Fade(s_Colors.Bright, opacity));
	return isPressed;
}

bool ListField(const char* id, std::string_view text, const ListLook& look, float width)
{
	const float height = FieldHeight(), arrow = Pixels(9), glyph = Pixels(14);
	const ImVec2 low = ImGui::GetCursorScreenPos(), high{low.x + width, low.y + height};
	const bool isPressed = ImGui::InvisibleButton(id, {width, height}), isHovered = ImGui::IsItemHovered();
	ImDrawList* list = ImGui::GetWindowDrawList();
	DrawWell(list, low, high, isHovered);
	const ImU32 ink = look.IsFaint ? s_Colors.Dim : isHovered ? s_Colors.Bright : s_Colors.Text;
	if (look.Title.empty())
	{
		if (look.Look != Icon::None)
			DrawIcon(list, look.Look, {low.x + Pixels(5), std::floor((low.y + high.y - glyph) / 2)}, glyph,
				look.IconColor ? look.IconColor : s_Colors.Dim);
		TextIn(list, {low.x + Pixels(look.Look == Icon::None ? 8.0f : 24.0f), low.y}, {high.x - Pixels(20), high.y},
			text, ink);
		DrawIcon(
			list, Icon::Down, {high.x - Pixels(15), std::floor((low.y + high.y - arrow) / 2)}, arrow, s_Colors.Dim);
		return isPressed;
	}
	const float from = std::max(low.x + Pixels(8), high.x - arrow - Pixels(11) - TextWidth(text));
	TextIn(list, {low.x + Pixels(8), low.y}, {from - Pixels(5), high.y}, look.Title, s_Colors.Dim);
	TextIn(list, {from, low.y}, {high.x - arrow - Pixels(9), high.y}, text, ink);
	DrawIcon(
		list, Icon::Down, {high.x - arrow - Pixels(6), std::floor(low.y + (height - arrow) / 2)}, arrow, s_Colors.Dim);
	return isPressed;
}

bool ChoiceField(const char* id, int& index, std::span<const std::string> choices, float width, bool isMixed)
{
	const bool isKnown = index >= 0 && static_cast<size_t>(index) < choices.size();
	const std::string shown = isMixed ? "several" : isKnown ? choices[static_cast<size_t>(index)] : "";
	const ImVec2 at = ImGui::GetCursorScreenPos(), end{at.x + width, at.y + FieldHeight()};
	const bool isHovered = ImGui::IsMouseHoveringRect(at, end) && ImGui::IsWindowHovered();
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRectFilled(at, end, isHovered ? s_Colors.WellHot : s_Colors.Well, Pixels(3));
	ImGui::SetNextItemWidth(width);
	for (const ImGuiCol color : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive})
		ImGui::PushStyleColor(color, 0);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Pixels(4), Pixels(4)));
	const ImGuiID item = ImGui::GetID(id);
	const bool isOpen = ImGui::BeginCombo(id, "", ImGuiComboFlags_NoArrowButton | ImGuiComboFlags_HeightLarge);
	NameItem(item, id);
	ImGui::PopStyleVar();
	ImGui::PopStyleColor(3);
	bool isChanged = false;
	if (isOpen)
	{
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Pixels(6), Pixels(1)));
		for (size_t i = 0; i < choices.size(); i++)
		{
			ImGui::PushID(static_cast<int>(i));
			const bool isIt = !isMixed && static_cast<int>(i) == index;
			if (ChoiceRow(choices[i].c_str(), Icon::None, isIt, {}, std::max(width - Pixels(8), Pixels(90))))
			{
				isChanged = !isIt;
				index = static_cast<int>(i);
				ImGui::CloseCurrentPopup();
			}
			if (isIt && ImGui::IsWindowAppearing())
				ImGui::SetScrollHereY();
			ImGui::PopID();
		}
		ImGui::PopStyleVar();
		ImGui::EndCombo();
	}
	const bool isDisabled = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
	const float arrow = Pixels(11);
	TextIn(list, {at.x + Pixels(8), at.y}, {end.x - arrow - Pixels(12), end.y}, shown,
		Fade(isMixed     ? s_Colors.Dim
			 : isHovered ? s_Colors.Bright
						 : s_Colors.Text,
			isDisabled ? 0.45f : 1.0f));
	DrawIcon(list, Icon::Down, {end.x - arrow - Pixels(7), Middle(at.y, end.y, arrow)}, arrow, s_Colors.Dim);
	return isChanged;
}

Edit ColorField(const char* id, vec4& color, bool hasOpacity, float width, bool isMixed)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (window->SkipItems)
		return {};
	const ImVec2 at = window->DC.CursorPos, end{at.x + width, at.y + FieldHeight()};
	const bool isPressed = ImGui::InvisibleButton(id, {width, FieldHeight()}), isHovered = ImGui::IsItemHovered();
	ImDrawList* list = window->DrawList;
	// Over 1 it is light, of which the swatch shows the hue at full strength.
	const float most = std::max({color.r, color.g, color.b, 1.0f});
	list->AddRectFilled(at, end, isMixed ? s_Colors.Well : ColorOnScreen(vec3(color)), Pixels(3));
	if (hasOpacity && !isMixed && color.a < 1)
	{
		const float x = std::floor(at.x + width * 0.7f);
		ImGui::RenderColorRectWithAlphaCheckerboard(list, {x, at.y}, end, ColorOnScreen(vec3(color), color.a), 1.0f,
			Pixels(6), {0, 0}, Pixels(3), ImDrawFlags_RoundRight);
	}
	list->AddRect(at, end, isHovered ? s_Colors.EdgeHot : s_Colors.Edge, Pixels(3));
	if (isMixed)
		TextIn(list, {at.x + Pixels(8), at.y}, end, "several", s_Colors.Dim);
	ImGui::PushID(id);
	if (isPressed)
		ImGui::OpenPopup("pick");
	Edit edit;
	const Unzoomed whole; // Whatever canvas the field is on.
	ImGui::SetNextWindowPos({at.x, end.y + Pixels(2)}, ImGuiCond_Appearing);
	if (ImGui::BeginPopup("pick"))
	{
		const float wide = Pixels(220);
		ImGui::SetNextItemWidth(wide);
		vec4 shown(ToSrgb(vec3(color) / most), color.a);
		ImGuiColorEditFlags flags = ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoSidePreview |
									ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel;
		flags |= hasOpacity ? ImGuiColorEditFlags_AlphaBar : ImGuiColorEditFlags_NoAlpha;
		if (ImGui::ColorPicker4("##wheel", &shown.x, flags))
		{
			color = vec4(FromSrgb(vec3(shown)) * most, shown.a);
			edit.IsChanged = true;
		}
		edit.IsDone = ImGui::IsItemDeactivatedAfterEdit();
		constexpr std::array ids = {"##r", "##g", "##b", "##a"};
		const int count = hasOpacity ? 4 : 3;
		const float each = std::floor((wide - Pixels(4) * float(count - 1)) / float(count));
		for (int i = 0; i < count; i++)
		{
			if (i > 0)
				ImGui::SameLine(0, Pixels(4));
			double part = double(color[i]);
			const NumberLook look{.Low = 0, .Step = 0.01, .Axis = i < 3 ? s_Colors.Axis(i) : s_Colors.Dim};
			const Edit one = NumberField(ids[size_t(i)], part, look, each);
			color[i] = float(part);
			edit.IsChanged |= one.IsChanged;
			edit.IsDone |= one.IsDone;
			edit.IsTakenBack |= one.IsTakenBack;
		}
		ImGui::EndPopup();
	}
	ImGui::PopID();
	return edit;
}

Edit TextField(const char* id, std::string& text, float width, bool isMixed)
{
	std::string typed = isMixed ? std::string() : text;
	const ImVec2 at = ImGui::GetCursorScreenPos(), end{at.x + width, at.y + FieldHeight()};
	const bool isHovered = ImGui::IsMouseHoveringRect(at, end) && ImGui::IsWindowHovered(),
			   isTyping = ImGui::GetActiveID() == ImGui::GetID(id);
	ImGui::GetWindowDrawList()->AddRectFilled(at, end, isHovered ? s_Colors.WellHot : s_Colors.Well, Pixels(3));
	for (const ImGuiCol color : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive})
		ImGui::PushStyleColor(color, 0);
	ImGui::PushStyleColor(ImGuiCol_Border, isTyping ? s_Colors.Accent : s_Colors.Edge);
	ImGui::PushItemFlag(ImGuiItemFlags_LiveEditOnInputText, false); // It counts when it is finished.
	ImGui::SetNextItemWidth(width);
	const bool isEdited = ImGui::InputTextWithHint(id, isMixed ? "several" : "", &typed) && (isMixed || typed != text);
	ImGui::PopItemFlag();
	ImGui::PopStyleColor(4);
	if (!isEdited)
		return {};
	text = typed;
	return {.IsChanged = true, .IsDone = true};
}

bool BeginPicker(const char* id, bool isPressed, std::string& words, float width)
{
	const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
	if (isPressed)
	{
		ImGui::OpenPopup(id);
		words.clear();
	}
	if (!BeginPopupMenu(id, {low.x, high.y + Pixels(2)}))
		return false;
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	SearchField("pick search", "Search...", words, width);
	return true;
}

void DragNamesWidth(float& share, float top)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	const ImRect& room = window->InnerRect;
	const float x = std::floor(room.Min.x + room.GetWidth() * share);
	const ImVec2 most = window->DC.CursorMaxPos; // It is no content, else the rows could be scrolled out of sight.
	top = std::max(top, room.Min.y);
	if (top >= room.Max.y)
		return;
	ImGui::SetCursorScreenPos({x - Pixels(4), top});
	ImGui::InvisibleButton("names and values", {Pixels(6), std::max(1.0f, room.Max.y - top)});
	window->DC.CursorMaxPos = most;
	if (!ImGui::IsItemHovered() && !ImGui::IsItemActive())
		return;
	ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
	window->DrawList->AddRectFilled({x - 1, top}, {x, room.Max.y}, s_Colors.Accent);
	if (ImGui::IsItemActive())
		share = std::clamp((ImGui::GetIO().MousePos.x - room.Min.x) / room.GetWidth(), 0.15f, 0.8f);
}

bool Section(const char* label, bool& isOpen, Icon icon, std::string_view remark, float reservedAtRight)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (window->SkipItems)
		return isOpen;
	const ImGuiID id = window->GetID(label);
	const float height = Pixels(26), arrow = Pixels(11), glyph = Pixels(16);
	const ImRect box({window->InnerRect.Min.x, window->DC.CursorPos.y},
		{window->InnerRect.Max.x - reservedAtRight, window->DC.CursorPos.y + height});
	ImGui::ItemSize({0, height});
	if (!ImGui::ItemAdd(box, id))
		return isOpen;
	NameItem(id, label);
	bool isHovered = false, isHeld = false;
	if (ImGui::ButtonBehavior(box, id, &isHovered, &isHeld))
		isOpen = !isOpen;
	ImDrawList* list = window->DrawList;
	const float bottom = box.Max.y - 1;
	list->AddRectFilled(box.Min, {window->InnerRect.Max.x, bottom}, isHovered ? s_Colors.HeaderHot : s_Colors.Header);
	float x = box.Min.x + Pixels(8);
	DrawIcon(list, isOpen ? Icon::Down : Icon::Right, {x, Middle(box.Min.y, bottom, arrow)}, arrow, s_Colors.Dim);
	x += Pixels(18);
	if (icon != Icon::None)
	{
		DrawIcon(list, icon, {x, Middle(box.Min.y, bottom, glyph)}, glyph, s_Colors.Text);
		x += Pixels(22);
	}
	float right = box.Max.x - Pixels(8);
	if (!remark.empty())
	{
		const float wide = TextWidth(remark);
		TextIn(list, {right - wide, box.Min.y}, {right + 1, bottom}, remark, s_Colors.Dim);
		right -= wide + Pixels(8);
	}
	PushFace(Face::Strong);
	TextIn(list, {x, box.Min.y}, {right, bottom}, ShownPart(label), s_Colors.Bright);
	PopFace();
	return isOpen;
}

// --- tabs and menus ---

std::string PanelName(const char* shown)
{
	return std::format("       {}###{}", shown, shown);
}

void PanelIcon(Icon icon)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float size = Pixels(15);
	ImDrawList* list = window->DrawList;
	ImRect place = window->TitleBarRect(), clip = place;
	bool isInFront = true;
	if (window->DockIsActive && window->DockNode && window->DockNode->HostWindow)
	{
		const ImGuiDockNode& node = *window->DockNode;
		if (!node.TabBar || node.IsHiddenTabBar())
			return;
		place = window->DC.DockTabItemRect;
		clip = node.TabBar->BarRect;
		list = node.HostWindow->DrawList;
		isInFront = node.VisibleWindow == window;
		// Of its name, from the next picture on.
		window->DockStyle.Colors[ImGuiWindowDockStyleCol_Text] = isInFront ? s_Colors.Text : s_Colors.Away;
	}
	else if (window->Flags & ImGuiWindowFlags_NoTitleBar)
		return;
	if (place.GetWidth() <= 0)
		return;
	list->PushClipRect(clip.Min, clip.Max, false);
	DrawIcon(list, icon, {place.Min.x + Pixels(8), Middle(place.Min.y, place.Max.y, size)}, size,
		isInFront ? s_Colors.Text : s_Colors.Away);
	list->PopClipRect();
}

void DrawSelectedRow(ImDrawList* list, ImVec2 low, ImVec2 high, bool isPanelInUse, bool isMain)
{
	const ImU32 body = isPanelInUse ? s_Colors.Selected : s_Colors.SelectedDim;
	list->AddRectFilled(low, high, isMain ? body : Mixed(body, s_Colors.Panel, 0.38f));
	list->AddRectFilled(
		low, {low.x + Pixels(2), high.y}, isPanelInUse && isMain ? s_Colors.AccentHot : s_Colors.Accent);
}

namespace
{

void PushMenuSpacing()
{
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Pixels(8), Pixels(7)));
}

// In a menu that hangs in the air over the viewport, and in those that open out of it.
bool s_IsInBubble = false;

constexpr ImU32 s_BubbleRow = IM_COL32(255, 255, 255, 20);

ImRect RoomForPopups()
{
	const ImGuiViewport* screen = ImGui::GetMainViewport();
	return {screen->Pos.x + Pixels(4), screen->Pos.y + Pixels(4), screen->Pos.x + screen->Size.x - Pixels(4),
		screen->Pos.y + screen->Size.y - Pixels(4)};
}

// There, or as much further in as it takes to see all of it. Its size is known from its second picture on, and its
// first one is not shown.
void PlacePopup(const char* id, ImVec2 at, bool isAbove = false)
{
	const std::string name = std::format("##Popup_{:08x}", ImGui::GetID(id)); // As Dear ImGui calls it.
	ImGuiWindow* window = ImGui::FindWindowByName(name.c_str());
	const ImRect room = RoomForPopups();
	const bool isKnown = window && window->WasActive;
	if (isKnown)
	{
		const ImVec2 size = ImGui::CalcWindowNextAutoFitSize(window);
		if (isAbove)
			at.y -= size.y;
		at.x = std::max(room.Min.x, std::min(at.x, room.Max.x - size.x));
		at.y = std::max(room.Min.y, std::min(at.y, room.Max.y - size.y));
	}
	ImGui::SetNextWindowPos(at, ImGuiCond_None, {0, isAbove && !isKnown ? 1.0f : 0.0f});
}

bool BeginMenuHere(const char* id)
{
	PushMenuSpacing(); // Before it begins, because the gap between its columns is taken from this then.
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Pixels(6), Pixels(8)));
	const bool isOpen = ImGui::BeginPopup(id);
	ImGui::PopStyleVar();
	if (!isOpen)
		ImGui::PopStyleVar();
	return isOpen;
}

// Its ground in one piece with its tip: two that overlap would be seen through each other.
void DrawBubble(float x, float tip)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float radius = window->WindowRounding, half = Pixels(8);
	const ImVec2 low = window->Pos, high{low.x + window->Size.x, low.y + window->Size.y};
	const bool hasTip = low.y > tip + Pixels(3); // Else there was no room below, and it lies over its button.
	x = std::floor(std::clamp(x, low.x + radius + half, std::max(low.x + radius + half, high.x - radius - half))) +
		0.5f;
	ImDrawList* list = window->DrawList;
	const auto outline = [&]
	{
		list->PathArcToFast({low.x + radius, low.y + radius}, radius, 6, 9);
		if (hasTip)
			for (const ImVec2 point : {ImVec2(x - half, low.y), ImVec2(x, tip), ImVec2(x + half, low.y)})
				list->PathLineTo(point);
		list->PathArcToFast({high.x - radius, low.y + radius}, radius, 9, 12);
		list->PathArcToFast({high.x - radius, high.y - radius}, radius, 0, 3);
		list->PathArcToFast({low.x + radius, high.y - radius}, radius, 3, 6);
	};
	list->PushClipRectFullScreen();
	outline();
	list->PathFillConcave(s_Colors.GlassMenu);
	outline();
	list->PathStroke(IM_COL32(255, 255, 255, 48), 1.0f, ImDrawFlags_Closed);
	list->PopClipRect();
}

} // namespace

bool MenuItem(const char* label, Icon icon, const char* keys, bool isOn, bool isEnabled)
{
	const bool isPicked = ImGui::MenuItemEx(label, "     ", keys, false, isEnabled);
	const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
	const float size = Pixels(16);
	DrawIcon(ImGui::GetWindowDrawList(), isOn ? Icon::Check : icon, {low.x + Pixels(5), Middle(low.y, high.y, size)},
		size, Fade(isOn ? s_Colors.AccentText : s_Colors.Text, isEnabled ? 1.0f : 0.4f));
	return isPicked;
}

bool BeginMenu(const char* label, Icon icon, bool isEnabled, const char* keys)
{
	ImGuiWindow* around = ImGui::GetCurrentWindow();
	const ImVec2 at = around->DC.CursorPos;
	const float line = ImGui::GetTextLineHeight();
	const bool isInBar = around->DC.LayoutType == ImGuiLayoutType_Horizontal;
	const float spare = std::max(0.0f, ImGui::GetContentRegionAvail().x - float(around->DC.MenuColumns.TotalWidth));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Pixels(6), Pixels(8)));
	ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f); // A menu in a menu is a child of it, with the same edge.
	// In the title row a name lights up without a blue plate.
	for (const ImGuiCol color : {ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive})
		ImGui::PushStyleColor(color, isInBar || s_IsInBubble ? IM_COL32(255, 255, 255, 30) : s_Colors.HeaderHot);
	const bool isOpen = ImGui::BeginMenuEx(label, icon == Icon::None && isInBar ? nullptr : "     ", isEnabled);
	ImGui::PopStyleColor(3);
	ImGui::PopStyleVar(2);
	if (icon != Icon::None)
		DrawIcon(around->DrawList, icon, {at.x + Pixels(1), Middle(at.y, at.y + line, Pixels(16))}, Pixels(16),
			Fade(s_Colors.Text, isEnabled ? 1.0f : 0.4f));
	// Dear ImGui has none here. They stand where those of the other entries do, which make the room.
	if (keys && !isInBar)
		around->DrawList->AddText({at.x + float(around->DC.MenuColumns.OffsetShortcut) + spare, at.y},
			Fade(s_Colors.Dim, isEnabled ? 1.0f : 0.4f), keys);
	if (isOpen)
		PushMenuSpacing();
	return isOpen;
}

void EndMenu()
{
	ImGui::PopStyleVar();
	ImGui::EndMenu();
}

void MenuHeading(const char* text)
{
	PushFace(Face::Strong, s_SmallTextSize);
	ImGui::TextDisabled("%s", text);
	PopFace();
}

bool ChoiceRow(const char* label, Icon icon, bool isOn, std::string_view hint, float width, const char* keys)
{
	ImGuiWindow* window = ImGui::GetCurrentWindow();
	if (window->SkipItems)
		return false;
	const std::string_view shown = ShownPart(label);
	const float height = Pixels(25), padding = Pixels(7), glyph = icon == Icon::None ? 0 : Pixels(17),
				gap = icon == Icon::None ? 0 : Pixels(8), beside = keys && *keys ? TextWidth(keys) + Pixels(20) : 0,
				natural = 2 * padding + glyph + gap + TextWidth(shown) + beside,
				wide = width > 0 ? width : std::max(ImGui::GetContentRegionAvail().x, std::ceil(natural));
	const ImVec2 at = window->DC.CursorPos, end{at.x + wide, at.y + height};
	const bool isPressed = ImGui::InvisibleButton(label, {wide, height}), isHovered = ImGui::IsItemHovered(),
			   isDisabled = IsDisabled();
	ImDrawList* list = window->DrawList;
	const float radius = Pixels(s_IsInBubble ? 6.0f : 3.0f);
	if (isOn)
		list->AddRectFilled(
			at, end, isHovered ? Mixed(s_Colors.Selected, s_Colors.Accent, 0.35f) : s_Colors.Selected, radius);
	else if (isHovered)
		list->AddRectFilled(at, end, s_IsInBubble ? s_BubbleRow : s_Colors.ButtonHot, radius);
	ImGui::RenderNavCursor({at, end}, ImGui::GetItemID());
	const ImU32 ink = Fade(isOn || isHovered ? s_Colors.Bright : s_Colors.Text, isDisabled ? 0.4f : 1.0f);
	DrawIcon(list, icon, {at.x + padding, Middle(at.y, end.y, glyph)}, glyph, ink);
	TextIn(list, {at.x + padding + glyph + gap, at.y}, {end.x - Pixels(4) - beside, end.y}, shown, ink);
	if (beside > 0)
		TextIn(list, {end.x - beside, at.y}, {end.x - padding, end.y}, keys, isOn ? s_Colors.Text : s_Colors.Dim, 1);
	Hint(hint);
	return isPressed;
}

bool BeginPopupMenu(const char* id, ImVec2 at)
{
	PlacePopup(id, at);
	return BeginMenuHere(id);
}

bool BeginPopupMenuAbove(const char* id, ImVec2 at)
{
	PlacePopup(id, at, true);
	return BeginMenuHere(id);
}

bool BeginContextMenu(const char* id)
{
	return BeginMenuHere(id);
}

void EndPopupMenu()
{
	if (s_IsInBubble)
	{
		s_IsInBubble = false;
		ImGui::PopStyleColor(2);
		ImGui::PopStyleVar();
	}
	ImGui::PopStyleVar();
	ImGui::EndPopup();
}

bool BeginQuestion(const char* id, const char* title, float width)
{
	ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
	if (width > 0)
		ImGui::SetNextWindowSizeConstraints({Pixels(width), 0}, {Pixels(width), FLT_MAX});
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Pixels(20), Pixels(18)));
	const bool isOpen = ImGui::BeginPopupModal(id, nullptr,
		ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar |
			ImGuiWindowFlags_NoMove);
	ImGui::PopStyleVar();
	if (!isOpen)
		return false;
	PushFace(Face::Strong, s_TitleSize);
	ImGui::TextUnformatted(title);
	PopFace();
	ImGui::Dummy({1, Pixels(4)});
	return true;
}

void EndQuestion()
{
	ImGui::EndPopup();
}

int Answers(std::span<const char* const> names, bool isFirstPossible)
{
	int given = -1;
	const auto widthOf = [](const char* name) { return std::max(Pixels(96), TextWidth(name) + Pixels(32)); };
	const float gap = Pixels(8);
	float total = gap * float(names.size() - 1);
	for (const char* name : names)
		total += widthOf(name);
	ImGui::Dummy({total, Pixels(10)});
	const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
	ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), right - total));
	for (size_t i = 0; i < names.size(); i++)
	{
		if (i > 0)
			ImGui::SameLine(0, gap);
		// The first is what is most likely wanted, so it has the accent.
		if (Button(names[i], Icon::None,
				{.IsOn = i == 0 && isFirstPossible,
					.IsEnabled = i > 0 || isFirstPossible,
					.IsFlat = false,
					.Width = widthOf(names[i])}))
			given = static_cast<int>(i);
	}
	if (ImGui::IsWindowAppearing())
		return given; // The key that opened it is no answer to it.
	if (isFirstPossible &&
		(ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)))
		given = 0;
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		given = static_cast<int>(names.size()) - 1;
	return given;
}

bool BeginBubbleMenu(const char* id, ImVec2 low, ImVec2 high)
{
	PlacePopup(id, {low.x, high.y + Pixels(11)});
	PushMenuSpacing();
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Pixels(8), Pixels(10)));
	ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, Pixels(12));
	ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
	ImGui::PushStyleColor(ImGuiCol_PopupBg, 0);
	const bool isOpen = ImGui::BeginPopup(id);
	ImGui::PopStyleColor();
	ImGui::PopStyleVar(3);
	if (!isOpen)
	{
		ImGui::PopStyleVar();
		return false;
	}
	DrawBubble((low.x + high.x) / 2, high.y + Pixels(3));
	s_IsInBubble = true;
	ImGui::PushStyleColor(ImGuiCol_HeaderHovered, s_BubbleRow);
	ImGui::PushStyleColor(ImGuiCol_Separator, IM_COL32(255, 255, 255, 32));
	ImGui::PushStyleVar(ImGuiStyleVar_MenuItemRounding, Pixels(6));
	return true;
}

} // namespace Engine::Editor::Ui
