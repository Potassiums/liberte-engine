// The buttons that lie on the viewport's picture, and what they open.
#include "Editor/Window/ViewportPanel.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Core/File.h"
#include "Engine/Sky/Heavens.h"
#include "Engine/World/World.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float Pi = std::numbers::pi_v<float>;
constexpr float Edge = 8, BarTop = 43, ToolSide = 32, ToolRow = 28, CompassRadius = 32; // Points.

// The menu of the pill that was drawn last.
bool BeginPillMenu(const char* id, bool isPressed)
{
	const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
	if (isPressed)
		ImGui::OpenPopup(id);
	return BeginBubbleMenu(id, low, high);
}

struct Choice
{
	const char* Name;
	Icon Look;
	const char* Note;
};
// In the order of the enumerations. The cursor in the scene does not exist yet, so its choices are left out.
constexpr Choice s_Axes[] = {
	{"Global", Icon::Globe, "The scene's axes"},
	{"Local", Icon::OwnAxes, "The own axes of what was selected last"},
	{"Parent", Icon::Parent, "The axes of what it belongs to"},
	{"Gimbal", Icon::Gimbal, "The axes its three angles go round: Y, then X, then Z"},
	{"View", Icon::Camera, "Across, up and into the picture"},
};
constexpr Choice s_Pivots[] = {
	{"Median Point", Icon::PivotMedian, "Round the middle of the points they stand at"},
	{"Bounding Box Centre", Icon::Target, "Round the middle of the box that holds them all"},
	{"Active Element", Icon::PivotMain, "Round what was selected last"},
	{"Individual Origins", Icon::PivotEach, "Each round the point it stands at"},
};

const char* NameOfBearing(float degrees)
{
	constexpr const char* names[] = {
		"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
	return names[int(std::floor(degrees / 45 + 0.5f)) & 7];
}

} // namespace

ImVec2 ViewportPanel::SizeOfTools() const
{
	const float width = m_High.x - m_Low.x, height = m_High.y - m_Low.y, side = Pixels(ToolSide);
	if (height >= Pixels(BarTop + 4 * ToolSide + 40))
		return {side, 4 * side};
	if (height >= Pixels(BarTop + ToolRow + 42) && width >= 4 * side + Pixels(16)) // Too low for a column.
		return {4 * side, Pixels(ToolRow)};
	return {0, 0};
}

void ViewportPanel::DrawBars(Workspace& workspace)
{
	const float edge = Pixels(Edge), gap = Pixels(6);
	m_BarsEnd = Pixels(BarTop);
	ImGui::SetCursorScreenPos({m_Low.x + edge, m_Low.y + edge});
	DrawViewMenu(workspace);
	ImGui::SameLine(0, gap);
	{
		constexpr Choice modes[] = {{"Lit", Icon::Lit, "The finished picture"},
			{"Ambient Occlusion", Icon::Sphere, "Only how much of the sky each place sees"},
			{"Normals", Icon::Upright, "Only which way surfaces face"}};
		const Choice& now = modes[static_cast<size_t>(m_Show)];
		const bool isPressed =
			Pill("view mode", Icon::Lit, now.Name, {.IsOn = m_Show != RenderShow::Picture, .Opens = true},
				"What is drawn: the finished picture, or one part of it");
		if (BeginPillMenu("view mode menu", isPressed))
		{
			for (int i = 0; i < 3; i++)
				if (ChoiceRow(modes[i].Name, modes[i].Look, static_cast<int>(m_Show) == i, modes[i].Note, Pixels(230),
						std::format("Alt+{}", i + 1).c_str()))
				{
					m_Show = static_cast<RenderShow>(i);
					ImGui::CloseCurrentPopup();
				}
			EndPopupMenu();
		}
		if (!workspace.HasGameInput && !ImGui::GetIO().WantTextInput)
			for (int i = 0; i < 3; i++)
				if (ImGui::IsKeyChordPressed(ImGuiMod_Alt | static_cast<ImGuiKey>(ImGuiKey_1 + i)))
					m_Show = static_cast<RenderShow>(i);
	}
	ImGui::SameLine(0, gap);
	DrawOverlaysMenu(workspace);
	const float left = ImGui::GetItemRectMax().x + gap;
	m_LeftBar = {edge, edge, left - gap - m_Low.x, edge + FieldHeight()};
	const float right = DrawFrameTime(workspace, m_High.x - edge);
	DrawGizmoBar(workspace, left, right);
	DrawWayBack(workspace);
}

// While a prefab is open: to the scene that was open before, in the middle below the others.
void ViewportPanel::DrawWayBack(Workspace& workspace)
{
	m_BackBar = {};
	if (!workspace.IsEditing() || !workspace.Edited.OpenPrefab())
		return;
	const std::string scene = workspace.Known() ? workspace.Known()->LastScene : "";
	if (scene.empty())
		return;
	const std::string words = std::format("Back to {}", PathToUtf8(PathFromUtf8(scene).stem()));
	const float width = PillWidth(Icon::Back, words);
	if (width > m_High.x - m_Low.x - 2 * Pixels(Edge) || m_BarsEnd + FieldHeight() > m_High.y - m_Low.y)
		return;
	ImGui::SetCursorScreenPos({std::floor((m_Low.x + m_High.x - width) / 2), m_Low.y + m_BarsEnd});
	if (Pill("back to scene", Icon::Back, words, {},
			std::format("A prefab is open. What is changed in it is changed in all of its copies\nBack to {}", scene)))
		workspace.SceneToOpen = scene;
	const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
	ImGui::GetWindowDrawList()->AddRect(low, high, s_Colors.Prefab, (high.y - low.y) / 2, 1.0f);
	m_BackBar = {low.x - m_Low.x, low.y - m_Low.y, high.x - m_Low.x, high.y - m_Low.y};
}

void ViewportPanel::DrawViewMenu(Workspace& workspace)
{
	ViewCamera& view = workspace.Edited.View();
	const bool isPressed = Pill("view", view.IsOrthographic ? Icon::Orthographic : Icon::Perspective, "View",
		{.IsOn = view.IsOrthographic, .Opens = true}, "How the scene is looked at, and from where");
	const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
	if (BeginPillMenu("view menu", isPressed))
	{
		const ActionTable& actions = workspace.Actions;
		actions.MenuItem(ActionId::Orthographic);
		ImGui::Separator();
		actions.MenuItem(ActionId::FrameSelected);
		actions.MenuItem(ActionId::FrameAll);
		const World& world = workspace.Edited.Shown();
		std::vector<Entity> cameras;
		for (const World::OutlineEntry& entry : world.Outline())
			if (world.Has<Camera>(entry.At))
				cameras.push_back(entry.At);
		if (BeginMenu("Cameras", Icon::Camera, !cameras.empty()))
		{
			for (const Entity camera : cameras)
				if (MenuItem(
						std::format("{}##{}", world.NameOf(camera), world.IdOf(camera).ToText()).c_str(), Icon::Camera))
					LookThrough(workspace, camera);
			EndMenu();
		}
		ImGui::Separator();
		ImGui::BeginDisabled(view.IsOrthographic); // It has none.
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("Field of View");
		ImGui::SameLine();
		double degrees = view.FieldOfView;
		if (NumberField(
				"##field of view", degrees, {.Low = 15, .High = 120, .Step = 0.5, .Unit = "\xC2\xB0"}, Pixels(90)))
			view.FieldOfView = static_cast<float>(degrees);
		ImGui::EndDisabled();
		EndPopupMenu();
	}
	ImGui::SetCursorScreenPos(low); // The next pill stands beside this one, whatever its menu did.
	ImGui::Dummy({high.x - low.x, high.y - low.y});
}

void ViewportPanel::DrawOverlaysMenu(Workspace& workspace)
{
	ViewportOverlays& shown = workspace.Settings().Overlays;
	const bool isPressed = Pill("overlays", Icon::None, "Overlays", {.Opens = true}, "What is drawn over the scene");
	const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
	if (BeginPillMenu("overlays menu", isPressed))
	{
		ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false); // Several at a time.
		MenuHeading("In the Scene");
		const auto item = [](const char* name, Icon icon, bool& isOn, const char* note)
		{
			if (MenuItem(name, icon, nullptr, isOn))
				isOn = !isOn;
			Hint(note);
		};
		workspace.Actions.MenuItem(ActionId::Handles);
		item("Grid", Icon::Grid, shown.Grid, "On the ground, where Y is 0");
		item("Colliders", Icon::Region, shown.Colliders,
			"Green for what is solid, yellow for triggers, blue for joints");
		ImGui::Separator();
		MenuHeading("In the Viewport");
		item("Navigation Gizmo", Icon::Perspective, shown.NavigationGizmo, "The six sides to look from");
		item("Compass", Icon::Compass, shown.Compass, "Where north is, and the sun");
		item("Camera Preview", Icon::Camera, shown.CameraPreview, "What the selected camera sees");
		item("Frame Time", Icon::Clock, shown.FrameTime, "How long the picture takes");
		ImGui::PopItemFlag();
		EndPopupMenu();
	}
	ImGui::SetCursorScreenPos(low);
	ImGui::Dummy({high.x - low.x, high.y - low.y});
}

float ViewportPanel::DrawFrameTime(Workspace& workspace, float right)
{
	m_RightBar = {};
	if (!workspace.Settings().Overlays.FrameTime || m_High.x - m_Low.x < Pixels(520))
		return right;
	const ViewportPicture::Cost& cost = m_Picture.LastCost();
	const float now = std::max(cost.Processor, cost.Card);
	m_ShownTime += (now - m_ShownTime) * std::min(1.0f, ImGui::GetIO().DeltaTime * 4);
	if (std::abs(m_ShownTime - now) > now)
		m_ShownTime = now;
	const ImVec2 low(right - Pixels(74), m_Low.y + Pixels(Edge)), high(right, low.y + FieldHeight());
	ImDrawList* list = ImGui::GetWindowDrawList();
	ImGui::SetCursorScreenPos(low);
	ImGui::InvisibleButton("frame time", {high.x - low.x, high.y - low.y});
	list->AddRectFilled(low, high, s_Colors.Glass, Pixels(12));
	TextIn(
		list, low, high, std::format("{:.1f} ms", m_ShownTime), now > 16.7f ? s_Colors.Warning : s_Colors.Bright, 0.5f);
	Hint(std::format(
		"How long the picture takes\nProcessor {:.2f} ms, graphics card {:.2f} ms\n{} draw calls, {:.2f} million "
		"triangles\n{} x {} pixels",
		cost.Processor, cost.Card, cost.Statistics.DrawCalls, double(cost.Statistics.Triangles) / 1e6,
		int(m_Seen.Size.x), int(m_Seen.Size.y)));
	m_RightBar = {low.x - m_Low.x, low.y - m_Low.y, high.x - m_Low.x, high.y - m_Low.y};
	return low.x - Pixels(6);
}

// In the middle: which way the handles point, what is turned around, and in what steps. What does not fit loses its
// words, then goes below the others.
void ViewportPanel::DrawGizmoBar(Workspace& workspace, float left, float right)
{
	Preferences& settings = workspace.Settings();
	const Choice& axes = s_Axes[std::min(static_cast<size_t>(settings.Axes), std::size(s_Axes) - 1)];
	const Choice& pivot = s_Pivots[std::min(static_cast<size_t>(settings.Pivot), std::size(s_Pivots) - 1)];
	const bool isSnapping = workspace.Actions.IsOn(ActionId::Snap);
	const PillLook opens{.Opens = true}, first{.IsOn = isSnapping, .Corners = ImDrawFlags_RoundLeft},
		second{.Opens = true, .Corners = ImDrawFlags_RoundRight};
	const float gap = Pixels(6);
	const float others = gap + PillWidth(pivot.Look, "", opens) + gap + PillWidth(Icon::Magnet, "", first) +
						 PillWidth(Icon::Ruler, "", second);
	std::string words = axes.Name;
	float width = PillWidth(axes.Look, words, opens) + others, y = m_Low.y + Pixels(Edge);
	if (width > right - left)
	{
		words.clear();
		width = PillWidth(axes.Look, "", opens) + others;
	}
	if (width > right - left)
	{
		y = m_Low.y + Pixels(BarTop + 2);
		left = m_Low.x + Pixels(16) + SizeOfTools().x;
		right = m_High.x - Pixels(Edge);
	}
	m_GizmoBar = {};
	if (width > right - left)
		return;
	const float from = std::floor(std::clamp((m_Low.x + m_High.x - width) / 2, left, right - width));
	m_MiddleOfBar = from + width / 2;
	m_BarsEnd = y - m_Low.y + Pixels(BarTop - Edge);
	if (!workspace.IsEditing())
		return; // The play controls stay over its place.
	m_GizmoBar = {from - m_Low.x, y - m_Low.y, from - m_Low.x + width, y - m_Low.y + FieldHeight()};

	const auto choose = [&](const char* title, std::span<const Choice> choices, auto& value, float wide)
	{
		MenuHeading(title);
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Pixels(8), Pixels(2)));
		for (size_t i = 0; i < choices.size(); i++)
			if (ChoiceRow(choices[i].Name, choices[i].Look, static_cast<size_t>(value) == i, choices[i].Note, wide))
			{
				value = static_cast<std::decay_t<decltype(value)>>(i);
				ImGui::CloseCurrentPopup();
			}
		ImGui::PopStyleVar();
		EndPopupMenu();
	};
	float x = from;
	const auto next = [&](float space) // The menus move where Dear ImGui would go on.
	{ x = ImGui::GetItemRectMax().x + space; };
	ImGui::SetCursorScreenPos({x, y});
	bool isPressed =
		Pill("gizmo axes", axes.Look, words, opens, std::format("Which way the handles point: {}", axes.Name),
			workspace.Actions.KeysOf(ActionId::SwitchAxes).c_str());
	next(gap);
	if (BeginPillMenu("gizmo axes menu", isPressed))
		choose("Transform Orientations", s_Axes, settings.Axes, Pixels(200));
	ImGui::SetCursorScreenPos({x, y});
	isPressed =
		Pill("gizmo pivot", pivot.Look, "", opens, std::format("What is turned and scaled around: {}", pivot.Name));
	next(gap);
	if (BeginPillMenu("gizmo pivot menu", isPressed))
		choose("Transform Pivot Point", s_Pivots, settings.Pivot, Pixels(200));
	ImGui::SetCursorScreenPos({x, y});
	if (Pill("snapping", Icon::Magnet, "", first,
			isSnapping ? "Snapping is on\nHold Ctrl while dragging to move freely"
					   : "Snapping is off\nHold Ctrl while dragging to snap"))
		workspace.Actions.Run(ActionId::Snap);
	next(0);
	ImGui::SetCursorScreenPos({x, y});
	isPressed = Pill("snap steps", Icon::Ruler, "", second, "The steps");
	if (BeginPillMenu("snap menu", isPressed))
	{
		DrawSnapMenu(workspace);
		EndPopupMenu();
	}
}

void ViewportPanel::DrawSnapMenu(Workspace& workspace)
{
	GizmoSnapping& snapping = workspace.Settings().Snapping;
	const float width = Pixels(250);
	ImDrawList* list = ImGui::GetWindowDrawList();
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Pixels(8), Pixels(5)));
	const auto steps = [&](const char* name, Icon icon, float& step, std::span<const float> usual, double least,
						   double most, const char* unit)
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		const float arrow = Pixels(22), field = Pixels(110);
		ImGui::PushID(name);
		DrawIcon(list, icon, {at.x, at.y + std::floor((FieldHeight() - Pixels(16)) / 2)}, Pixels(16), s_Colors.Dim);
		TextIn(
			list, {at.x + Pixels(24), at.y}, {at.x + width - field - arrow, at.y + FieldHeight()}, name, s_Colors.Text);
		ImGui::SetCursorScreenPos({at.x + width - field - arrow, at.y});
		double value = step;
		if (NumberField(
				std::format("##{} step", name).c_str(), value, {.Low = least, .High = most, .Unit = unit}, field))
			step = static_cast<float>(value);
		Hint("Shift while dragging makes the steps finer");
		ImGui::SetCursorScreenPos({at.x + width - arrow, at.y});
		if (Button(
				std::format("##{} steps", name).c_str(), Icon::Down, {.Width = arrow, .IconSize = 11}, "Usual steps"))
			ImGui::OpenPopup("usual");
		if (BeginPopupMenu("usual", {at.x + width - field - arrow, at.y + FieldHeight() + Pixels(2)}))
		{
			for (const float each : usual)
				if (MenuItem(std::format("{:g}{}", each, unit).c_str(), Icon::None, nullptr, each == step))
					step = each;
			EndPopupMenu();
		}
		ImGui::PopID();
		ImGui::SetCursorScreenPos(at);
		ImGui::Dummy({width, FieldHeight()});
	};
	static constexpr float s_Moves[] = {0.05f, 0.1f, 0.25f, 0.5f, 1, 2, 5, 10},
						   s_Turns[] = {1, 5, 10, 15, 22.5f, 30, 45, 90},
						   s_Sizes[] = {0.01f, 0.05f, 0.1f, 0.25f, 0.5f, 1};
	MenuHeading("Increments");
	steps("Move", Icon::Grid, snapping.MoveStep, s_Moves, 0.001, 100, " m");
	steps("Rotate", Icon::Angle, snapping.RotateStep, s_Turns, 0.1, 180, "\xC2\xB0");
	steps("Scale", Icon::ScaleStep, snapping.ScaleStep, s_Sizes, 0.001, 10, "");
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		CheckBox("##absolute", snapping.CountsFromZero);
		const float side = ImGui::GetItemRectSize().x;
		ImGui::SetCursorScreenPos({at.x + side + Pixels(8), at.y});
		if (ImGui::InvisibleButton("Absolute Increment Snap", {width - side - Pixels(8), FieldHeight()}))
			snapping.CountsFromZero = !snapping.CountsFromZero;
		TextIn(list, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), "Absolute Increment Snap",
			ImGui::IsItemHovered() ? s_Colors.Bright : s_Colors.Text);
		Hint("Steps are counted from the scene's zero, not from where the item stood");
	}
	ImGui::Separator();
	MenuHeading("Affect");
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float third = std::floor(width / 3);
	list->AddRectFilled(at, {at.x + 3 * third, at.y + FieldHeight()}, s_Colors.Well, Pixels(3));
	const std::tuple<const char*, Icon, bool*> tools[] = {{"Move", Icon::Move, &snapping.MovesInSteps},
		{"Rotate", Icon::Rotate, &snapping.RotatesInSteps}, {"Scale", Icon::Scale, &snapping.ScalesInSteps}};
	for (int i = 0; i < 3; i++)
	{
		const auto& [name, icon, isOn] = tools[i];
		ImGui::SetCursorScreenPos({at.x + float(i) * third, at.y});
		if (Button(std::format("{}##affect", name).c_str(), icon, {.IsOn = *isOn, .Width = third},
				std::format("Whether this goes in steps: {}", name)))
			*isOn = !*isOn;
	}
	ImGui::PopStyleVar();
}

// The four tools, one body.
void ViewportPanel::DrawTools(Workspace& workspace)
{
	const ImVec2 size = SizeOfTools();
	if (size.x == 0)
		return;
	constexpr ActionId ids[] = {ActionId::SelectTool, ActionId::MoveTool, ActionId::RotateTool, ActionId::ScaleTool};
	const bool isColumn = size.y > size.x;
	const float side = Pixels(ToolSide), glyph = Pixels(17), left = m_Low.x + Pixels(Edge),
				top = m_Low.y + Pixels(BarTop);
	ImDrawList* list = ImGui::GetWindowDrawList();
	for (int i = 0; i < 4; i++)
	{
		const ImVec2 low(isColumn ? left : left + float(i) * side, isColumn ? top + float(i) * side : top);
		const ImVec2 high(low.x + side, low.y + (isColumn ? side : size.y));
		const ImDrawFlags corners = i == 0   ? isColumn ? ImDrawFlags_RoundTop : ImDrawFlags_RoundLeft
									: i == 3 ? isColumn ? ImDrawFlags_RoundBottom : ImDrawFlags_RoundRight
											 : ImDrawFlags_RoundNone;
		const Action& action = workspace.Actions[ids[i]];
		ImGui::SetCursorScreenPos(low);
		if (ImGui::InvisibleButton(action.Name, {high.x - low.x, high.y - low.y}))
			workspace.Actions.Run(ids[i]);
		const bool isHovered = ImGui::IsItemHovered(), isOn = workspace.Actions.IsOn(ids[i]);
		list->AddRectFilled(low, high,
			isOn        ? Fade(s_Colors.Selected, 0.92f)
			: isHovered ? s_Colors.GlassHot
						: s_Colors.Glass,
			Pixels(14), corners);
		list->AddRect(low, high, IM_COL32(255, 255, 255, isHovered ? 60 : 24), Pixels(14), 1.0f, corners);
		DrawIcon(list, action.Look,
			{std::floor((low.x + high.x - glyph) / 2), std::floor((low.y + high.y - glyph) / 2)}, glyph,
			s_Colors.Bright);
		Hint(std::format("{}\n{}", action.Name, action.Note), workspace.Actions.KeysOf(ids[i]).c_str());
	}
}

// Which way one looks, where north is and where the sun stands.
void ViewportPanel::DrawCompass(Workspace& workspace)
{
	const World& world = workspace.Edited.Shown();
	const Atmosphere* air = nullptr;
	for (const World::OutlineEntry& entry : world.Outline())
		if (air = world.TryGet<Atmosphere>(entry.At); air)
			break;
	const float radius = Pixels(CompassRadius);
	const ImVec2 middle(m_Low.x + m_CompassAt->x, m_Low.y + m_CompassAt->y);
	ImDrawList* list = ImGui::GetWindowDrawList();
	// Straight down there is no way ahead, but there is one up the picture.
	const vec3 ahead = m_Seen.Eye.Rotation * vec3(0, 0, -1), up = m_Seen.Eye.Rotation * vec3(0, 1, 0);
	const vec3 way = std::hypot(ahead.x, ahead.z) > 0.05f ? ahead : up * (ahead.y > 0 ? -1.0f : 1.0f);
	const auto bearingOf = [](vec3 direction) { return std::atan2(direction.x, -direction.z); }; // From -Z by +X.
	const float heading = bearingOf(way), north = bearingOf(DirectionInSky(0, 0, air ? air->North : 0));
	const auto place = [&](float bearing, float distance)
	{
		return ImVec2(
			middle.x + distance * std::sin(bearing - heading), middle.y - distance * std::cos(bearing - heading));
	};
	list->AddCircleFilled(middle, radius, s_Colors.Glass);
	list->AddCircle(middle, radius, IM_COL32(255, 255, 255, 40), 0, 1.0f);
	for (int i = 0; i < 16; i++)
		if (i % 4 != 0)
		{
			const float bearing = north + float(i) * Pi / 8;
			list->AddLine(place(bearing, radius - Pixels(i % 2 ? 3.0f : 5.0f)), place(bearing, radius - 1),
				IM_COL32(255, 255, 255, i % 2 ? 50 : 90), 1.0f);
		}
	PushFace(Face::Strong, 12.5f);
	constexpr const char* letters[] = {"N", "E", "S", "W"};
	for (int i = 0; i < 4; i++)
	{
		const ImVec2 at = place(north + float(i) * Pi / 2, radius - Pixels(8)), size = ImGui::CalcTextSize(letters[i]);
		list->AddText({std::floor(at.x - size.x / 2 + 0.5f), std::floor(at.y - size.y / 2 + 0.5f)},
			i == 0 ? s_Colors.Bright : IM_COL32(210, 214, 219, 200), letters[i]);
	}
	PopFace();
	// A wedge, ahead.
	list->PathLineTo(middle);
	list->PathArcTo(middle, radius * 0.5f, -Pi / 2 - 0.5f, -Pi / 2 + 0.5f, 8);
	list->PathFillConvex(IM_COL32(255, 255, 255, 46));
	list->AddCircleFilled(middle, Pixels(1.5f), s_Colors.Bright);
	const char* note = "";
	if (air)
	{
		const Heavens heavens = HeavensOf(*air);
		const ImVec2 at = place(bearingOf(heavens.ToSun), radius);
		list->AddCircleFilled(
			at, Pixels(4), heavens.SunHeight > 0 ? IM_COL32(255, 206, 92, 255) : IM_COL32(120, 104, 84, 255));
		list->AddCircle(at, Pixels(4), IM_COL32(0, 0, 0, 140), 0, 1.0f);
		note =
			heavens.SunHeight > 0 ? "\nThe yellow mark is the sun" : "\nThe brown mark is the sun, below the horizon";
	}
	ImGui::SetCursorScreenPos({middle.x - radius, middle.y - radius});
	ImGui::InvisibleButton("compass", {2 * radius, 2 * radius});
	float degrees = glm::degrees(heading - north);
	degrees -= 360 * std::floor(degrees / 360);
	Hint(std::format("Looking {} ({:.0f}\xC2\xB0 from north){}", NameOfBearing(degrees), degrees, note));
}

// Of the camera that was selected last. Not while the game's own camera is looked through, nor beside a tool, whose
// buttons need the place.
void ViewportPanel::FindCameraPreview(Workspace& workspace)
{
	m_PreviewedCamera = Entity::None;
	m_CameraPreview = {};
	const std::optional<vec2> pull = std::exchange(m_PreviewPull, std::nullopt); // It ends with the preview.
	const ImVec2 room(m_High.x - m_Low.x, m_High.y - m_Low.y);
	if (!workspace.Settings().Overlays.CameraPreview || SeesGame(workspace) ||
		workspace.ModelTools().InUse() != ToolId::None || room.x < Pixels(480) || room.y < Pixels(300))
		return;
	const World& world = workspace.Edited.Shown();
	for (const EntityId id : workspace.Selected())
		if (const Entity entity = world.Find(id); entity != Entity::None && world.Has<Camera>(entity))
			m_PreviewedCamera = entity;
	if (m_PreviewedCamera == Entity::None)
		return;
	// The tools and the speed keep their room above it.
	const float above = Pixels(BarTop + 8) + SizeOfTools().y + Pixels(26) + 2 * Pixels(Edge);
	constexpr float widest = ViewportOverlays::WidestCameraPreview;
	const vec2 least(Pixels(140), Pixels(60)), most(widest * room.x, room.y - above);
	float &chosen = workspace.Settings().Overlays.CameraPreviewWidth,
		  &shape = workspace.Settings().Overlays.CameraPreviewShape;
	if (pull && ImGui::IsMouseDown(0))
	{
		m_PreviewPull = pull;
		const ImVec2 way = ImGui::GetMouseDragDelta(0, 0);
		if (ImGui::IsMouseDragging(0, Pixels(2))) // Else it was only a click.
		{
			vec2 size = m_SizeBefore + *pull * vec2(way.x, -way.y);
			if (ImGui::GetIO().KeyShift && pull->x != 0 && pull->y != 0) // It keeps its shape: both count half each.
			{
				const vec2 by = size / m_SizeBefore, low = least / m_SizeBefore, high = most / m_SizeBefore;
				size = m_SizeBefore * std::max({low.x, low.y, std::min({(by.x + by.y) / 2, high.x, high.y})});
			}
			else
				size = glm::max(least, glm::min(size, most));
			chosen = std::min(size.x / room.x, widest);
			shape = std::min(size.x / size.y, ViewportOverlays::LongestCameraPreview);
		}
	}
	// If nobody chose another shape, it has that of most screens. The viewport's says nothing about the game: it is
	// long and low above an open page. Then it takes the same share of a small viewport and of a large one.
	const float wide = workspace.Settings().Overlays.ShapeOfCameras();
	vec2 size(chosen > 0 ? chosen * room.x : std::min(0.28f * room.x, 0.4f * room.y * wide), 0);
	size.y = size.x / wide;
	size *= std::min({std::max(least.x / size.x, 1.0f), most.x / size.x, most.y / size.y});
	size = glm::floor(glm::max(size, glm::min(least, most)) + 0.01f); // A very long one is not left a mere line.
	const float left = Pixels(Edge), bottom = room.y - Pixels(Edge);
	m_CameraPreview = {left, bottom - size.y, left + size.x, bottom};
}

void ViewportPanel::DrawCameraPreview(Workspace& workspace)
{
	Session& session = workspace.Edited;
	const World& world = session.Shown();
	const ImVec2 low(m_Low.x + m_CameraPreview.x, m_Low.y + m_CameraPreview.y),
		high(m_Low.x + m_CameraPreview.z, m_Low.y + m_CameraPreview.w);
	ImDrawList* list = ImGui::GetWindowDrawList();
	const uvec2 pixels(uint32_t(high.x - low.x), uint32_t(high.y - low.y));
	const ImTextureID picture =
		workspace.Frame.HasCard ? m_CameraPicture.Prepare(session, pixels) : ImTextureID_Invalid;
	if (picture != ImTextureID_Invalid)
	{
		// One that keeps to whole pixels does so for the size of the game, not for that of this small picture.
		RenderCamera eye = AlignToPixels(CameraOf(world, m_PreviewedCamera, session.Animations()), uvec2(m_Seen.Size));
		eye.Lens.PixelsPerMetre = 0;
		m_CameraPicture.View = {.Eye = eye, .Seconds = m_Picture.View.Seconds, .Clock = m_Picture.View.Clock};
		m_CameraPicture.Interface = vec2(pixels);
		list->AddImage(ImTextureRef(picture), low, high);
		if (m_CameraPicture.LastCost().Statistics.HasMotion && !m_Picture.LastCost().Statistics.HasMotion)
		{
			m_Clock += static_cast<double>(ImGui::GetIO().DeltaTime); // Else the viewport has moved it already.
			workspace.StayAwake();
		}
	}
	else
		list->AddRectFilled(low, high, s_Colors.Well);
	list->AddRect({low.x - 1, low.y - 1}, {high.x + 1, high.y + 1}, IM_COL32(10, 10, 12, 200), 0, Pixels(2));

	const std::string& name = world.NameOf(m_PreviewedCamera);
	const float pad = Pixels(6), glyph = Pixels(14), height = Pixels(20);
	const ImVec2 from(low.x + pad, low.y + pad);
	const float width = std::min(glyph + 3 * pad + TextWidth(name), high.x - low.x - 2 * pad);
	list->AddRectFilled(from, {from.x + width, from.y + height}, s_Colors.Glass, height / 2);
	DrawIcon(list, Icon::Camera, {from.x + pad, from.y + std::floor((height - glyph) / 2)}, glyph, s_Colors.Bright);
	TextIn(list, {from.x + 1.5f * pad + glyph, from.y}, {from.x + width - pad, from.y + height}, name, s_Colors.Bright);

	// Where its size and shape are dragged; the lower left corner stays. Where two of these meet the first one has it.
	struct Hold
	{
		const char* Name;
		ImVec2 Low, High;
		vec2 Pull;
		ImGuiMouseCursor Cursor;
	};
	const float reach = Pixels(4), corner = Pixels(10);
	const Hold holds[] = {
		{"camera preview corner", {high.x - corner, low.y - reach}, {high.x + reach, low.y + corner}, vec2(1),
			ImGuiMouseCursor_ResizeNESW},
		{"camera preview right edge", {high.x - reach, low.y}, {high.x + reach, high.y}, vec2(1, 0),
			ImGuiMouseCursor_ResizeEW},
		{"camera preview upper edge", {low.x, low.y - reach}, {high.x, low.y + reach}, vec2(0, 1),
			ImGuiMouseCursor_ResizeNS},
	};
	bool isOnEdge = false;
	for (const Hold& hold : holds)
	{
		ImGui::SetCursorScreenPos(hold.Low);
		ImGui::InvisibleButton(hold.Name, {hold.High.x - hold.Low.x, hold.High.y - hold.Low.y});
		if (ImGui::IsItemActivated())
		{
			m_PreviewPull = hold.Pull;
			m_SizeBefore = vec2(pixels);
		}
		if (isOnEdge || (!ImGui::IsItemHovered() && !ImGui::IsItemActive()))
			continue;
		isOnEdge = true;
		ImGui::SetMouseCursor(hold.Cursor);
	}
	ImGui::SetCursorScreenPos(low);
	ImGui::InvisibleButton(
		"camera preview", {high.x - low.x, high.y - low.y}); // A click is not for what lies behind it.
	const bool isOver = isOnEdge || ImGui::IsItemHovered();
	Hint(std::format("What {} sees\nOverlays > Camera Preview turns this off", name));
	if (isOver && ImGui::IsMouseDoubleClicked(0))
	{
		workspace.Settings().Overlays.CameraPreviewWidth = workspace.Settings().Overlays.CameraPreviewShape = 0;
		m_PreviewPull.reset();
	}
	if (isOver)
		list->AddRect(low, high, s_Colors.AxisZ, 0, Pixels(isOnEdge ? 3.0f : 2.0f));
	else
		list->AddRect(low, high, IM_COL32(255, 255, 255, 90), 0, 1.0f);
	if (isOnEdge)
		list->AddTriangleFilled({high.x - corner, low.y}, {high.x, low.y}, {high.x, low.y + corner}, s_Colors.AxisZ);
}

// How fast one flies: a bar at the left, for a moment after it was changed. Each notch of the wheel is as long on it.
void ViewportPanel::DrawSpeed(Workspace& workspace)
{
	constexpr double Stay = 1.2, Going = 0.3;
	const float speed = workspace.Settings().FlightSpeed;
	const float share = std::log(speed / Preferences::SlowestFlight) /
						std::log(Preferences::FastestFlight / Preferences::SlowestFlight);
	const double since = ImGui::GetTime() - workspace.SpeedChangedAt;
	if (since >= Stay + Going)
	{
		m_ShownSpeed = share;
		return;
	}
	workspace.StayAwake();
	m_ShownSpeed += (share - m_ShownSpeed) * (1 - std::exp(-ImGui::GetIO().DeltaTime * 20));
	const float there = static_cast<float>(std::clamp((Stay + Going - since) / Going, 0.0, 1.0));

	PushFace(Face::Strong);
	const std::string text = std::format("{:.{}f} m/s", speed, speed < 99.95f ? 1 : 0);
	const float glyph = Pixels(17), pad = Pixels(9), gap = Pixels(6), height = Pixels(26), thick = Pixels(10);
	// As wide whatever it says.
	const float width = std::ceil(2 * pad + glyph + gap + std::max(TextWidth(text), TextWidth("88.8 m/s")));
	const float top = m_Low.y + Pixels(BarTop + 8) + SizeOfTools().y,
				bottom = m_PreviewedCamera == Entity::None ? m_High.y - Pixels(Edge)
														   : m_Low.y + m_CameraPreview.y - Pixels(Edge);
	const float room = bottom - top - height - Pixels(8);
	if (m_High.x - m_Low.x >= width + Pixels(16) && bottom - top >= height)
	{
		ImDrawList* list = ImGui::GetWindowDrawList();
		const float tall = room < Pixels(40) ? 0 : std::floor(std::min(room, Pixels(340)));
		const float whole = tall > 0 ? tall + Pixels(8) + height : height;
		const float x = m_Low.x + Pixels(Edge), y = std::floor((top + bottom - whole) / 2);
		const ImU32 edge = Fade(IM_COL32(255, 255, 255, 40), there);
		if (tall > 0)
		{
			const float left = std::floor(x + pad + (glyph - thick) / 2), in = Pixels(2), inner = thick - 2 * in;
			const float full =
				inner + (tall - 2 * in - inner) * std::clamp(m_ShownSpeed, 0.0f, 1.0f); // At least round.
			list->AddRectFilled({left, y}, {left + thick, y + tall}, Fade(s_Colors.Glass, there), thick / 2);
			list->AddRectFilled({left + in, y + tall - in - full}, {left + thick - in, y + tall - in},
				Fade(s_Colors.AccentHot, there), inner / 2);
			list->AddRect({left, y}, {left + thick, y + tall}, edge, thick / 2, 1.0f);
		}
		const ImVec2 low(x, y + whole - height), high(x + width, y + whole);
		list->AddRectFilled(low, high, Fade(s_Colors.Glass, there), height / 2);
		list->AddRect(low, high, edge, height / 2, 1.0f);
		DrawIcon(list, Icon::Wind, {low.x + pad, low.y + std::floor((height - glyph) / 2)}, glyph,
			Fade(s_Colors.Bright, there));
		TextIn(list, {low.x + pad + glyph + gap, low.y}, high, text, Fade(s_Colors.Bright, there));
	}
	PopFace();
}

void ViewportPanel::DrawPlaying(Workspace& workspace)
{
	const bool isPaused = workspace.Edited.IsPaused();
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRect(m_Low, m_High, isPaused ? s_Colors.Warning : s_Colors.Good, 0, Pixels(2));
	const char* words = isPaused                                 ? "Paused"
						: workspace.Played == PlayMode::Simulate ? "Simulating. Fly around as you like, Esc stops"
						: workspace.HasGameInput                 ? "Playing. Esc gives the mouse back"
						: SeesGame(workspace) ? "Playing. Click to play, Esc stops"
											  : "Playing, but there is no Camera in the scene. Esc stops";
	const float width = TextWidth(words) + Pixels(24);
	const ImVec2 low(std::floor((m_Low.x + m_High.x - width) / 2), m_High.y - Pixels(38));
	const ImVec2 high(low.x + width, low.y + Pixels(26));
	list->AddRectFilled(low, high, s_Colors.Glass, Pixels(13));
	TextIn(list, low, high, words, s_Colors.Bright, 0.5f);
}

} // namespace Engine::Editor::Ui
