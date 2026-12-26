// What floats over the paper of the Interface page: at the bottom the tools and the switches, at the top how large it
// is shown and in which shape.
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
constexpr float s_Button = 32, s_More = 16, s_Around = 5, s_Split = 13, s_Switch = 28, s_Edge = 10;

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
	bool IsSwitch = false; // Quieter: it is on most of the time.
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
	const ImU32 body = look.IsOn && look.IsSwitch ? isHovered ? s_Colors.ButtonHot : s_Colors.Button
					   : look.IsOn                ? isHovered ? s_Colors.AccentHot : s_Colors.Accent
					   : isHovered                ? s_Colors.ButtonHot
												  : 0;
	const ImDrawFlags corners = look.HasMore  ? ImDrawFlags_RoundLeft
								: look.IsMore ? ImDrawFlags_RoundRight
											  : ImDrawFlags_RoundAll;
	ImDrawList* list = ImGui::GetWindowDrawList();
	if (body)
		list->AddRectFilled(low, high, body, Pixels(6), corners);
	const float side = Pixels(look.IsMore ? 9.0f : look.IsSwitch ? 16.0f : 18.0f);
	const ImU32 ink = !look.IsEnabled          ? Fade(s_Colors.Text, 0.35f)
					  : look.IsOn || isHovered ? IM_COL32_WHITE
					  : look.IsSwitch          ? s_Colors.Faint
					  : look.IsMore            ? s_Colors.Dim
											   : s_Colors.Text;
	DrawIcon(list, icon, {std::floor(low.x + (width - side) / 2), std::floor(low.y + (height - side) / 2)}, side, ink);
	Hint(hint, keys);
	return isPressed;
}

} // namespace

std::span<const InterfacePanel::ToolSet> InterfacePanel::ToolSets()
{
	static constexpr ToolSet sets[] = {{{Tool::Select}, 1}, {{Tool::Canvas}, 1},
		{{Tool::Panel, Tool::Picture, Tool::Bar, Tool::Box}, 4}, {{Tool::Row, Tool::Column}, 2}, {{Tool::Text}, 1},
		{{Tool::Button}, 1}};
	return sets;
}

// How much of the bar there is room for.
InterfacePanel::BarParts InterfacePanel::PartsOfBar() const
{
	const float room = m_Paper.High.x - m_Paper.Low.x - 2 * Pixels(s_Edge);
	BarParts parts{.Tools = 2 * Pixels(s_Around), .Switches = 4 * Pixels(s_Switch) + Pixels(s_Split) + Pixels(4)};
	for (const ToolSet& set : ToolSets())
		parts.Tools += Pixels(s_Button) + (set.Count > 1 || set.Tools[0] == Tool::Canvas ? Pixels(s_More) : 0);
	if (parts.Tools + parts.Switches > room) // Those are in the menu View as well.
		parts.Switches = 0;
	if (parts.Tools > room)
	{
		parts.IsShort = true;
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
	const ImVec2 size(parts.Tools + parts.Switches, side + 2 * around),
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
			m_Tool = m_Tool == one ? Tool::Select : one;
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
	if (parts.Switches > 0)
		DrawSwitches(low.x + parts.Tools, low.y + around);
	DrawBarMenus();
}

void InterfacePanel::DrawSwitches(float x, float y)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float side = Pixels(s_Button), each = Pixels(s_Switch);
	list->AddRectFilled({x, y + Pixels(4)}, {x + 1, y + side - Pixels(4)}, s_Colors.Edge);
	x += Pixels(s_Split) - Pixels(5);
	list->AddRectFilled({x, y}, {x + 4 * each + Pixels(4), y + side}, s_Colors.Well, Pixels(7));
	x += Pixels(2);
	InterfaceSettings& settings = m_Workspace.Settings().Interface;
	const auto turn = [&](const char* id, Icon icon, bool isOn, std::string_view hint, bool isPossible = true)
	{
		ImGui::SetCursorScreenPos({x, y + Pixels(2)});
		x += each;
		return BarButton(id, icon, each, side - Pixels(4),
			{.IsOn = isOn && isPossible, .IsEnabled = isPossible, .IsSwitch = true}, hint);
	};
	if (turn("##snap to others", Icon::Magnet, settings.Snap,
			settings.Snap
				? "Items stop where they are in line with others\nHold Ctrl while dragging to move them freely"
				: "Items move freely\nHold Ctrl while dragging to stop in line with others"))
		settings.Snap = !settings.Snap;
	const bool isGame = settings.Ground == PaperGround::Game;
	if (turn("##game behind", Icon::Camera, isGame, "Show what the game's camera sees behind it"))
		settings.Ground = isGame ? PaperGround::Dark : PaperGround::Game;
	const char* narrow = "\nThis page is too narrow for it";
	if (turn("##outline", Icon::Outliner, settings.Outline,
			std::format("Everything on the screen as a list, at the left{}", m_HasRoomForOutline ? "" : narrow),
			m_HasRoomForOutline))
		settings.Outline = !settings.Outline;
	if (turn("##numbers", Icon::Drawer, settings.Side,
			std::format(
				"The numbers and the looks of what is selected, at the right{}", m_HasRoomForSide ? "" : narrow),
			m_HasRoomForSide))
		settings.Side = !settings.Side;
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
		m_Tool = one;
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
		EndPopupMenu();
	}
	if (BeginPopupMenuAbove("canvas sizes", m_BarMenuAt))
	{
		DrawNewMenu();
		EndPopupMenu();
	}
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
	menu("page view", "view menu", Icon::Show, "", false, view,
		"What is seen of the page, and what is behind the Canvases", [&] { DrawViewMenu(); });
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
	Preferences& settings = m_Workspace.Settings();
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
	MenuHeading("Behind the Canvases");
	const auto ground = [&](const char* name, Icon icon, PaperGround which)
	{
		if (MenuItem(name, icon, nullptr, settings.Interface.Ground == which))
			settings.Interface.Ground = which;
	};
	ground("The Game", Icon::Camera, PaperGround::Game);
	ground("Dark", Icon::Moon, PaperGround::Dark);
	ground("Light", Icon::Sun, PaperGround::Light);
	ImGui::Separator();
	const auto turn = [](const char* name, Icon icon, bool& isOn, bool isPossible = true)
	{
		if (MenuItem(name, icon, nullptr, isOn && isPossible, isPossible))
			isOn = !isOn;
		if (!isPossible)
			Hint("This page is too narrow for it");
	};
	turn("Snap to Others", Icon::Magnet, settings.Interface.Snap);
	turn("Outliner", Icon::Outliner, settings.Interface.Outline, m_HasRoomForOutline);
	turn("Numbers and Looks", Icon::Drawer, settings.Interface.Side, m_HasRoomForSide);
	turn("Grid", Icon::Grid, settings.Canvas.Grid); // These two are the same on all such pages.
	turn("Minimap", Icon::Map, settings.Canvas.Minimap);
}

} // namespace Engine::Editor::Ui
