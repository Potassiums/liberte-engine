#include "Editor/Window/Animation/GraphFrame.h"

#include "Editor/Window/Animation/GraphLook.h"
#include "Editor/Window/CanvasLook.h"
#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float HeaderHeight = 36;

} // namespace

GraphFrame::GraphFrame(const Parts& parts, PanelId panel, bool GraphSettings::* side, const char* dropNote)
	: m_Shared(parts.Shared),
	  m_Characters(parts.Characters),
	  m_Desk(parts.Desk),
	  m_Parameters(parts.Shared, parts.Desk, dropNote),
	  m_Panel(panel),
	  m_Side(side),
	  m_View(parts.Characters, parts.Pictures,
		  panel == PanelId::StateMachine ? CharacterPictures::Shot::States : CharacterPictures::Shot::Graph)
{
}

void GraphFrame::Draw(Workspace&)
{
	// What was typed into a field and ended by a click elsewhere arrives a picture later, for the graph it was typed
	// in.
	if (ImGui::GetCurrentContext()->InputTextDeactivatedState.ID == 0)
		m_Desk.Follow();
	else
		m_Desk.Stay();
	if (m_Revision != m_Desk.Revision())
	{
		m_Revision = m_Desk.Revision();
		Restart();
	}
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	UseKeys();
	DrawHeader();
	const ImVec2 at = ImGui::GetCursorScreenPos(), room = ImGui::GetContentRegionAvail();
	if (room.y > Pixels(24) && room.x > Pixels(40))
	{
		const bool hasSide = m_Shared.Settings().Graph.*m_Side && m_Desk.HasGraph() && room.x > Pixels(560);
		const float side = hasSide ? std::floor(std::clamp(room.x * 0.22f, Pixels(286), Pixels(350))) : 0;
		// The side comes before the canvas: what is typed there is for the part that is shown, also when the click that
		// ends the typing goes to another one.
		if (side > 0)
		{
			ImGui::SetCursorScreenPos({at.x + room.x - side, at.y});
			DrawSide({side, room.y});
		}
		const ImVec2 size(room.x - side, room.y);
		ImGui::SetCursorScreenPos(at);
		if (m_Desk.HasGraph() && HasSheet())
			DrawSheet(size);
		else
			DrawNoGraph(size);
	}
	ImGui::PopStyleVar();
	DrawPopups();
}

void GraphFrame::DrawNoGraph(ImVec2 size)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_CanvasGround);
	ImGui::BeginChild("no graph", size);
	ImGui::PopStyleColor();
	if (m_Desk.HasGraph())
		DrawNoSheet();
	else
	{
		const bool hasMotions = m_Desk.HasMotions();
		EmptyNote(Icon::Nodes, "No graph is open",
			hasMotions ? "A graph says how the character's clips are mixed and follow each other"
					   : "Choose one above or in the Content Browser, or make a new one");
		const float width = Pixels(190), gap = Pixels(8), all = hasMotions ? 2 * width + gap : width;
		const ImVec2 at = ImGui::GetWindowPos();
		const float y = std::min(std::floor(size.y / 2) + Pixels(44), size.y - Pixels(36));
		ImGui::SetCursorScreenPos({at.x + std::floor((size.x - all) / 2), at.y + y});
		if (Button("New Graph", Icon::Plus, {.IsEnabled = m_Shared.IsEditing(), .IsFlat = false, .Width = width},
				"An empty one, in the folder Animations. The character of the scene plays it from now on"))
			m_Desk.Create(false);
		if (hasMotions)
		{
			ImGui::SameLine(0, gap);
			if (Button("New from What It Does", Icon::Person,
					{.IsEnabled = m_Shared.IsEditing(), .IsFlat = false, .Width = width},
					"With a state for each motion of its Animator, to go on from there"))
				m_Desk.Create(true);
		}
	}
	ImGui::EndChild();
}

// --- the header ---

void GraphFrame::UseKeys()
{
	const ImGuiIO& io = ImGui::GetIO();
	if (m_Shared.InUse != m_Panel || m_Shared.HasGameInput || io.WantTextInput || !m_Desk.HasGraph() ||
		ImGui::IsAnyItemActive() || ImGui::IsMouseDown(0) ||
		ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		return;
	if (ImGui::IsKeyChordPressed(ImGuiKey_Backspace))
	{
		if (const std::optional<uint32_t> above = Above())
			m_Desk.OpenPart(*above);
	}
	else if (m_Desk.IsInGame()) // Its own time goes on there.
		return;
	else if (ImGui::IsKeyChordPressed(ImGuiKey_Space))
		m_Desk.Run(!m_Desk.IsRunning());
	else if (ImGui::IsKeyChordPressed(ImGuiKey_RightArrow))
		m_Desk.StepOnce();
	else if (ImGui::IsKeyChordPressed(ImGuiMod_Shift | ImGuiKey_LeftArrow))
		m_Desk.Restart();
}

void GraphFrame::DrawHeader()
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x, height = Pixels(HeaderHeight),
				y = at.y + std::floor((height - FieldHeight()) / 2), each = Pixels(28), gap = Pixels(10);
	list->AddRectFilled({at.x, at.y + height - 1}, {at.x + width, at.y + height}, s_Colors.Line);

	// Where there is no room for all of it, it goes in this order. The menu View has the most of it as well.
	const float menus = TextWidth("Add") + TextWidth("View") + Pixels(44), speed = Pixels(62),
				names = std::floor(std::clamp((width - Pixels(560)) * 0.2f, Pixels(64), Pixels(170)));
	bool hasStep = true, hasSizes = true, hasTools = true, hasSpeed = true, hasOuter = true, hasMenus = true;
	const auto played = [&] { return (hasOuter ? 3 : 1) * each + (hasSpeed ? speed : 0); };
	const auto tools = [&] { return (hasTools ? WidthOfTools(hasSizes, hasStep) + each : 0) + each; };
	const auto fits = [&]
	{
		return Pixels(12) + 2 * names + Pixels(4) + (hasMenus ? gap + menus : 0) + gap + played() + gap + tools() <=
			   width;
	};
	for (bool* part : {&hasStep, &hasSizes, &hasSpeed, &hasTools, &hasOuter, &hasMenus})
		if (!fits())
			*part = false;

	float x = at.x + Pixels(6);
	DrawCharacterMenu(m_Characters, {x, y}, names, m_CharacterWords);
	x += names + Pixels(4);
	DrawGraphMenu({x, y}, names);
	x += names + gap;
	ImGui::BeginDisabled(!m_Desk.HasGraph());
	if (hasMenus)
	{
		ImGui::SetCursorScreenPos({x, y});
		ImGui::BeginDisabled(!HasSheet() || !m_Shared.IsEditing());
		if (Button("Add", Icon::None))
			AddFromHeader({x, y + FieldHeight() + Pixels(2)});
		ImGui::EndDisabled();
		x = ImGui::GetItemRectMax().x + Pixels(2);
		ImGui::SetCursorScreenPos({x, y});
		if (Button("View", Icon::None))
			ImGui::OpenPopup("view");
		if (BeginPopupMenu("view", {x, y + FieldHeight() + Pixels(2)}))
		{
			GraphSettings& settings = m_Shared.Settings().Graph;
			DrawViewItems();
			if (MenuItem("Parameters", Icon::Details, nullptr, settings.Parameters))
				settings.Parameters = !settings.Parameters;
			if (MenuItem("Character and Details", Icon::Drawer, nullptr, settings.*m_Side))
				settings.*m_Side = !(settings.*m_Side);
			EndPopupMenu();
		}
		x = at.x + Pixels(6) + 2 * names + Pixels(4) + gap + menus;
	}

	const float right = at.x + width - Pixels(6) - tools();
	DrawPlayback(std::floor(std::max(x + gap, std::min(at.x + (width - played()) / 2, right - gap - played()))), y,
		hasOuter, hasSpeed);

	x = right;
	const auto button = [&](const char* id, Icon icon, const ButtonLook& look, const char* hint)
	{
		ImGui::SetCursorScreenPos({x, y});
		x += each;
		return Button(id, icon, look, hint);
	};
	if (hasTools)
	{
		ImGui::BeginDisabled(!HasSheet());
		DrawTools(x, y, hasSizes, hasStep);
		if (button("##arrange graph", Icon::Arrange, {.IsEnabled = m_Shared.IsEditing(), .Width = each - Pixels(2)},
				"Put all of it in order"))
			ArrangeSheet();
		ImGui::EndDisabled();
	}
	bool& hasSide = m_Shared.Settings().Graph.*m_Side;
	if (button("##graph side", Icon::Drawer, {.IsOn = hasSide, .IsQuiet = true, .Width = each - Pixels(2)},
			"Show the character and what can be set"))
		hasSide = !hasSide;
	ImGui::EndDisabled();
	ImGui::SetCursorScreenPos({at.x, at.y + height});
}

void GraphFrame::DrawPlayback(float x, float y, bool hasOuter, bool hasSpeed)
{
	const float each = Pixels(28);
	const auto button = [&](const char* id, Icon icon, const char* hint, const char* keys, bool isOn = false)
	{
		ImGui::SetCursorScreenPos({x, y});
		x += each;
		return Button(id, icon, {.IsOn = isOn, .Width = each - Pixels(1)}, hint, keys);
	};
	const bool isInGame = m_Desk.IsInGame(), isRunning = m_Desk.IsRunning();
	ImGui::BeginDisabled(isInGame);
	if (hasOuter && button("##restart graph", Icon::ToStart, "From the beginning, with the start values", "Shift+Left"))
		m_Desk.Restart();
	if (button("##run graph", isRunning ? Icon::Pause : Icon::Play,
			isInGame    ? "The game plays it now"
			: isRunning ? "Pause"
						: "Play",
			"Space", isRunning))
		m_Desk.Run(!isRunning);
	if (hasOuter && button("##step graph", Icon::FrameOn, "A sixtieth of a second on", "Right"))
		m_Desk.StepOnce();
	if (hasSpeed)
	{
		ImGui::SetCursorScreenPos({x + Pixels(4), y});
		double speed = double(m_Desk.Speed);
		if (NumberField("##graph speed", speed, {.Low = 0.05, .High = 4, .Step = 0.02, .HasBar = false, .Unit = "x"},
				Pixels(56)))
			m_Desk.Speed = float(speed);
		Hint("How fast it is played here. Right-click: 1");
		if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
			m_Desk.Speed = 1;
	}
	ImGui::EndDisabled();
}

void GraphFrame::DrawGraphMenu(ImVec2 at, float width)
{
	ImGui::SetCursorScreenPos(at);
	const std::string name = m_Desk.HasGraph() ? m_Desk.Name() : "Graph";
	const bool isPressed =
		Button(std::format("{}###graph", name).c_str(), width < Pixels(84) ? Icon::None : Icon::Nodes,
			{.IsFlat = false, .Opens = true, .Width = width}, "Which graph is shown");
	if (!BeginPicker("graphs", isPressed, m_GraphWords, Pixels(260)))
		return;
	const bool canEdit = m_Shared.IsEditing();
	if (m_GraphWords.empty())
	{
		if (MenuItem("New Graph", Icon::Plus, nullptr, false, canEdit))
			m_Desk.Create(false);
		if (m_Desk.HasMotions() && MenuItem("New from What It Does", Icon::Person, nullptr, false, canEdit))
			m_Desk.Create(true);
		if (m_Desk.CanBeGiven() &&
			MenuItem(std::format("Give It to {}", m_Characters.NameOfCharacter()).c_str(), Icon::Right))
			m_Desk.GiveToCharacter();
		if (m_Desk.HasGraph() && MenuItem("Show in the Content Browser", Icon::Browser))
			m_Shared.ShowAsset(m_Desk.Id());
		ImGui::Separator();
	}
	std::vector<std::pair<AssetId, std::string>> all;
	for (const AssetEntry* entry : m_Shared.Edited.Assets().All())
		if (entry->Kind == AnimationGraph::s_AssetKind && HasWords(entry->Name, m_GraphWords))
			all.push_back({entry->Id, entry->Name});
	std::ranges::sort(all, {}, &std::pair<AssetId, std::string>::second);
	for (const auto& [id, title] : all)
		if (ChoiceRow(std::format("{}###graph {}", title, id.ToText()).c_str(), Icon::Nodes, id == m_Desk.Id()))
		{
			m_Desk.Open(id);
			ImGui::CloseCurrentPopup();
		}
	if (all.empty())
		ImGui::TextDisabled(m_GraphWords.empty() ? "There is none yet" : "None is called that");
	EndPopupMenu();
}

// --- on the canvas ---

void GraphFrame::DrawOnSheet(ImVec2 low, ImVec2 high, std::vector<ImVec4>& onTop)
{
	onTop.push_back(DrawPath({low.x + Pixels(8), low.y + Pixels(6)}, high.x - low.x - Pixels(16)));
	if (const std::optional<ImVec4> place = PlaceOfParameters(low, high))
	{
		m_Parameters.Draw({place->x, place->y}, place->z - place->x, high.y - Pixels(8) - place->y,
			m_Shared.Settings().Graph.Parameters);
		onTop.push_back(*place);
	}
	if (const std::optional<ImVec4> problem = DrawProblem(low, high))
		onTop.push_back(*problem);
}

std::optional<ImVec4> GraphFrame::PlaceOfParameters(ImVec2 low, ImVec2 high) const
{
	const float width = std::min(Pixels(214), high.x - low.x - Pixels(16)), most = high.y - low.y - Pixels(46);
	if (width <= Pixels(150) || most <= Pixels(28))
		return {};
	const ImVec2 at(low.x + Pixels(8), low.y + Pixels(38));
	return ImVec4(at.x, at.y, at.x + width, at.y + m_Parameters.Height(most, m_Shared.Settings().Graph.Parameters));
}

std::optional<ImVec4> GraphFrame::DrawProblem(ImVec2 low, ImVec2 high)
{
	const std::vector<GraphProblem>& all = m_Desk.Problems();
	if (all.empty())
		return {};
	const std::string where = m_Desk.NameOfPart(all[0].Id);
	const std::string& message = all[0].Message;
	const bool isNamed = where.empty() || message.find("'" + where + "'") != std::string::npos; // It says so itself.
	const std::string text = (isNamed ? Sentence(message) : where + ": " + message) +
							 (all.size() > 1 ? std::format(" ({} more)", all.size() - 1) : "");
	const float height = Pixels(26), glyph = Pixels(14),
				width = std::min(TextWidth(text) + Pixels(42), high.x - low.x - Pixels(210));
	if (width < Pixels(60) || high.y - low.y < Pixels(130))
		return {};
	const ImVec2 from{low.x + Pixels(10), high.y - height - Pixels(10)}, to{from.x + width, from.y + height};
	ImGui::SetCursorScreenPos(from);
	if (ImGui::InvisibleButton("graph problem", {width, height}))
		m_Desk.ShowPart(all[0].Id);
	NameItem(ImGui::GetItemID(), "graph problem");
	const bool isHovered = ImGui::IsItemHovered();
	Hint(text + "\nClick: show it");
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRectFilled(from, to, isHovered ? s_Colors.ButtonHot : s_Colors.Popup, Pixels(4));
	list->AddRect(from, to, Fade(s_Colors.Warning, 0.6f), Pixels(4));
	DrawIcon(
		list, Icon::Warning, {from.x + Pixels(9), std::floor((from.y + to.y - glyph) / 2)}, glyph, s_Colors.Warning);
	TextIn(list, {from.x + Pixels(30), from.y}, {to.x - Pixels(8), to.y}, text, s_Colors.Text);
	return ImVec4(from.x, from.y, to.x, to.y);
}

ImVec4 GraphFrame::DrawPath(ImVec2 at, float most)
{
	const std::vector<GraphDesk::PathStep> steps = m_Desk.PathTo(ShownPart());
	const float height = Pixels(26), arrow = Pixels(9), gap = Pixels(3);
	const bool hasMenu = m_Panel == PanelId::StateMachine &&
						 std::ranges::count(m_Desk.Graph.Nodes, GraphNodeKind::StateMachine, &GraphNode::Kind) > 1;
	float width = Pixels(4) + (hasMenu ? Pixels(14) : 0);
	for (size_t i = 0; i < steps.size(); i++)
		width += std::ceil(TextWidth(steps[i].Name) + Pixels(16)) + (i > 0 ? arrow + 2 * gap : 0);
	width = std::min(width, most);
	const ImVec4 place(at.x, at.y, at.x + width, at.y + height);
	ImGui::SetCursorScreenPos(at);
	if (ImGui::BeginChild(
			"path", {width, height}, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
	{
		ImDrawList* list = ImGui::GetWindowDrawList();
		list->AddRectFilled(at, {place.z, place.w}, Fade(s_CanvasGround, 0.86f));
		float x = at.x + Pixels(2);
		for (size_t i = 0; i < steps.size(); i++)
		{
			if (i > 0)
			{
				DrawIcon(list, Icon::Right, {x + gap, at.y + std::floor((height - arrow) / 2)}, arrow, s_Colors.Faint);
				x += arrow + 2 * gap;
			}
			const bool isLast = i + 1 == steps.size();
			const float each = std::ceil(TextWidth(steps[i].Name) + Pixels(isLast && hasMenu ? 30.0f : 16.0f));
			if (isLast && !hasMenu)
			{
				TextIn(list, {x + Pixels(8), at.y}, {x + each, at.y + height}, steps[i].Name, s_Colors.Bright);
				break;
			}
			ImGui::SetCursorScreenPos({x, at.y + Pixels(1)});
			if (isLast)
			{
				if (Button(std::format("{}###machine", steps[i].Name).c_str(), Icon::None,
						{.Opens = true, .Width = each}, "Which machine of the graph is shown"))
					ImGui::OpenPopup("machines");
				DrawMachineMenu({x, at.y + height + Pixels(2)});
			}
			else if (Button(std::format("{}###path {}", steps[i].Name, i).c_str(), Icon::None, {.Width = each},
						 i + 2 == steps.size() ? "Up to there" : "", i + 2 == steps.size() ? "Backspace" : nullptr))
				m_Desk.OpenPart(steps[i].Id);
			x += each;
		}
	}
	ImGui::EndChild();
	return place;
}

void GraphFrame::DrawMachineMenu(ImVec2 at)
{
	if (!BeginPopupMenu("machines", at))
		return;
	for (const GraphNode& node : m_Desk.Graph.Nodes)
	{
		if (node.Kind != GraphNodeKind::StateMachine)
			continue;
		std::string name; // With what it lies in: there may be several that are called the same.
		for (const GraphDesk::PathStep& step : m_Desk.PathTo(node.Id))
			if (step.Id != 0)
				name += (name.empty() ? "" : " / ") + step.Name;
		if (MenuItem(std::format("{}###machine {}", name, node.Id).c_str(), Icon::States, nullptr,
				node.Id == m_Desk.Machine()))
			m_Desk.OpenPart(node.Id);
	}
	EndPopupMenu();
}

// --- the side ---

void GraphFrame::DrawDetailsHead(Icon icon, std::string_view name, std::string_view remark, float width)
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

void GraphFrame::DrawWords(std::string_view text, ImU32 color, float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
	ImGui::PushStyleColor(ImGuiCol_Text, color);
	ImGui::TextUnformatted(text.data(), text.data() + text.size());
	ImGui::PopStyleColor();
	ImGui::PopTextWrapPos();
	ImGui::SetCursorScreenPos({at.x, ImGui::GetItemRectMax().y + Pixels(6)});
}

void GraphFrame::DrawHelp(std::initializer_list<std::pair<const char*, const char*>> lines, float width)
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

void GraphFrame::DrawSide(ImVec2 size)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Panel);
	const bool isSeen =
		ImGui::BeginChild("graph side", size, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	ImGui::PopStyleColor();
	if (isSeen)
	{
		const ImVec2 at = ImGui::GetWindowPos();
		ImDrawList* list = ImGui::GetWindowDrawList();
		list->AddRectFilled(at, {at.x + 1, at.y + size.y}, s_Colors.Line);
		const float padding = Pixels(7), room = size.y - 2 * padding,
					picture = std::floor(
						std::clamp(room - Pixels(236), std::min(Pixels(120), room), std::max(room * 0.6f, 1.0f))),
					details = room - picture - padding;
		if (picture > Pixels(50))
		{
			const ImVec2 low(at.x + padding, at.y + padding), wide(size.x - 2 * padding, picture);
			m_View.Draw(low, wide, m_Desk.Places());
			list->AddRect(low, {low.x + wide.x, low.y + wide.y}, s_Colors.Edge, Pixels(4), 1);
		}
		if (details > Pixels(40) && HasSheet())
		{
			ImGui::SetCursorScreenPos({at.x + padding + Pixels(2), at.y + 2 * padding + picture});
			if (ImGui::BeginChild("graph details", {size.x - 2 * padding - Pixels(2), details}))
				DrawDetails(ImGui::GetContentRegionAvail().x - Pixels(4));
			ImGui::EndChild();
		}
	}
	ImGui::EndChild();
}

} // namespace Engine::Editor::Ui
