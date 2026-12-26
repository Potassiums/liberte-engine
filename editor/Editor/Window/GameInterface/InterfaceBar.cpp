// What floats over the paper of the Interface page: at the bottom the tools and the magnet, at the top how large it is
// shown and in which shape.
#include "Editor/Window/GameInterface/InterfacePanel.h"

#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

// Points. The bar: a button is as high as it is wide, and beside some there is a small one that opens what is like it.
constexpr float s_Button = 32, s_More = 16, s_Around = 5, s_Edge = 10;
constexpr float s_Steps[] = {4, 8, 10, 16, 32}; // Units, from one line of the grid to the next.

struct ShapeChoice
{
	const char* Name;
	const char* Note;
	std::optional<vec2> Shape;
};
const ShapeChoice s_Shapes[] = {
	{"As Designed", "Each Canvas at its own size", {}},
	{"16:9", "Most screens", vec2(1920, 1080)},
	{"16:10", "Many laptops, and small computers to hold", vec2(1920, 1200)},
	{"21:9", "Wide screens", vec2(2520, 1080)},
	{"4:3", "Old screens and tablets", vec2(1440, 1080)},
	{"9:16", "A phone held upright", vec2(1080, 1920)},
};

struct BarLook
{
	bool IsOn = false;
	bool IsEnabled = true;
	bool IsSwitch = false; // It is on most of the time, so only its icon is brighter then.
	bool HasMore = false;  // Its right corners belong to the small one beside it.
	bool IsMore = false;   // It is that small one.
};
bool BarButton(const char* id, Icon icon, float width, float height, const BarLook& look, std::string_view hint,
	const char* keys = nullptr)
{
	const ImVec2 low = ImGui::GetCursorScreenPos(), high(low.x + width, low.y + height);
	ImGui::BeginDisabled(!look.IsEnabled);
	const bool isPressed = ImGui::InvisibleButton(id, {width, height}), isHovered = ImGui::IsItemHovered();
	ImGui::EndDisabled();
	NameItem(ImGui::GetItemID(), id);
	const ImU32 body = look.IsOn && !look.IsSwitch ? isHovered ? s_Colors.AccentHot : s_Colors.Accent
					   : isHovered                 ? s_Colors.ButtonHot
												   : 0;
	const ImDrawFlags corners = look.HasMore  ? ImDrawFlags_RoundLeft
								: look.IsMore ? ImDrawFlags_RoundRight
											  : ImDrawFlags_RoundAll;
	ImDrawList* list = ImGui::GetWindowDrawList();
	if (body)
		list->AddRectFilled(low, high, body, Pixels(6), corners);
	const float side = Pixels(look.IsMore ? 9.0f : 18.0f);
	const ImU32 ink = !look.IsEnabled              ? Fade(s_Colors.Text, 0.35f)
					  : look.IsOn && look.IsSwitch ? s_Colors.AccentHot
					  : look.IsOn || isHovered     ? IM_COL32_WHITE
					  : look.IsSwitch              ? s_Colors.Faint
					  : look.IsMore                ? s_Colors.Dim
												   : s_Colors.Text;
	DrawIcon(list, icon, {std::floor(low.x + (width - side) / 2), std::floor(low.y + (height - side) / 2)}, side, ink);
	Hint(hint, keys);
	return isPressed;
}

} // namespace

std::span<const InterfacePanel::ToolSet> InterfacePanel::ToolSets()
{
	static constexpr ToolSet sets[] = {{{Tool::Select}, 1}, {{Tool::Canvas}, 1}, {{Tool::Link}, 1},
		{{Tool::Panel, Tool::Picture, Tool::Button, Tool::Bar, Tool::Box}, 5}, {{Tool::Row, Tool::Column}, 2},
		{{Tool::Text}, 1}};
	return sets;
}

// How much of the bar there is room for.
InterfacePanel::BarParts InterfacePanel::PartsOfBar() const
{
	const float room = m_Paper.High.x - m_Paper.Low.x - 2 * Pixels(s_Edge);
	BarParts parts{.Tools = 2 * Pixels(s_Around), .Magnet = 2 * Pixels(s_Around) + Pixels(s_Button) + Pixels(s_More)};
	for (const ToolSet& set : ToolSets())
		parts.Tools += Pixels(s_Button) + (set.Count > 1 || set.Tools[0] == Tool::Canvas ? Pixels(s_More) : 0);
	if (parts.Tools + parts.Magnet > room)
	{
		parts.IsShort = true;
		parts.Magnet = 0;
		parts.Tools = 2 * Pixels(s_Around) + 2 * Pixels(s_Button) + Pixels(s_More);
	}
	parts.IsThere = parts.Tools <= room && m_Paper.High.y - m_Paper.Low.y > Pixels(120);
	return parts;
}

float InterfacePanel::CoveredBelow() const
{
	return PartsOfBar().IsThere ? Pixels(s_Button + 2 * s_Around + s_Edge) : 0;
}

void InterfacePanel::DrawBar()
{
	const BarParts parts = PartsOfBar();
	m_BarLow = m_BarHigh = {};
	if (!parts.IsThere)
		return;
	const float side = Pixels(s_Button), more = Pixels(s_More), around = Pixels(s_Around);
	const ImVec2 size(parts.Tools + parts.Magnet, side + 2 * around),
		low(std::floor((m_Paper.Low.x + m_Paper.High.x - size.x) / 2), m_Paper.High.y - Pixels(s_Edge) - size.y),
		high(low.x + size.x, low.y + size.y);
	m_BarLow = low;
	m_BarHigh = high;
	m_OnTop.push_back({low.x, low.y, high.x, high.y});
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRectFilled({low.x - Pixels(1), low.y + Pixels(2)}, {high.x + Pixels(1), high.y + Pixels(4)},
		IM_COL32(0, 0, 0, 70), Pixels(11));
	list->AddRectFilled(low, high, s_Colors.Popup, Pixels(10));
	list->AddRect(low, high, s_Colors.Edge, Pixels(10));

	const bool canEdit = CanEdit();
	float x = low.x + around;
	const float y = low.y + around;
	const auto open = [&](const char* menu)
	{
		m_BarMenuAt = {ImGui::GetItemRectMin().x - side, low.y - Pixels(6)};
		m_NewCanvasAt.reset();
		ImGui::OpenPopup(menu);
	};
	const auto tool = [&](Tool one, bool hasMore)
	{
		const ToolText& text = TextOfTool(one);
		const char* problem = one == Tool::Canvas ? WhyNoCanvas() : nullptr;
		ImGui::SetCursorScreenPos({x, y});
		if (BarButton(std::format("##tool {}", text.Name).c_str(), text.Look, side, side,
				{.IsOn = m_Tool == one, .IsEnabled = canEdit && !problem, .HasMore = hasMore},
				std::format("{}\n{}", text.Name, problem ? problem : text.Note),
				text.Key == ImGuiKey_None ? "" : NameOfKeys(text.Key).c_str()))
			ChooseTool(m_Tool == one ? Tool::Select : one);
		x += side;
	};
	if (parts.IsShort)
	{
		tool(Tool::Select, false);
		tool(m_Tool == Tool::Select ? m_LastTool : m_Tool, true);
		ImGui::SetCursorScreenPos({x, y});
		if (BarButton("##more tools", Icon::Up, more, side, {.IsEnabled = canEdit, .IsMore = true}, "All tools"))
			open("more tools");
	}
	else
		for (size_t i = 0; i < ToolSets().size(); i++)
		{
			const ToolSet& set = ToolSets()[i];
			const bool isCanvas = set.Tools[0] == Tool::Canvas, hasMore = set.Count > 1 || isCanvas;
			Tool shown = set.Tools[0];
			for (int j = 0; j < set.Count; j++) // The one of them that was used last.
				if (set.Tools[size_t(j)] == m_Tool ||
					(m_LastOf[i] != Tool::Select && set.Tools[size_t(j)] == m_LastOf[i]))
					shown = set.Tools[size_t(j)] == m_Tool ? m_Tool : shown == m_Tool ? shown : m_LastOf[i];
			if (hasMore)
				m_LastOf[i] = shown;
			tool(shown, hasMore);
			if (!hasMore)
				continue;
			ImGui::SetCursorScreenPos({x, y});
			if (BarButton(std::format("##more {}", TextOfTool(set.Tools[0]).Name).c_str(), Icon::Up, more, side,
					{.IsEnabled = canEdit, .IsMore = true}, isCanvas ? "Sizes and folders" : "Others like it"))
			{
				m_OpenSet = i;
				open(isCanvas ? "canvas sizes" : "tool set");
			}
			x += more;
		}
	if (m_Tool != Tool::Select)
		m_LastTool = m_Tool;
	if (parts.Magnet > 0)
	{
		x += around;
		list->AddRectFilled({x, y + Pixels(4)}, {x + 1, y + side - Pixels(4)}, s_Colors.Edge);
		x += around;
		bool& isOn = m_Workspace.Settings().Interface.Snap;
		ImGui::SetCursorScreenPos({x, y});
		if (BarButton("##snap to others", Icon::Magnet, side, side, {.IsOn = isOn, .IsSwitch = true, .HasMore = true},
				isOn ? "Snapping\nCtrl while dragging: off" : "Snapping\nCtrl while dragging: on"))
			isOn = !isOn;
		ImGui::SetCursorScreenPos({x + side, y});
		if (BarButton("##more snap", Icon::Up, more, side, {.IsMore = true}, "What to snap to"))
			open("snap to");
	}
	DrawBarMenus();
}

void InterfacePanel::DrawBarMenus()
{
	const auto row = [&](Tool one)
	{
		const ToolText& text = TextOfTool(one);
		const char* problem = one == Tool::Canvas ? WhyNoCanvas() : nullptr;
		if (!ChoiceRow(text.Name, text.Look, m_Tool == one, problem ? problem : text.Note, 0,
				text.Key == ImGuiKey_None ? nullptr : NameOfKeys(text.Key).c_str()) ||
			problem)
			return;
		ChooseTool(one);
		ImGui::CloseCurrentPopup();
	};
	if (BeginPopupMenuAbove("tool set", m_BarMenuAt))
	{
		const ToolSet& set = ToolSets()[m_OpenSet];
		for (int j = 0; j < set.Count; j++)
			row(set.Tools[size_t(j)]);
		EndPopupMenu();
	}
	if (BeginPopupMenuAbove("more tools", m_BarMenuAt))
	{
		for (int i = 1; i < int(Tool::Count); i++)
			row(Tool(i));
		ImGui::Separator();
		if (MenuItem(PickedOnPaper().empty() ? "New Folder" : "Put into a Folder", Icon::Folder, "Ctrl+G", false,
				!WhyNoCanvas()))
			MakeFolder();
		ImGui::Separator();
		if (bool& isOn = m_Workspace.Settings().Interface.Snap; MenuItem("Snapping", Icon::Magnet, nullptr, isOn))
			isOn = !isOn;
		if (BeginMenu("Snap To", Icon::Grid))
		{
			DrawSnapMenu();
			EndMenu();
		}
		EndPopupMenu();
	}
	if (BeginPopupMenuAbove("snap to", m_BarMenuAt))
	{
		MenuHeading("Snap To");
		DrawSnapMenu();
		EndPopupMenu();
	}
	if (BeginPopupMenuAbove("canvas sizes", m_BarMenuAt))
	{
		DrawNewMenu();
		EndPopupMenu();
	}
}

void InterfacePanel::DrawSnapMenu()
{
	InterfaceSettings& settings = m_Workspace.Settings().Interface;
	ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false); // One often changes several of them.
	const auto turn = [](const char* name, Icon icon, bool& isOn)
	{
		if (MenuItem(name, icon, nullptr, isOn))
			isOn = !isOn;
	};
	turn("Other Items", Icon::Layers, settings.SnapItems);
	turn("Canvas Edges and Middle", Icon::Screen, settings.SnapCanvas);
	turn("Grid", Icon::Grid, settings.SnapGrid);
	ImGui::Separator();
	for (const float step : s_Steps)
		if (MenuItem(std::format("{:.0f} Units", step).c_str(), Icon::None, nullptr, settings.GridStep == step))
		{
			settings.GridStep = step;
			settings.SnapGrid = true; // Whoever chooses one wants it.
		}
	ImGui::PopItemFlag();
}

// A Canvas of some size, or a folder for several of them.
void InterfacePanel::DrawNewMenu()
{
	const char* problem = WhyNoCanvas();
	ImGui::BeginDisabled(problem);
	MenuHeading("New Canvas");
	DrawNewCanvases();
	ImGui::Separator();
	if (MenuItem(PickedOnPaper().empty() ? "New Folder" : "Put into a Folder", Icon::Folder, "Ctrl+G"))
		MakeFolder();
	ImGui::EndDisabled();
	Hint(
		problem ? problem : "Folders keep Canvases together: here and in the list at the left. The game does not care");
}

// --- at the top ---

void InterfacePanel::DrawPills()
{
	const auto now = std::ranges::find(s_Shapes, m_Shape, &ShapeChoice::Shape);
	const std::string shape = !m_Shape                    ? "Screen Shape"
							  : now == std::end(s_Shapes) ? "Other"
														  : now->Name,
					  zoom = std::format("{:.0f} %", m_View.Zoom * 100);
	const PillLook opens{.Opens = true};
	const float gap = Pixels(6), edge = Pixels(8), room = m_Paper.High.x - m_Paper.Low.x - 2 * edge,
				view = PillWidth(Icon::Show, "", opens), sizes = PillWidth(Icon::None, "1000 %", opens),
				shapes = PillWidth(Icon::Screen, shape, {.IsOn = m_Shape.has_value(), .Opens = true});
	if (m_Paper.High.y - m_Paper.Low.y < Pixels(100) || view > room)
		return;
	const bool hasSizes = view + gap + sizes <= room, hasShapes = hasSizes && view + 2 * gap + sizes + shapes <= room;
	const float y = m_Paper.Low.y + edge;
	float x = m_Paper.High.x - edge - view - (hasSizes ? gap + sizes : 0) - (hasShapes ? gap + shapes : 0);
	m_OnTop.push_back({x, y, m_Paper.High.x - edge, y + FieldHeight()});
	const auto menu = [&](const char* id, const char* popup, Icon icon, std::string_view words, bool isOn, float wide,
						  const char* hint, const auto& fill)
	{
		ImGui::SetCursorScreenPos({x + (wide - PillWidth(icon, words, opens)), y});
		x += wide + gap;
		const bool isPressed = Pill(id, icon, words, {.IsOn = isOn, .Opens = true}, hint);
		const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
		if (isPressed)
			ImGui::OpenPopup(popup);
		if (BeginBubbleMenu(popup, low, high))
		{
			fill();
			EndPopupMenu();
		}
	};
	if (hasShapes)
		menu("shape", "shape menu", Icon::Screen, shape, m_Shape.has_value(), shapes,
			"See how the Canvases look on screens of another shape. They stay as they are", [&] { DrawShapeMenu(); });
	if (hasSizes)
		menu("zoom", "zoom menu", Icon::None, zoom, false, sizes, "How large it is shown", [&] { DrawZoomMenu(); });
	menu("page view", "view menu", Icon::Show, "", false, view, "What is seen of the page", [&] { DrawViewMenu(); });
}

void InterfacePanel::DrawShapeMenu()
{
	for (const ShapeChoice& choice : s_Shapes)
		if (ChoiceRow(choice.Name, Icon::Screen, m_Shape == choice.Shape, choice.Note, Pixels(230)))
		{
			m_Shape = choice.Shape;
			m_View.IsFramed = false;
			m_IsOld = true;
			ImGui::CloseCurrentPopup();
		}
}

void InterfacePanel::DrawZoomMenu()
{
	if (MenuItem("Larger", Icon::Plus, "Wheel"))
		ZoomTo(NextZoom(m_View.Zoom, 1), Middle());
	if (MenuItem("Smaller", Icon::Minus, "Wheel"))
		ZoomTo(NextZoom(m_View.Zoom, -1), Middle());
	ImGui::Separator();
	for (const float zoom : {0.25f, 0.5f, 1.0f, 2.0f})
		if (MenuItem(std::format("{:.0f} %", zoom * 100).c_str(), Icon::None, nullptr, m_View.Zoom == zoom))
			ZoomTo(zoom, Middle());
	ImGui::Separator();
	if (MenuItem("Frame All", Icon::FrameAll, "Home"))
		Frame(true);
	if (MenuItem("Frame Selected", Icon::Target, "F", false, !m_View.Picked.empty()))
		Frame(false);
}

void InterfacePanel::DrawViewMenu()
{
	if (MenuItem("Frame All", Icon::FrameAll, "Home"))
		Frame(true);
	if (MenuItem("Frame Selected", Icon::Target, "F", false, !m_View.Picked.empty()))
		Frame(false);
	if (BeginMenu("Screen Shape", Icon::Screen)) // On a narrow page it is nowhere else.
	{
		DrawShapeMenu();
		EndMenu();
	}
	ImGui::Separator();
	MenuHeading("Canvas Display");
	bool& hasMinimap = m_Workspace.Settings().Canvas.Minimap; // The same on all such pages.
	if (MenuItem("Minimap", Icon::Map, nullptr, hasMinimap))
		hasMinimap = !hasMinimap;
}

} // namespace Engine::Editor::Ui
