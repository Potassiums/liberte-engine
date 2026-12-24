#include "Editor/Window/ShaderEditor/ShaderPanel.h"

#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float HeaderHeight = 36;

template <class T>
void ForKindsOf(ShaderFamily family, const T& use)
{
	for (size_t i = 0; i < static_cast<size_t>(ShaderNodeKind::Count); i++)
		if (const ShaderNodeInfo& info = InfoOf(static_cast<ShaderNodeKind>(i)); info.Family == family)
			use(info);
}

} // namespace

ImU32 ColorOf(ShaderFamily family)
{
	constexpr std::array colors = {IM_COL32(100, 35, 41, 255), IM_COL32(131, 49, 74, 255), IM_COL32(121, 70, 29, 255),
		IM_COL32(102, 102, 30, 255), IM_COL32(63, 63, 140, 255), IM_COL32(36, 98, 131, 255)};
	return colors[static_cast<size_t>(family)];
}

ImU32 ColorOf(ShaderSort sort)
{
	return sort == ShaderSort::Color    ? IM_COL32(206, 196, 48, 255)
		   : sort == ShaderSort::Vector ? IM_COL32(112, 110, 214, 255)
										: IM_COL32(166, 170, 176, 255);
}

Icon IconOf(ShaderFamily family)
{
	constexpr std::array icons = {Icon::Sphere, Icon::Details, Icon::Texture, Icon::Drop, Icon::Axes, Icon::Plus};
	return icons[static_cast<size_t>(family)];
}

ShaderPanel::ShaderPanel(Workspace& workspace)
	: m_Workspace(workspace),
	  m_Desk(workspace)
{
}

void ShaderPanel::Draw(Workspace&)
{
	// A number that is typed into a node counts when its field is left, in that picture or the next. Until then nothing
	// else comes here.
	if (!m_Desk.HasNodes() || ImGui::GetCurrentContext()->InputTextDeactivatedState.ID == 0)
		m_Desk.Follow();
	if (m_Revision != m_Desk.Revision())
	{
		m_Revision = m_Desk.Revision();
		m_Act = Act::None;
		m_Starts.clear();
		m_Between.reset();
		m_Taken.reset();
		m_IsCopied = false;
		m_Over = {};
	}
	m_Pictures.BeginWishes(m_Desk.Material(), m_Desk.HasNodes() ? m_Desk.Shader() : AssetId());
	m_Report = m_Desk.HasNodes() ? m_Workspace.Edited.Shaders().Of(m_Desk.Shader()) : ShaderMaker::Report();

	const CanvasSettings& settings = m_Workspace.Settings().Canvas;
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	DrawHeader();
	const ImVec2 at = ImGui::GetCursorScreenPos(), room = ImGui::GetContentRegionAvail();
	if (room.y > Pixels(20) && room.x > Pixels(40))
	{
		const bool hasSide = settings.Side && m_Desk.HasNodes() && room.x > Pixels(520);
		const float side = hasSide ? Pixels(268) : 0,
					code = settings.Code && m_Desk.HasNodes()
							   ? std::floor(std::min((room.x - side) * 0.45f, Pixels(720)))
							   : 0,
					canvas = room.x - side - code;
		if (m_Desk.HasNodes())
			DrawCanvas({canvas, room.y});
		else
			DrawNoNodes(room);
		if (code > 0 && m_Desk.HasNodes())
		{
			ImGui::SetCursorScreenPos({at.x + canvas, at.y});
			DrawShaderCode({code, room.y});
		}
		if (hasSide && m_Desk.HasNodes())
		{
			ImGui::SetCursorScreenPos({at.x + canvas + code, at.y});
			DrawSide({side, room.y});
		}
	}
	ImGui::PopStyleVar();
	DrawPopups();
	if (m_Act != Act::None || m_Pictures.IsBusy())
		m_Workspace.StayAwake();
}

void ShaderPanel::DrawNoNodes(ImVec2 size)
{
	m_Act = Act::None;
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_CanvasGround);
	ImGui::BeginChild("nodes", size);
	ImGui::PopStyleColor();
	if (!m_Desk.Material())
	{
		EmptyNote(Icon::Nodes, "No material is selected",
			"Click something in the viewport, or a material or a shader in the Content Browser");
		ImGui::EndChild();
		return;
	}
	const ImVec2 at = ImGui::GetWindowPos();
	const float width = Pixels(140), y = std::floor(at.y + size.y / 2);
	ImDrawList* list = ImGui::GetWindowDrawList();
	const std::string name = std::format("{} has no nodes", m_Desk.NameOf(m_Desk.Material()));
	DrawIcon(
		list, Icon::Nodes, {std::floor(at.x + size.x / 2 - Pixels(16)), y - Pixels(88)}, Pixels(32), s_Colors.Faint);
	TextIn(list, {at.x + Pixels(8), y - Pixels(50)}, {at.x + size.x - Pixels(8), y - Pixels(28)}, name, s_Colors.Text,
		0.5f);
	TextIn(list, {at.x + Pixels(8), y - Pixels(28)}, {at.x + size.x - Pixels(8), y - Pixels(8)},
		"They begin as it looks now", s_Colors.Dim, 0.5f);
	ImGui::SetCursorScreenPos({std::floor(at.x + (size.x - width) / 2), y + Pixels(4)});
	if (Button("Use Nodes", Icon::Nodes, {.IsEnabled = m_Workspace.IsEditing(), .IsFlat = false, .Width = width},
			"Makes a shader for this material, in a file beside it"))
		m_Desk.UseNodes();
	ImGui::EndChild();
}

// --- the header ---

void ShaderPanel::DrawHeader()
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x, height = Pixels(HeaderHeight),
				y = at.y + std::floor((height - FieldHeight()) / 2);
	list->AddRectFilled({at.x, at.y + height - 1}, {at.x + width, at.y + height}, s_Colors.Line);
	ImGui::BeginDisabled(!m_Desk.HasNodes());
	float x = at.x + Pixels(6);
	const auto menu = [&](const char* name, const auto& fill)
	{
		ImGui::SetCursorScreenPos({x, y});
		const bool isPressed = Button(name, Icon::None);
		const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
		x = high.x + Pixels(2);
		const std::string id = std::string(name) + " menu";
		if (isPressed)
		{
			ImGui::OpenPopup(id.c_str());
			m_PutFor = {};
			const ImVec2 middle = m_Paper.ToPaper(
				{(m_Paper.Low.x + m_Paper.High.x) / 2 - Pixels(90), (m_Paper.Low.y + m_Paper.High.y) / 2 - Pixels(60)});
			m_PutAt = {middle.x, middle.y};
		}
		if (BeginPopupMenu(id.c_str(), {low.x, high.y + Pixels(2)}))
		{
			fill();
			EndPopupMenu();
		}
	};
	menu("View", [&] { DrawViewMenu(); });
	menu("Select", [&] { DrawSelectMenu(); });
	menu("Add", [&] { DrawAddMenu(false); });
	menu("Node", [&] { DrawNodeMenu(); });
	const float right = DrawTools(at.x + width - Pixels(5), y, width);
	ImGui::EndDisabled();
	DrawSubject(x + Pixels(10), right - Pixels(14), y);
	ImGui::SetCursorScreenPos({at.x, at.y + height});
}

float ShaderPanel::DrawTools(float right, float y, float width)
{
	CanvasSettings& settings = m_Workspace.Settings().Canvas;
	const bool hasSizes = width > Pixels(640), hasStep = width > Pixels(560);
	const float each = Pixels(28), step = hasStep ? Pixels(58) : 0, gap = Pixels(10), percent = Pixels(54),
				sizes = hasSizes ? 2 * each + percent + gap : 0, left = right - sizes - 6 * each - step - gap;
	float x = left;
	const auto button = [&](const char* id, Icon icon, bool isOn, bool isQuiet, const char* hint, float wide = 0)
	{
		ImGui::SetCursorScreenPos({x, y});
		wide = wide > 0 ? wide : each;
		x += wide;
		return Button(id, icon, {.IsOn = isOn, .IsQuiet = isQuiet, .Width = wide - Pixels(2)}, hint);
	};
	if (hasSizes)
	{
		const float zoom = m_Desk.HasNodes() ? m_Desk.Now().Zoom : 1;
		const ImVec2 middle{(m_Paper.Low.x + m_Paper.High.x) / 2, (m_Paper.Low.y + m_Paper.High.y) / 2};
		if (button("##smaller nodes", Icon::Minus, false, false, "Smaller"))
			ZoomTo(ZoomStep(zoom, -1), middle);
		if (button(std::format("{:.0f} %###plain nodes", zoom * 100).c_str(), Icon::None, false, false,
				"How large the nodes are. A click: 100 %", percent))
			ZoomTo(1, middle);
		if (button("##larger nodes", Icon::Plus, false, false, "Larger"))
			ZoomTo(ZoomStep(zoom, 1), middle);
		x += gap;
	}
	if (button("##node grid", Icon::Grid, settings.Grid, true, "Show the grid"))
		settings.Grid = !settings.Grid;
	if (button("##node snap", Icon::Magnet, settings.Snap, false,
			settings.Snap ? "Nodes stop on the grid\nHold Ctrl while dragging to move them freely"
						  : "Nodes move freely\nHold Ctrl while dragging to stop on the grid"))
		settings.Snap = !settings.Snap;
	if (hasStep)
	{
		double value = double(settings.Step);
		ImGui::SetCursorScreenPos({x + Pixels(2), y});
		if (NumberField("##node step", value, {.Low = 5, .High = 100, .Step = 0.5, .HasBar = false, .IsWhole = true},
				step - Pixels(6)))
			settings.Step = float(value);
		Hint("How far the lines of the grid are apart");
		x += step;
	}
	x += gap;
	if (button("##minimap", Icon::Map, settings.Minimap, true, "Show the minimap"))
		settings.Minimap = !settings.Minimap;
	ImGui::BeginDisabled(!m_Workspace.IsEditing());
	if (button("##arrange nodes", Icon::Arrange, false, false, "Arrange all nodes by their wires"))
	{
		ArrangeNodes(m_Desk.Graph);
		m_Desk.Commit("Arrange nodes");
		Frame(true);
	}
	ImGui::EndDisabled();
	if (button("##shader code", Icon::Code, settings.Code, false, "Show the HLSL that is made of the nodes"))
		settings.Code = !settings.Code;
	if (button("##node side", Icon::Drawer, settings.Side, true, "Show the preview and the parameters"))
		settings.Side = !settings.Side;
	return left;
}

void ShaderPanel::DrawSubject(float left, float right, float y)
{
	const std::vector<AssetId>& materials = m_Desk.Materials();
	const AssetId shown = m_Desk.Material() ? m_Desk.Material() : m_Desk.Shader();
	const float room = right - left, each = Pixels(28);
	if (!shown || room < Pixels(110))
		return;
	const bool hasSlots = materials.size() > 1;
	const float slots = hasSlots ? Pixels(84) + Pixels(4) : 0,
				name = std::min(Pixels(260), room - slots - each - Pixels(4)), all = slots + name + each + Pixels(4);
	if (name < Pixels(40))
		return;
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	float x = std::floor(std::clamp(
		window->Pos.x + (window->Size.x - all) / 2, left, std::max(left, right - all))); // In the middle, if it can be.
	if (hasSlots)
	{
		const size_t slot = static_cast<size_t>(std::ranges::find(materials, m_Desk.Material()) - materials.begin());
		ImGui::SetCursorScreenPos({x, y});
		if (Button(std::format("Slot {}###slot", slot + 1).c_str(), Icon::None,
				{.IsFlat = false, .Opens = true, .Width = Pixels(84)}, "The entity's materials"))
			ImGui::OpenPopup("slots");
		if (BeginPopupMenu("slots", {x, y + FieldHeight() + Pixels(2)}))
		{
			if (ImGui::BeginChild(
					"materials", {Pixels(280), Pixels(26) * float(std::min<size_t>(materials.size(), 14)) + Pixels(4)}))
			{
				ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, Pixels(1)));
				for (size_t i = 0; i < materials.size(); i++)
				{
					const std::string label =
						std::format("{}  {}###slot {}", i + 1, m_Desk.NameOf(materials[i]), i + 1);
					if (!ChoiceRow(label.c_str(), Icon::Sphere, i == slot))
						continue;
					m_Desk.TurnTo(AssetId(materials[i]));
					ImGui::CloseCurrentPopup();
				}
				ImGui::PopStyleVar();
			}
			ImGui::EndChild();
			EndPopupMenu();
		}
		x += slots;
	}
	ImGui::SetCursorScreenPos({x, y});
	if (Button(std::format("{}###shown", m_Desk.NameOf(shown)).c_str(), m_Desk.Material() ? Icon::Sphere : Icon::Nodes,
			{.IsFlat = false, .Width = name}, "Show it in the Content Browser"))
		m_Workspace.ShowAsset(shown);
	ImGui::SetCursorScreenPos({x + name + Pixels(4), y});
	if (Button("##pin shader", Icon::Pin, {.IsOn = m_Desk.IsPinned, .Width = each - Pixels(2)},
			m_Desk.IsPinned ? "Follow what is selected again" : "Keep this one here, whatever is selected"))
		m_Desk.IsPinned = !m_Desk.IsPinned;
}

// --- the menus ---

void ShaderPanel::DrawViewMenu()
{
	CanvasSettings& settings = m_Workspace.Settings().Canvas;
	if (MenuItem("Frame All", Icon::FrameAll, "Home"))
		Frame(true);
	if (MenuItem("Frame Selected", Icon::Target, "F", false, !m_Desk.Now().Picked.empty()))
		Frame(false);
	ImGui::Separator();
	const auto turn = [](const char* name, Icon icon, bool& isOn)
	{
		if (MenuItem(name, icon, nullptr, isOn))
			isOn = !isOn;
	};
	turn("Grid", Icon::Grid, settings.Grid);
	turn("Snap to Grid", Icon::Magnet, settings.Snap);
	turn("Minimap", Icon::Map, settings.Minimap);
	turn("Preview and Parameters", Icon::Drawer, settings.Side);
	turn("Code", Icon::Code, settings.Code);
}

void ShaderPanel::DrawSelectMenu()
{
	const bool isAny = !m_Desk.Now().Picked.empty();
	if (MenuItem("All", Icon::Select, "A"))
		m_Desk.PickAll();
	if (MenuItem("None", Icon::None, "Alt+A"))
		m_Desk.Pick(0);
	if (MenuItem("Invert"))
		m_Desk.PickOthers();
	ImGui::Separator();
	if (MenuItem("What Leads Here", Icon::Left, nullptr, false, isAny))
		m_Desk.PickAlong(false);
	if (MenuItem("Where It Leads", Icon::Right, nullptr, false, isAny))
		m_Desk.PickAlong(true);
}

void ShaderPanel::DrawAddMenu(bool hasSearch)
{
	if (hasSearch)
	{
		if (ImGui::IsWindowAppearing())
		{
			ImGui::SetKeyboardFocusHere();
			m_Words.clear();
		}
		SearchField("find node", "Search nodes...", m_Words, Pixels(224));
		ImGui::Dummy({0, Pixels(2)});
	}
	const auto fits = [&](const ShaderNodeInfo& info)
	{
		if (info.Kind == ShaderNodeKind::Output)
			return false;
		const std::vector<ShaderSocket>& sockets = m_PutFor.IsOutput ? info.Inputs : info.Outputs;
		return !m_PutFor || FittingSocket(sockets, m_Desk.SocketOf(m_PutFor).Sort).has_value();
	};
	const auto draw = [&](const ShaderNodeInfo& info, bool isFirst)
	{
		const bool isPicked = MenuItem(
			info.Title.c_str(), IconOf(info.Family), isFirst ? "Enter" : nullptr, false, m_Workspace.IsEditing());
		Hint(info.Note);
		if (!isPicked && !(isFirst && ImGui::IsKeyPressed(ImGuiKey_Enter, false)))
			return;
		AddNode(info.Kind);
		ImGui::CloseCurrentPopup();
	};
	if (hasSearch && !m_Words.empty())
	{
		bool isFirst = true;
		for (size_t i = 0; i < static_cast<size_t>(ShaderNodeKind::Count); i++)
			if (const ShaderNodeInfo& info = InfoOf(static_cast<ShaderNodeKind>(i));
				fits(info) &&
				HasWords(std::format("{} {} {}", info.Title, TitleOf(info.Family), NameOf(info.Kind)), m_Words))
				draw(info, std::exchange(isFirst, false));
		if (isFirst)
			ImGui::TextDisabled("No node is called that");
		return;
	}
	for (size_t i = 1; i < static_cast<size_t>(ShaderFamily::Count); i++)
	{
		const ShaderFamily family = static_cast<ShaderFamily>(i);
		if (!BeginMenu(TitleOf(family), IconOf(family)))
			continue;
		ForKindsOf(family,
			[&](const ShaderNodeInfo& info)
			{
				if (fits(info))
					draw(info, false);
			});
		EndMenu();
	}
}

void ShaderPanel::DrawNodeMenu()
{
	const bool canEdit = m_Workspace.IsEditing(), isAny = canEdit && !m_Desk.Now().Picked.empty(),
			   canCopy = m_Desk.CanPickedBeCopied(), canChange = canEdit && canCopy;
	if (MenuItem("Rename", Icon::Rename, "F2", false, canEdit && m_Desk.Now().Active))
		Open(Menu::Rename, {});
	if (MenuItem("Duplicate", Icon::Duplicate, "Shift+D", false, canChange))
	{
		m_Desk.DuplicatePicked();
		m_IsCopied = true;
		m_Starts.clear();
		m_Act = Act::Grab;
	}
	if (MenuItem("Copy", Icon::Copy, "Ctrl+C", false, canCopy))
		m_Desk.CopyPicked();
	if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, canEdit && m_Desk.CanPaste()))
		m_Desk.Paste(m_PutAt);
	ImGui::Separator();
	const auto turn =
		[&](const char* name, const char* verb, Icon icon, const char* keys, bool ShaderNode::* flag, bool can)
	{
		if (MenuItem(name, icon, keys, m_Desk.IsOn(flag), can))
			m_Desk.Turn(verb, flag);
	};
	turn("Mute", "Mute", Icon::Ban, "M", &ShaderNode::IsMuted, canChange);
	turn("Fold", "Fold", Icon::Right, "H", &ShaderNode::IsFolded, isAny);
	turn("Picture", "Show the picture of", Icon::Eye, nullptr, &ShaderNode::HasPicture, canChange);
	if (MenuItem("Arrange", Icon::Arrange, nullptr, false, isAny && m_Desk.Now().Picked.size() > 1))
	{
		ArrangeNodes(m_Desk.Graph, m_Desk.Now().Picked);
		m_Desk.Commit("Arrange nodes");
	}
	ImGui::Separator();
	if (MenuItem("Delete", Icon::Trash, "Del", false, canChange))
		m_Desk.RemovePicked(false);
	if (MenuItem("Delete and Join Wires", Icon::None, "Ctrl+X", false, canChange))
		m_Desk.RemovePicked(true);
}

void ShaderPanel::DrawImageMenu()
{
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	ShaderNode* node = m_Desk.Graph.Find(m_MenuNode);
	if (!node)
	{
		ImGui::CloseCurrentPopup();
		return;
	}
	const AssetId now = node->Image;
	const auto take = [&](AssetId image)
	{
		m_Desk.Graph.Find(m_MenuNode)->Image = image;
		m_Desk.Commit("Choose a texture");
		m_Workspace.NoteUse(image);
		ImGui::CloseCurrentPopup();
	};
	if (ImGui::IsWindowAppearing())
	{
		ImGui::SetKeyboardFocusHere();
		m_Words.clear();
	}
	SearchField("find image", "Search...", m_Words, Pixels(280));
	ImGui::BeginChild("list", {Pixels(280), Pixels(300)});
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, Pixels(1)));
	std::optional<AssetId> chosen;
	if (ChoiceRow("None", Icon::None, !now))
		chosen = AssetId();
	std::vector<const AssetEntry*> found;
	for (const AssetEntry* entry : assets.All())
		if (entry->Kind == "Texture" && HasWords(entry->Name + " " + entry->Path, m_Words))
			found.push_back(entry);
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(found.size()));
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
		{
			const AssetEntry& entry = *found[static_cast<size_t>(i)];
			if (ChoiceRow(std::format("{}###{}", entry.Name, entry.Id.ToText()).c_str(), Icon::Texture, entry.Id == now,
					entry.Path.empty() ? "The engine brings it" : entry.Path))
				chosen = entry.Id;
		}
	ImGui::PopStyleVar();
	ImGui::EndChild();
	if (chosen)
		take(*chosen);
}

void ShaderPanel::DrawCodeMenu()
{
	m_IsCodeOpen = true;
	MenuHeading("HLSL that makes a float3 of a, b and c");
	if (ImGui::IsWindowAppearing())
		ImGui::SetKeyboardFocusHere();
	ImGui::InputTextMultiline("##node code", &m_NewCode, {Pixels(440), Pixels(170)}, ImGuiInputTextFlags_AllowTabInput);
	if (Button("Done", Icon::Check, {.IsFlat = false, .Width = Pixels(100)}))
		ImGui::CloseCurrentPopup();
}

void ShaderPanel::Open(Menu menu, ImVec2 at)
{
	m_ToOpen = menu;
	m_MenuAt = at;
}

void ShaderPanel::DrawPopups()
{
	constexpr std::array ids = {"", "add node", "node", "rename node", "choices", "images", "node code"};
	if (const Menu menu = std::exchange(m_ToOpen, Menu::None); menu != Menu::None && m_Desk.HasNodes())
	{
		if (menu == Menu::Rename)
			if (const ShaderNode* node = m_Desk.Graph.Find(m_Desk.Now().Active))
			{
				m_MenuNode = node->Id;
				m_NewName = TitleOf(*node);
				m_MenuAt = m_Paper.ToScreen(node->Position.x, node->Position.y);
			}
		if (menu == Menu::Code)
			if (const ShaderNode* node = m_Desk.Graph.Find(m_MenuNode))
				m_NewCode = node->Code;
		ImGui::OpenPopup(ids[static_cast<size_t>(menu)]);
	}
	const auto draw = [&](Menu menu, const auto& fill)
	{
		if (!BeginPopupMenu(ids[static_cast<size_t>(menu)], m_MenuAt))
			return;
		if (m_Desk.HasNodes())
			fill();
		else
			ImGui::CloseCurrentPopup();
		EndPopupMenu();
	};
	draw(Menu::Add, [&] { DrawAddMenu(true); });
	draw(Menu::Node, [&] { DrawNodeMenu(); });
	draw(Menu::Images, [&] { DrawImageMenu(); });
	const bool wasCodeOpen = std::exchange(m_IsCodeOpen, false);
	draw(Menu::Code, [&] { DrawCodeMenu(); });
	if (wasCodeOpen && !m_IsCodeOpen) // However it was closed: what was written counts.
		if (ShaderNode* node = m_Desk.Graph.Find(m_MenuNode); node && node->Code != m_NewCode && !m_NewCode.empty())
		{
			node->Code = m_NewCode;
			m_Desk.Commit("Change code");
		}
	draw(Menu::Rename,
		[&]
		{
			if (ImGui::IsWindowAppearing())
				ImGui::SetKeyboardFocusHere();
			ImGui::SetNextItemWidth(Pixels(200));
			if (!ImGui::InputText("##node name", &m_NewName,
					ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue))
				return;
			if (ShaderNode* node = m_Desk.Graph.Find(m_MenuNode))
			{
				node->Label = m_NewName == InfoOf(node->Kind).Title ? "" : m_NewName;
				m_Desk.Commit("Rename node");
			}
			ImGui::CloseCurrentPopup();
		});
	draw(Menu::Choices,
		[&]
		{
			ShaderNode* node = m_Desk.Graph.Find(m_MenuNode);
			if (!node || m_MenuChoice >= InfoOf(node->Kind).Choices.size())
			{
				ImGui::CloseCurrentPopup();
				return;
			}
			const ShaderChoice& choice = InfoOf(node->Kind).Choices[m_MenuChoice];
			const std::string now = ChosenOf(*node, m_MenuChoice);
			MenuHeading(choice.Title.c_str());
			for (size_t i = 0; i < choice.Titles.size(); i++)
				if (MenuItem(choice.Titles[i].c_str(), Icon::None, nullptr, choice.Names[i] == now))
				{
					node = m_Desk.Graph.Find(m_MenuNode);
					node->Values.Set(choice.Name, choice.Names[i]);
					m_Desk.Commit(std::format("Change {}: {}", TitleOf(*node), choice.Title));
				}
		});
}

void ShaderPanel::AddNode(ShaderNodeKind kind, AssetId image)
{
	const CanvasSettings& settings = m_Workspace.Settings().Canvas;
	const bool isForWire = static_cast<bool>(m_PutFor);
	ShaderNode& node = *m_Desk.Graph.Find(m_Desk.Add(kind, m_PutAt, std::exchange(m_PutFor, {}), image));
	if (settings.Snap && !isForWire)
		node.Position = glm::round(node.Position / settings.Step) * settings.Step;
	// Near an edge as much further in as it takes to see all of it.
	const vec2 size = ShapeOf(m_Desk.Graph, node).Size;
	const ImVec2 low = m_Paper.ToPaper({m_Paper.Low.x + Pixels(12), m_Paper.Low.y + Pixels(34)}),
				 high = m_Paper.ToPaper({m_Paper.High.x - Pixels(12), m_Paper.High.y - Pixels(12)});
	node.Position = glm::round(glm::max(vec2(low.x, low.y), glm::min(node.Position, vec2(high.x, high.y) - size)));
	m_Desk.Commit(std::format("Add {}", InfoOf(kind).Title));
}

} // namespace Engine::Editor::Ui
