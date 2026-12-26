#pragma once
// How the editor looks: its colours, lettering and sizes. Everything is measured in points, and Pixels() brings that to
// the scale of the screen. Flat, dark greys, one for each surface, and one accent: blue, for what is selected, on or
// changed, and for nothing else.
#include <imgui.h>

#include <cstdint>
#include <optional>

namespace Engine::Editor::Ui
{

struct Palette
{
	ImU32 Shell = IM_COL32(12, 13, 14, 255);  // Behind everything: the gaps between panels.
	ImU32 Strip = IM_COL32(19, 20, 21, 255);  // Of tabs.
	ImU32 Panel = IM_COL32(26, 27, 29, 255);  // The title row, the toolbar and the status bar as well.
	ImU32 Header = IM_COL32(37, 39, 42, 255); // Of a component, of a table.
	ImU32 HeaderHot = IM_COL32(47, 50, 54, 255);
	ImU32 Well = IM_COL32(17, 18, 19, 255); // What one types into: darker than the panel.
	ImU32 WellHot = IM_COL32(22, 23, 25, 255);
	ImU32 Side = IM_COL32(21, 22, 24, 255); // A list beside a panel's contents.
	ImU32 Fill = IM_COL32(38, 41, 45, 255); // How far a number is along its range.
	ImU32 FillHot = IM_COL32(48, 52, 57, 255);
	ImU32 Line = IM_COL32(17, 18, 19, 255); // Between rows.
	ImU32 Edge = IM_COL32(52, 55, 59, 255); // Around fields, between groups of things.
	ImU32 EdgeHot = IM_COL32(98, 104, 112, 255);
	ImU32 Button = IM_COL32(45, 48, 52, 255);
	ImU32 ButtonHot = IM_COL32(59, 63, 68, 255);
	ImU32 ButtonDown = IM_COL32(34, 36, 39, 255);
	ImU32 Tile = IM_COL32(35, 37, 40, 255); // An asset in the Content Browser.
	ImU32 Popup = IM_COL32(32, 34, 36, 255);
	ImU32 Hover = IM_COL32(255, 255, 255, 16); // Over a row.
	ImU32 Text = IM_COL32(204, 208, 213, 255);
	ImU32 Bright = IM_COL32(243, 245, 248, 255);
	ImU32 Dim = IM_COL32(158, 163, 170, 255);
	ImU32 Away = IM_COL32(140, 145, 152, 255); // The name of a tab that is not in front.
	ImU32 Faint = IM_COL32(112, 117, 124, 255);
	ImU32 Knob = IM_COL32(204, 208, 213, 255);
	ImU32 Accent = IM_COL32(46, 134, 236, 255);
	ImU32 AccentHot = IM_COL32(98, 172, 255, 255);
	ImU32 AccentText = IM_COL32(130, 188, 255, 255);
	ImU32 Selected = IM_COL32(29, 80, 142, 255);   // A row.
	ImU32 SelectedDim = IM_COL32(40, 62, 88, 255); // The same in a panel that is not in use.
	ImU32 Warning = IM_COL32(238, 206, 74, 255);
	ImU32 Bad = IM_COL32(240, 98, 92, 255);
	ImU32 Good = IM_COL32(110, 202, 120, 255);
	ImU32 Prefab = IM_COL32(214, 160, 226, 255); // What is a copy of one.
	ImU32 AxisX = IM_COL32(224, 78, 76, 255);
	ImU32 AxisY = IM_COL32(67, 192, 114, 255);
	ImU32 AxisZ = IM_COL32(80, 186, 233, 255);
	ImU32 AxisW = IM_COL32(236, 172, 74, 255); // A fourth number: X, Y, how wide and how high.
	// What lies on the viewport's picture is seen through.
	ImU32 Glass = IM_COL32(17, 18, 20, 195);
	ImU32 GlassHot = IM_COL32(58, 62, 67, 230);
	ImU32 GlassEdge = IM_COL32(255, 255, 255, 24);
	ImU32 GlassMenu = IM_COL32(48, 50, 53, 244);

	ImU32 Axis(int axis) const { return axis == 0 ? AxisX : axis == 1 ? AxisY : AxisZ; }
};
inline constexpr Palette s_Colors;

ImU32 Fade(ImU32 color, float opacity); // Times what it has.
ImU32 Mixed(ImU32 a, ImU32 b, float share);
float BrightnessOf(ImU32 color); // As the eye sees it, from 0 to 1.

inline constexpr float s_TextSize = 16, s_SmallTextSize = 14.5f, s_TitleSize = 19; // Points.

enum class Face : uint8_t
{
	Plain,
	Strong,
	Medium, // Between the two. Of the projects menu.
};

// Puts the fonts, which are inside the program, into the current context of Dear ImGui.
void AddFonts();
// 1 is a screen with 96 dots an inch.
void ApplyTheme(float scale);
float ThemeScale();
float Pixels(float points); // Whole ones, and at least one of anything that is not nothing.

// While there is one of these everything is drawn that much larger, as on a canvas one zooms into. What was pushed to
// the style of Dear ImGui in between has to be gone again at its end.
class Zoomed
{
public:
	explicit Zoomed(float zoom);
	~Zoomed();
	Zoomed(const Zoomed&) = delete;
	Zoomed& operator=(const Zoomed&) = delete;

private:
	ImGuiStyle m_Before;
	float m_Scale;
};
// Out of it again for a while: what opens above a canvas is as large as everywhere.
class Unzoomed
{
public:
	Unzoomed();

private:
	std::optional<Zoomed> m_Back;
};

void PushFace(Face face, float points = 0); // 0: as large as before.
void PopFace();

float RowHeight();   // Of a row in a list or of a property, in pixels.
float FieldHeight(); // Of a field or a button.
float BarHeight();   // Of a toolbar.

} // namespace Engine::Editor::Ui
