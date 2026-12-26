#include "Editor/Window/Theme.h"

#include "Embedded/InterMedium.h"
#include "Embedded/InterRegular.h"
#include "Embedded/InterSemiBold.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace Engine::Editor::Ui
{

namespace
{

float s_Scale = 1, s_WholeScale = 1; // The second without a canvas that is zoomed.

ImFont* AddFont(std::span<const unsigned char> bytes)
{
	ImFontConfig config;
	config.FontDataOwnedByAtlas = false;
	config.OversampleH = 2;
	// The library takes the bytes as they are and only wants to be able to free them.
	return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(
		const_cast<unsigned char*>(bytes.data()), int(bytes.size()), s_TextSize, &config);
}

} // namespace

ImU32 Fade(ImU32 color, float opacity)
{
	const float alpha = float(color >> IM_COL32_A_SHIFT) * std::clamp(opacity, 0.0f, 1.0f);
	return (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(alpha + 0.5f) << IM_COL32_A_SHIFT);
}

ImU32 Mixed(ImU32 a, ImU32 b, float share)
{
	ImU32 mixed = 0;
	for (int shift = 0; shift < 32; shift += 8)
	{
		const float from = float((a >> shift) & 255), to = float((b >> shift) & 255);
		mixed |= static_cast<ImU32>(std::clamp(from + (to - from) * share + 0.5f, 0.0f, 255.0f)) << shift;
	}
	return mixed;
}

float BrightnessOf(ImU32 color)
{
	const auto part = [&](int shift, float weight)
	{ return weight * std::pow(float((color >> shift) & 255) / 255, 2.2f); };
	return part(IM_COL32_R_SHIFT, 0.2126f) + part(IM_COL32_G_SHIFT, 0.7152f) + part(IM_COL32_B_SHIFT, 0.0722f);
}

void AddFonts()
{
	ImFont* plain = AddFont(Embedded::s_InterRegular);
	AddFont(Embedded::s_InterSemiBold); // In the order of Face.
	AddFont(Embedded::s_InterMedium);
	ImGui::GetIO().FontDefault = plain;
}

float ThemeScale()
{
	return s_Scale;
}

float Pixels(float points)
{
	if (points == 0)
		return 0;
	const float whole = std::max(1.0f, std::floor(std::abs(points) * s_Scale + 0.5f));
	return points < 0 ? -whole : whole;
}

float RowHeight()
{
	return Pixels(24);
}

float FieldHeight()
{
	return Pixels(24);
}

float BarHeight()
{
	return Pixels(40);
}

void PushFace(Face face, float points)
{
	ImGui::PushFont(ImGui::GetIO().Fonts->Fonts[static_cast<int>(face)], points);
}

void PopFace()
{
	ImGui::PopFont();
}

namespace
{

ImGuiStyle MakeStyle() // For the scale there is now.
{
	ImGuiStyle style;
	style.FontSizeBase = s_TextSize;
	style.FontScaleDpi = s_Scale;
	style.DisabledAlpha = 0.4f;
	style.WindowPadding = {Pixels(8), Pixels(8)};
	style.WindowRounding = Pixels(4);
	style.WindowBorderSize = 0;
	style.WindowMinSize = {Pixels(120), Pixels(60)};
	style.WindowMenuButtonPosition = ImGuiDir_None;
	style.ChildRounding = 0;
	style.ChildBorderSize = 0;
	style.PopupRounding = Pixels(4);
	style.PopupBorderSize = 1;
	style.FramePadding = {Pixels(8), std::floor((FieldHeight() - s_TextSize * s_Scale) / 2)};
	style.FrameRounding = Pixels(3);
	style.FrameBorderSize = 1;
	style.ItemSpacing = {Pixels(6), Pixels(4)};
	style.ItemInnerSpacing = {Pixels(6), Pixels(4)};
	style.CellPadding = {Pixels(6), 0};
	style.IndentSpacing = Pixels(14);
	style.ScrollbarSize = Pixels(11);
	style.ScrollbarRounding = Pixels(5);
	style.ScrollbarPadding = Pixels(2);
	style.GrabMinSize = Pixels(18);
	style.GrabRounding = Pixels(3);
	style.TabRounding = Pixels(4);
	style.TabBorderSize = 0;
	style.TabBarBorderSize = 0;
	style.TabBarOverlineSize = Pixels(2);
	style.TabCloseButtonMinWidthUnselected = 0;
	style.SeparatorTextBorderSize = 1;
	style.DockingSeparatorSize = Pixels(3);
	style.DragDropTargetRounding = Pixels(3);
	style.HoverDelayNormal = 0.45f;
	style.HoverDelayShort = 0.2f;
	style.CircleTessellationMaxError = 0.2f;

	const auto set = [&](ImGuiCol which, ImU32 color) { style.Colors[which] = ImGui::ColorConvertU32ToFloat4(color); };
	constexpr ImU32 none = 0;
	set(ImGuiCol_Text, s_Colors.Text);
	set(ImGuiCol_TextDisabled, s_Colors.Dim);
	set(ImGuiCol_WindowBg, s_Colors.Panel);
	set(ImGuiCol_ChildBg, none);
	set(ImGuiCol_PopupBg, s_Colors.Popup);
	set(ImGuiCol_Border, s_Colors.Edge);
	set(ImGuiCol_BorderShadow, none);
	set(ImGuiCol_FrameBg, s_Colors.Well);
	set(ImGuiCol_FrameBgHovered, s_Colors.WellHot);
	set(ImGuiCol_FrameBgActive, s_Colors.WellHot);
	set(ImGuiCol_TitleBg, s_Colors.Strip);
	set(ImGuiCol_TitleBgActive, s_Colors.Strip);
	set(ImGuiCol_TitleBgCollapsed, s_Colors.Strip);
	set(ImGuiCol_MenuBarBg, s_Colors.Panel);
	set(ImGuiCol_ScrollbarBg, none);
	set(ImGuiCol_ScrollbarGrab, IM_COL32(64, 68, 73, 255));
	set(ImGuiCol_ScrollbarGrabHovered, IM_COL32(90, 95, 102, 255));
	set(ImGuiCol_ScrollbarGrabActive, IM_COL32(120, 127, 135, 255));
	set(ImGuiCol_CheckMark, s_Colors.AccentHot);
	set(ImGuiCol_CheckboxSelectedBg, s_Colors.Well);
	set(ImGuiCol_SliderGrab, s_Colors.Accent);
	set(ImGuiCol_SliderGrabActive, s_Colors.AccentHot);
	set(ImGuiCol_Button, s_Colors.Button);
	set(ImGuiCol_ButtonHovered, s_Colors.ButtonHot);
	set(ImGuiCol_ButtonActive, s_Colors.ButtonDown);
	set(ImGuiCol_Header, s_Colors.Selected);
	set(ImGuiCol_HeaderHovered, s_Colors.HeaderHot);
	set(ImGuiCol_HeaderActive, s_Colors.Selected);
	set(ImGuiCol_Separator, s_Colors.Edge);
	set(ImGuiCol_SeparatorHovered, s_Colors.Accent);
	set(ImGuiCol_SeparatorActive, s_Colors.AccentHot);
	set(ImGuiCol_ResizeGrip, none);
	set(ImGuiCol_ResizeGripHovered, s_Colors.EdgeHot);
	set(ImGuiCol_ResizeGripActive, s_Colors.Accent);
	set(ImGuiCol_InputTextCursor, s_Colors.Bright);
	set(ImGuiCol_Tab, s_Colors.Strip);
	set(ImGuiCol_TabHovered, s_Colors.Tile);
	set(ImGuiCol_TabSelected, s_Colors.Panel);
	set(ImGuiCol_TabSelectedOverline, s_Colors.Accent);
	set(ImGuiCol_TabDimmed, s_Colors.Strip);
	set(ImGuiCol_TabDimmedSelected, s_Colors.Panel);
	set(ImGuiCol_TabDimmedSelectedOverline, none);
	set(ImGuiCol_DockingPreview, Fade(s_Colors.Accent, 0.8f));
	set(ImGuiCol_DockingEmptyBg, s_Colors.Shell);
	set(ImGuiCol_TableHeaderBg, s_Colors.Header);
	set(ImGuiCol_TableBorderStrong, s_Colors.Line);
	set(ImGuiCol_TableBorderLight, s_Colors.Line);
	set(ImGuiCol_TableRowBg, none);
	set(ImGuiCol_TableRowBgAlt, none);
	set(ImGuiCol_TextLink, s_Colors.AccentText);
	set(ImGuiCol_TextSelectedBg, Fade(s_Colors.Accent, 0.55f));
	set(ImGuiCol_TreeLines, s_Colors.Edge);
	set(ImGuiCol_DragDropTarget, s_Colors.AccentHot);
	set(ImGuiCol_DragDropTargetBg, Fade(s_Colors.Accent, 0.12f));
	set(ImGuiCol_UnsavedMarker, s_Colors.AccentText);
	set(ImGuiCol_NavCursor, s_Colors.AccentHot);
	set(ImGuiCol_NavWindowingHighlight, s_Colors.AccentHot);
	set(ImGuiCol_NavWindowingDimBg, IM_COL32(0, 0, 0, 100));
	set(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 0, 0, 140));
	return style;
}

} // namespace

void ApplyTheme(float scale)
{
	s_Scale = s_WholeScale = std::clamp(scale, 0.5f, 4.0f);
	ImGui::GetStyle() = MakeStyle();
}

Zoomed::Zoomed(float zoom)
	: m_Before(ImGui::GetStyle()),
	  m_Scale(s_Scale)
{
	s_Scale *= zoom;
	ImGuiStyle& style = ImGui::GetStyle();
	style = MakeStyle();
	style.Alpha = m_Before.Alpha;
	ImGui::PushFont(nullptr, s_TextSize);
}

Zoomed::~Zoomed()
{
	ImGui::GetStyle() = m_Before; // First, because the lettering goes back by it.
	s_Scale = m_Scale;
	ImGui::PopFont();
}

Unzoomed::Unzoomed()
{
	if (s_Scale != s_WholeScale)
		m_Back.emplace(s_WholeScale / s_Scale);
}

} // namespace Engine::Editor::Ui
