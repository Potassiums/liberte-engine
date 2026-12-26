#include "Editor/Window/OutlinerPanel.h"

#include "Editor/Window/CreateMenu.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/PrefabParts.h"
#include "Editor/Window/Widgets.h"

#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float EyePoints = 26, IndentPoints = 14;

std::string Counted(size_t count, const char* one, const char* several)
{
	return std::format("{} {}", count, count == 1 ? one : several);
}

} // namespace

// A group is there to be looked into; what a model or a copy of a prefab consists of is only in the way. In a prefab
// that is open that is just what one wants to see.
bool OutlinerPanel::IsOpen(const World& world, Entity entity, EntityId id) const
{
	const bool isAlways = (m_IsPrefab && world.ParentOf(entity) == Entity::None) ||
						  (m_Page && (world.Has<Engine::Canvas>(entity) || m_Parts->IsFolder(entity))),
			   isByItself = isAlways || (world.ComponentsOf(entity).empty() && !world.LinkOf(entity));
	return isByItself != m_Turned.contains(id);
}

void OutlinerPanel::SetOpen(const World& world, Entity entity, bool isOpen)
{
	const EntityId id = world.IdOf(entity);
	if (IsOpen(world, entity, id) == isOpen)
		return;
	if (!m_Turned.erase(id))
		m_Turned.insert(id);
	m_IsOld = true;
}

// Right before they are used, and not once in every picture: a menu or another panel may just have deleted something.
void OutlinerPanel::Arrange(Workspace& workspace)
{
	const World& world = workspace.Edited.Shown();
	const Stamp now{&world, world.Revision(), workspace.IsPlaying() ? 0 : workspace.Edited.GetHistory().State()};
	if (!m_IsOld && m_Stamp == now)
		return;
	m_IsPrefab = !workspace.IsPlaying() && workspace.Edited.OpenPrefab();
	m_Stamp = now;
	m_IsOld = false;
	m_Lines.clear();
	m_Parts.emplace(world);
	m_All = m_Found = 0;
	const bool isSearching = m_Search.find_first_not_of(' ') != std::string::npos;
	std::unordered_set<Entity> found, above;
	for (const World::OutlineEntry& entry : world.Outline())
	{
		if (!Has(entry.At))
			continue;
		m_All++;
		if (!isSearching ||
			!HasWords(std::format("{} {}", world.NameOf(entry.At), KindOfEntity(world, entry.At)), m_Search))
			continue;
		found.insert(entry.At);
		for (Entity up = world.ParentOf(entry.At); up != Entity::None && above.insert(up).second;)
			up = world.ParentOf(up);
	}
	m_Found = found.size();

	const auto add = [&](const auto& self, Entity parent, int depth) -> void
	{
		std::vector<Entity> children = parent == Entity::None && m_Page ? m_Parts->Tops() : world.ChildrenOf(parent);
		std::erase_if(children, [&](Entity child) { return !Has(child); });
		if (m_Order != Order::Scene)
		{
			const auto textOf = [&](Entity entity)
			{
				std::string text = m_Order == Order::Name || m_Order == Order::NameDown
									   ? world.NameOf(entity)
									   : KindOfEntity(world, entity) + "\n" + world.NameOf(entity);
				std::ranges::transform(
					text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				return text;
			};
			std::vector<std::pair<std::string, Entity>> named;
			for (const Entity child : children)
				named.emplace_back(textOf(child), child);
			const bool isDown = m_Order == Order::NameDown || m_Order == Order::KindDown;
			std::ranges::stable_sort(
				named, [&](const auto& a, const auto& b) { return isDown ? b.first < a.first : a.first < b.first; });
			std::ranges::transform(named, children.begin(), &std::pair<std::string, Entity>::second);
		}
		for (const Entity child : children)
		{
			const bool isFound = !isSearching || found.contains(child);
			if (!isFound && !above.contains(child))
				continue;
			const EntityId id = world.IdOf(child);
			const bool hasChildren =
				std::ranges::any_of(world.ChildrenOf(child), [&](Entity one) { return Has(one); }) &&
				(!isSearching || above.contains(child));
			const bool isOpen = hasChildren && (isSearching || IsOpen(world, child, id));
			m_Lines.push_back({child, id, depth, hasChildren, isOpen, isFound});
			if (isOpen)
				self(self, child, depth + 1);
		}
	};
	add(add, Entity::None, 0);
}

void OutlinerPanel::Update(Workspace& workspace)
{
	const World& world = workspace.Edited.Shown();
	m_PartlyHidden.clear();
	for (const EntityId hidden : workspace.Edited.Hidden())
		if (const Entity entity = world.Find(hidden); entity != Entity::None)
			for (Entity up = world.ParentOf(entity); up != Entity::None; up = world.ParentOf(up))
				m_PartlyHidden.insert(world.IdOf(up));

	// What was selected elsewhere comes into sight, for which what is above it opens.
	std::vector<EntityId> selected = workspace.Selected();
	if (selected == m_LastSelected)
		return;
	const bool isNew = !selected.empty() && std::ranges::find(m_LastSelected, selected.back()) == m_LastSelected.end();
	m_LastSelected = std::move(selected);
	m_Selected = {m_LastSelected.begin(), m_LastSelected.end()};
	if (!isNew)
		return;
	m_Cursor = m_Anchor = m_LastSelected.back();
	Arrange(workspace);
	const Entity cursor = world.Find(m_Cursor);
	m_WantsToReveal = cursor != Entity::None && Has(cursor);
	if (!m_WantsToReveal)
		return;
	for (Entity up = world.ParentOf(cursor); up != Entity::None; up = world.ParentOf(up))
		SetOpen(world, up, true);
}

// Ctrl adds or takes away, Shift takes all from the last one to this.
void OutlinerPanel::Pick(Workspace& workspace, size_t line)
{
	const ImGuiIO& io = ImGui::GetIO();
	const EntityId id = m_Lines[line].Id;
	std::vector<EntityId> now;
	if (io.KeyCtrl || io.KeyShift)
		now = workspace.Selected();
	const auto from = std::ranges::find(m_Lines, m_Anchor, &Line::Id);
	if (io.KeyShift && from != m_Lines.end())
	{
		if (!io.KeyCtrl)
			now.clear();
		// Towards the one that was clicked, which becomes the main one.
		const auto to = m_Lines.begin() + static_cast<ptrdiff_t>(line);
		for (auto at = from;; at < to ? ++at : --at)
		{
			std::erase(now, at->Id);
			now.push_back(at->Id);
			if (at == to)
				break;
		}
	}
	else
	{
		if (!io.KeyCtrl || std::erase(now, id) == 0)
			now.push_back(id);
		m_Anchor = id;
	}
	m_Cursor = id;
	m_LastSelected = now; // It is in sight: no need to go there.
	m_Selected = {now.begin(), now.end()};
	workspace.Select(std::move(now));
}

void OutlinerPanel::ReadKeys(Workspace& workspace, float rowHeight, float roomHeight)
{
	const auto found = std::ranges::find(m_Lines, m_Cursor, &Line::Id);
	const int count = static_cast<int>(m_Lines.size()),
			  cursor = found == m_Lines.end() ? -1 : static_cast<int>(found - m_Lines.begin());
	if (ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput && count > 0 && !m_Renamed)
	{
		const int page = std::max(1, static_cast<int>(roomHeight / rowHeight));
		int to = cursor;
		if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
			to = cursor + 1;
		if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
			to = cursor - 1;
		if (ImGui::IsKeyPressed(ImGuiKey_PageDown))
			to = cursor + page;
		if (ImGui::IsKeyPressed(ImGuiKey_PageUp))
			to = cursor - page;
		if (ImGui::IsKeyPressed(ImGuiKey_Home))
			to = 0;
		if (ImGui::IsKeyPressed(ImGuiKey_End))
			to = count - 1;
		if (to != cursor)
		{
			Pick(workspace, static_cast<size_t>(std::clamp(to, 0, count - 1)));
			m_WantsToReveal = true;
		}
		else if (cursor >= 0)
		{
			const Line& line = m_Lines[static_cast<size_t>(cursor)];
			const World& world = workspace.Edited.Shown();
			if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) && line.HasChildren)
				SetOpen(world, line.At, true);
			if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
				SetOpen(world, line.At, false);
		}
	}
	if (!m_WantsToReveal)
		return;
	const auto now = std::ranges::find(m_Lines, m_Cursor, &Line::Id);
	if (now == m_Lines.end())
		return;
	m_WantsToReveal = false;
	const float y = float(now - m_Lines.begin()) * rowHeight, scroll = ImGui::GetScrollY();
	if (y < scroll)
		ImGui::SetScrollY(std::max(0.0f, y - rowHeight));
	else if (y + rowHeight > scroll + roomHeight)
		ImGui::SetScrollY(y + 2 * rowHeight - roomHeight);
}

void OutlinerPanel::DrawHeads(Workspace& workspace, float left, float right, float split)
{
	const float height = Pixels(24), eye = Pixels(EyePoints);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y);
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRectFilled(at, {right, at.y + height}, s_Colors.Header);
	// One eye for everything.
	const World& world = workspace.Edited.Shown();
	std::vector<EntityId> hidden;
	for (const EntityId id : workspace.Edited.Hidden())
		if (const Entity entity = world.Find(id); entity != Entity::None && Has(entity))
			hidden.push_back(id);
	const bool isAnyHidden = !hidden.empty();
	if (!m_Lines.empty())
	{
		ImGui::SetCursorScreenPos(at);
		if (ImGui::InvisibleButton("every eye", {eye, height}))
		{
			std::vector<EntityId> all = hidden;
			if (!isAnyHidden)
				for (const Entity root : world.ChildrenOf(Entity::None))
					if (Has(root))
						all.push_back(world.IdOf(root));
			m_Later.push_back(
				[&workspace, all, isAnyHidden]
				{
					workspace.Run(
						"View.Hide", Json::MakeObject({{"Entities", ToJson(all)}, {"IsHidden", !isAnyHidden}}));
				});
		}
		Hint(isAnyHidden ? "Show everything" : "Hide everything");
		const float side = Pixels(15);
		DrawIcon(list, isAnyHidden ? Icon::EyeHalf : Icon::Eye,
			{at.x + (eye - side) / 2, at.y + std::floor((height - side) / 2)}, side,
			ImGui::IsItemHovered() ? s_Colors.Bright
			: isAnyHidden          ? s_Colors.Text
								   : s_Colors.Dim);
	}
	// A click sorts, the next one the other way round, a third goes back to the scene's own order.
	const auto head = [&](const char* name, float from, float to, Order up, Order down)
	{
		ImGui::SetCursorScreenPos({from, at.y});
		if (ImGui::InvisibleButton(name, {std::max(1.0f, to - from), height}))
		{
			m_Order = m_Order == up ? down : m_Order == down ? Order::Scene : up;
			m_IsOld = true;
		}
		TextIn(list, {from + Pixels(6), at.y}, {to - Pixels(16), at.y + height}, name,
			ImGui::IsItemHovered() ? s_Colors.Bright : s_Colors.Text);
		if (m_Order == up || m_Order == down)
			DrawIcon(list, m_Order == up ? Icon::Up : Icon::Down,
				{from + Pixels(12) + TextWidth(name), at.y + Pixels(7)}, Pixels(10), s_Colors.Dim);
	};
	head("Name", left + eye, split, Order::Name, Order::NameDown);
	head("Type", split, right, Order::Kind, Order::KindDown);
	list->AddRectFilled({split, at.y + Pixels(4)}, {split + 1, at.y + height - Pixels(4)}, s_Colors.Edge);
	ImGui::SetCursorScreenPos({left, at.y + height});
}

void OutlinerPanel::DrawEye(Workspace& workspace, const Line& line, ImVec2 at, float height, bool isSelected)
{
	const Session& session = workspace.Edited;
	const bool isHidden = session.IsHidden(line.At), isPartly = !isHidden && m_PartlyHidden.contains(line.Id);
	const float eye = Pixels(EyePoints), side = Pixels(15);
	ImGui::SetCursorScreenPos(at);
	if (ImGui::InvisibleButton("eye", {eye, height}))
	{
		const World& world = session.Shown();
		std::vector<EntityId> which = isSelected ? workspace.Selected() : std::vector{line.Id};
		if (isHidden || isPartly)
			// Everything that keeps it out of sight: itself, what is above it and what is below it.
			for (const EntityId hidden : session.Hidden())
				if (const Entity other = world.Find(hidden);
					other != Entity::None && (world.IsInside(line.At, other) || world.IsInside(other, line.At)))
					which.push_back(hidden);
		m_Later.push_back([&workspace, which, isShown = isHidden || isPartly]
			{ workspace.Run("View.Hide", Json::MakeObject({{"Entities", ToJson(which)}, {"IsHidden", !isShown}})); });
	}
	NameItem(ImGui::GetItemID(), ("Eye of " + session.Shown().NameOf(line.At)).c_str());
	Hint(isPartly ? "Some of what is in it is hidden\nClick to show all of it" : isHidden ? "Show" : "Hide");
	// Open quietly, because most are.
	DrawIcon(ImGui::GetWindowDrawList(),
		isHidden   ? Icon::EyeOff
		: isPartly ? Icon::EyeHalf
				   : Icon::Eye,
		{at.x + (eye - side) / 2, at.y + std::floor((height - side) / 2)}, side,
		ImGui::IsItemHovered() ? s_Colors.Bright
		: isHidden || isPartly ? s_Colors.Text
							   : Fade(isSelected ? s_Colors.Text : s_Colors.Dim, 0.7f));
}

bool OutlinerPanel::CanLieIn(const World& world, Entity entity, Entity parent) const
{
	if (!m_Page)
		return true;
	if (world.Has<Engine::Canvas>(entity) || m_Parts->IsFolder(entity))
		return parent == Entity::None || m_Parts->IsFolder(parent);
	return parent != Entity::None && !m_Parts->IsFolder(parent);
}

// Onto the middle of a row: below it in the tree. Between two rows: beside them.
void OutlinerPanel::AcceptDrop(Workspace& workspace, const Line& line, ImVec2 low, ImVec2 high)
{
	if (!workspace.IsEditing() || !ImGui::BeginDragDropTarget())
		return;
	const World& world = workspace.Edited.Shown();
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float quarter = (high.y - low.y) / 4, y = ImGui::GetIO().MousePos.y;
	const int side = m_Order != Order::Scene || !m_Search.empty() ? 0
					 : y < low.y + quarter                        ? -1
					 : y > high.y - quarter                       ? 1
																  : 0;
	const bool goesInside = side == 0 || (side > 0 && line.IsOpen);
	const Entity parent = goesInside ? line.At : world.ParentOf(line.At);
	const bool isPossible = std::ranges::none_of(workspace.Dragged,
		[&](EntityId id)
		{
			const Entity dragged = world.Find(id);
			return dragged == Entity::None || (parent != Entity::None && world.IsInside(parent, dragged)) ||
				   !Has(dragged) || !CanLieIn(world, dragged, parent);
		});
	constexpr ImGuiDragDropFlags flags =
		ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect;
	if (const ImGuiPayload* payload = isPossible ? ImGui::AcceptDragDropPayload(s_EntityPayload, flags) : nullptr)
	{
		if (side == 0)
			list->AddRect(low, high, s_Colors.AccentHot, Pixels(3), Pixels(1));
		else
		{
			const float at = side < 0 ? low.y : high.y;
			list->AddRectFilled({low.x + Pixels(4), at - 1}, {high.x - Pixels(4), at + 1}, s_Colors.AccentHot);
		}
		if (payload->IsDelivery())
		{
			// Its place is counted without those that are moved.
			int index = side == 0 ? -1 : goesInside ? 0 : static_cast<int>(world.IndexOf(line.At)) + (side > 0);
			if (index > 0)
				for (const EntityId id : workspace.Dragged)
				{
					const Entity dragged = world.Find(id);
					index -=
						world.ParentOf(dragged) == parent && static_cast<int>(world.IndexOf(dragged)) < index ? 1 : 0;
				}
			const EntityId to = parent == Entity::None ? EntityId() : world.IdOf(parent);
			m_Later.push_back(
				[&workspace, to, index, dragged = workspace.Dragged]
				{
					workspace.Run("Entity.Reparent",
						Json::MakeObject({{"Entities", ToJson(dragged)}, {"Parent", ToJson(to)}, {"Index", index}}));
				});
			if (side == 0)
				SetOpen(world, line.At, true);
		}
	}
	const ImGuiPayload* held = ImGui::GetDragDropPayload();
	if (held && held->IsDataType(s_AssetPayload))
	{
		const AssetId asset = *static_cast<const AssetId*>(held->Data);
		const AssetEntry* entry = workspace.Edited.Assets().Find(asset);
		if (entry && (entry->Kind == "Material" || entry->Kind == "Script") &&
			ImGui::AcceptDragDropPayload(s_AssetPayload))
			m_Later.push_back([&workspace, asset, thing = line.At] { PlaceAsset(workspace, asset, {}, thing); });
		else if (entry && entry->Kind == "Prefab" && ImGui::AcceptDragDropPayload(s_AssetPayload))
		{
			m_Later.push_back([&workspace, asset, parent = line.Id] { PlacePrefab(workspace, asset, parent); });
			SetOpen(world, line.At, true);
		}
	}
	ImGui::EndDragDropTarget();
}

void OutlinerPanel::DrawLine(Workspace& workspace, size_t index, float left, float right, float split)
{
	const Line line = m_Lines[index];
	const World& world = workspace.Edited.Shown();
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float height = RowHeight(), glyph = Pixels(15), eye = Pixels(EyePoints);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y), end(right, at.y + height);
	const bool isSelected = m_Selected.contains(line.Id), isMain = isSelected && m_LastSelected.back() == line.Id;
	const std::string& name = world.NameOf(line.At);
	ImGui::PushID(reinterpret_cast<const void*>(static_cast<uintptr_t>(line.Id.Value)));

	// The whole row but for its eye. What lies on it is pressed first.
	const bool isRenamed = m_Renamed == line.Id;
	ImGui::SetCursorScreenPos({at.x + eye, at.y});
	ImGui::SetNextItemAllowOverlap();
	const bool isClicked = ImGui::InvisibleButton("##row", {std::max(1.0f, right - at.x - eye), height},
		ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
	NameItem(ImGui::GetItemID(), name.c_str());
	const bool isHovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(at, end),
			   isOver = ImGui::IsItemHovered();
	if (isSelected)
		DrawSelectedRow(list, at, end, ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows), isMain);
	else if (isHovered)
		list->AddRectFilled(at, end, s_Colors.Hover);
	if (isClicked && ImGui::IsMouseReleased(0) && !ImGui::GetDragDropPayload())
		Pick(workspace, index);
	if (isOver && ImGui::IsMouseReleased(1))
	{
		if (!isSelected)
			Pick(workspace, index);
		m_Later.push_back(
			[this, at = ImGui::GetIO().MousePos]
			{
				if (!m_Page || !m_Page->OpenMenu(at))
					ImGui::OpenPopup("entity menu");
			});
	}
	if (isOver && ImGui::IsMouseDoubleClicked(0))
		m_Later.push_back(
			[this, &workspace]
			{
				if (m_Page)
					m_Page->Frame();
				else
					workspace.Actions.Run(ActionId::FrameSelected);
			});
	if (!isRenamed && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover))
	{
		// Of several that are selected all go along.
		workspace.Dragged = isSelected ? workspace.Selected() : std::vector{line.Id};
		ImGui::SetDragDropPayload(s_EntityPayload, nullptr, 0);
		ImGui::TextUnformatted(
			workspace.Dragged.size() > 1 ? std::format("{} items", workspace.Dragged.size()).c_str() : name.c_str());
		ImGui::EndDragDropSource();
	}
	AcceptDrop(workspace, line, {at.x + eye, at.y}, end);

	const float indent = at.x + eye + float(line.Depth) * Pixels(IndentPoints), fold = Pixels(16);
	if (line.HasChildren && m_Search.empty())
	{
		ImGui::SetCursorScreenPos({indent, at.y});
		if (ImGui::InvisibleButton("fold", {fold, height}))
			SetOpen(world, line.At, !line.IsOpen);
		DrawIcon(list, line.IsOpen ? Icon::Down : Icon::Right,
			{indent + Pixels(3), at.y + std::floor((height - Pixels(10)) / 2)}, Pixels(10),
			ImGui::IsItemHovered() ? s_Colors.Bright : s_Colors.Dim);
	}
	DrawEye(workspace, line, at, height, isSelected);

	const bool isHidden = workspace.Edited.IsHidden(line.At);
	const float opacity = std::min(isHidden ? isSelected ? 0.8f : 0.65f : 1.0f, line.IsFound ? 1.0f : 0.8f);
	const ImU32 ink = Fade(isMain || (line.IsFound && !m_Search.empty()) ? s_Colors.Bright : s_Colors.Text, opacity);
	const float x = indent + fold, y = at.y + std::floor((height - glyph) / 2);
	const std::string kind = KindOfEntity(world, line.At);
	// What belongs to a copy of a prefab can be told by its colour, and best the one that all of the copy is below.
	const PrefabLink* const link = world.LinkOf(line.At);
	const bool isInCopy = link || FindCopy(world, line.At) != Entity::None;
	const ImU32 mark = !isInCopy                ? ink
					   : link && !link->Content ? s_Colors.Warning
												: Mixed(ink, Fade(s_Colors.Prefab, opacity), link ? 1.0f : 0.55f);
	const CanvasFolder* const folder = world.TryGet<CanvasFolder>(line.At);
	if ((folder || kind == "Group") && !isInCopy)
		DrawFolder(list, {x, y}, glyph,
			{.IsOpen = line.IsOpen, .Color = folder ? Fade(ColorOnScreen(folder->Color), opacity) : 0});
	else
		DrawIcon(list, link ? Icon::Prefab : IconOfEntity(world, line.At), {x, y}, glyph, mark);
	if (!m_Page) // There one can tell them by their icons, and the list is narrow.
		TextIn(list, {split + Pixels(6), at.y}, {right - Pixels(4), end.y}, kind,
			isSelected ? s_Colors.Text : s_Colors.Dim);

	const float from = x + Pixels(21);
	if (isRenamed)
	{
		ImGui::SetCursorScreenPos({from - Pixels(4), at.y + std::floor((height - FieldHeight()) / 2)});
		ImGui::SetNextItemWidth(std::max(Pixels(40), split - from));
		if (std::exchange(m_IsRenameNew, false))
			ImGui::SetKeyboardFocusHere();
		const bool isEntered = ImGui::InputText(
			"##new name", &m_NewName, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
		if (isEntered || ImGui::IsItemDeactivated())
		{
			if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && !m_NewName.empty() && m_NewName != name)
				m_Later.push_back([&workspace, id = line.Id, to = m_NewName]
					{ workspace.Run("Entity.Rename", Json::MakeObject({{"Entity", id.ToText()}, {"Name", to}})); });
			m_Renamed = {};
		}
	}
	else
	{
		float to = split - Pixels(6);
		if (!workspace.IsPlaying() && workspace.Edited.Unsaved().contains(line.Id))
		{
			list->AddCircleFilled({to - Pixels(3), std::floor(at.y + height / 2)}, Pixels(3), s_Colors.AccentHot);
			to -= Pixels(12);
		}
		const bool isCut = TextIn(list, {from, at.y}, {to, end.y}, name, link && !isMain ? mark : ink);
		if (isCut && isOver)
			Hint(name);
	}
	ImGui::SetCursorScreenPos(at);
	ImGui::Dummy({1, height});
	ImGui::PopID();
}

void OutlinerPanel::DrawMenu(Workspace& workspace)
{
	const ActionTable& actions = workspace.Actions;
	const World& world = workspace.Edited.Shown();
	const std::vector<EntityId> selected = workspace.Selected();
	if (selected.size() > 1)
		MenuHeading(std::format("{} items", selected.size()).c_str());
	actions.MenuItem(ActionId::FrameSelected);
	actions.MenuItem(ActionId::Hide);
	ImGui::Separator();
	actions.MenuItem(ActionId::Rename);
	actions.MenuItem(ActionId::Duplicate);
	actions.MenuItem(ActionId::Delete);
	ImGui::Separator();
	if (BeginMenu("Create", Icon::CreateNew, workspace.IsEditing()))
	{
		CreateItems(workspace);
		EndMenu();
	}
	if (std::function<void()> chosen = PrefabMenu(workspace))
		m_Later.push_back(std::move(chosen));
	if (MenuItem("Put into a Group", Icon::Folder, nullptr, false, workspace.IsEditing() && !selected.empty()))
		m_Later.push_back(
			[&workspace, selected]
			{
				// Where the last of them is, and all of it one step.
				const World& scene = workspace.Edited.Scene();
				const Entity main = scene.Find(selected.back()), parent = scene.ParentOf(main);
				workspace.Edited.BeginGroup("Put into a group");
				const std::optional<Json> made = workspace.Run("Entity.Create",
					Json::MakeObject({{"Name", "Group"}, {"Components", Json::MakeObject()},
						{"Parent", parent == Entity::None ? Json() : Json(scene.IdOf(parent).ToText())},
						{"Index", static_cast<int64_t>(scene.IndexOf(main))}}));
				const bool isDone =
					made && workspace.Run("Entity.Reparent",
								Json::MakeObject({{"Entities", ToJson(selected)}, {"Parent", *made->Find("Entity")}}));
				const Result<void> ended = isDone ? workspace.Edited.EndGroup() : workspace.Edited.CancelGroup();
				if (!ended)
					workspace.Say(ended.GetError().Describe(), LogLevel::Warning);
				else if (isDone)
				{
					workspace.Select({*EntityId::Parse(made->Find("Entity")->AsString())});
					workspace.WantsToRename = true;
				}
			});
	if (selected.size() == 1)
	{
		const std::string kind = KindOfEntity(world, world.Find(selected[0]));
		if (MenuItem(std::format("Select Every {}", kind).c_str(), Icon::Select))
		{
			std::vector<EntityId> same;
			for (const World::OutlineEntry& entry : world.Outline())
				if (const EntityId id = world.IdOf(entry.At);
					id != selected[0] && KindOfEntity(world, entry.At) == kind)
					same.push_back(id);
			same.push_back(selected[0]);
			workspace.Select(std::move(same));
		}
	}
	ImGui::Separator();
	const bool wantsOpen = MenuItem("Open All"), wantsClosed = MenuItem("Close All");
	if (wantsOpen || wantsClosed)
		for (const World::OutlineEntry& entry : world.Outline())
			if (!world.ChildrenOf(entry.At).empty())
				SetOpen(world, entry.At, wantsOpen);
}

void OutlinerPanel::DrawFoot(Workspace& workspace, float left, float right, float y, float height)
{
	const World& world = workspace.Edited.Shown();
	const auto count = [&](const auto& ids)
	{
		return std::ranges::count_if(ids,
			[&](EntityId id)
			{
				const Entity entity = world.Find(id);
				return entity != Entity::None && Has(entity);
			});
	};
	std::string more;
	if (const auto selected = count(m_Selected))
		more = std::format("{} selected", selected);
	if (const auto hidden = count(workspace.Edited.Hidden()))
		more += std::format("{}{} hidden", more.empty() ? "" : ", ", hidden);
	std::string text =
		m_Search.empty() ? Counted(m_All, "item", "items") : std::format("{} of {} items", m_Found, m_All);
	if (!more.empty())
		text += " (" + more + ")";
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRectFilled({left, y}, {right, y + 1}, s_Colors.Line);
	if (const size_t others = m_Page ? 0 : m_Parts->Tops().size()) // Where the rest of the scene is.
	{
		const std::string words =
			m_Parts->Canvases() ? Counted(m_Parts->Canvases(), "Canvas", "Canvases") : "Interface";
		const float width = TextWidth(words) + Pixels(38);
		if (right - left > width + Pixels(90))
		{
			right -= width + Pixels(2);
			ImGui::SetCursorScreenPos({right, y + 1});
			if (Button(std::format("{}###to the interface", words).c_str(), Icon::Screen,
					{.Width = width, .Height = height - 1, .IconSize = 14, .IconColor = s_Colors.Dim},
					std::format("What is seen on the screen is on the Interface page: {} there",
						others == 1 ? "one item lies" : std::format("{} items lie", others))))
				workspace.Show(PanelId::GameInterface);
		}
	}
	TextIn(list, {left + Pixels(8), y}, {right - Pixels(8), y + height}, text, s_Colors.Dim);
}

void OutlinerPanel::DrawNothing(Workspace& workspace)
{
	if (m_All > 0)
		return EmptyNote(Icon::Search, "Nothing is called that");
	if (m_Page)
		return EmptyNote(Icon::Screen, "No Canvas yet");
	if (m_Parts->Tops().empty())
		return EmptyNote(Icon::Outliner, "Nothing here yet", "Shift+A puts something into the scene");
	const float width = Pixels(170);
	EmptyNote(Icon::Screen,
		m_IsPrefab ? "All of this prefab is seen on the screen" : "All of this scene is seen on the screen",
		"The Interface page has it", width);
	if (Button("Open Interface", Icon::Screen, {.IsFlat = false, .Width = width}))
		workspace.Show(PanelId::GameInterface);
}

void OutlinerPanel::Draw(Workspace& workspace)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x, bottom = window->InnerRect.Max.y;
	float y = ImGui::GetCursorScreenPos().y + Pixels(6);
	const float add = m_Page ? Pixels(30) : 0;
	ImGui::SetCursorScreenPos({left + Pixels(8), y});
	if (SearchField("search scene", "Search...", m_Search, right - left - Pixels(16) - add))
		m_IsOld = true;
	if (m_Page)
	{
		ImGui::SetCursorScreenPos({right - Pixels(8) - FieldHeight(), y});
		if (Button("##new here", Icon::Plus, {.IsEnabled = workspace.IsEditing(), .Width = FieldHeight()},
				"A new Canvas or folder"))
			m_Page->OpenNew({ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + Pixels(2)});
	}
	Arrange(workspace);
	const World& world = workspace.Edited.Shown();
	const float split = m_Page ? right : std::floor(right - std::min(Pixels(150), (right - left) * 0.36f));
	y += FieldHeight() + Pixels(4);
	if (!m_Page)
	{
		ImGui::SetCursorScreenPos({left, y});
		DrawHeads(workspace, left, right, split);
		y = ImGui::GetCursorScreenPos().y;
	}

	const float foot = bottom - y >= Pixels(60) ? Pixels(24) : 0;
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("rows", {right - left, std::max(Pixels(20), bottom - y - foot)}, 0, ImGuiWindowFlags_NoNavInputs);
	const ImGuiWindow* body = ImGui::GetCurrentWindow();
	m_IsInUse = ImGui::IsWindowFocused();
	ReadKeys(workspace, RowHeight(), body->InnerRect.GetHeight());
	if (workspace.WantsToRename)
	{
		const std::vector<EntityId> selected = workspace.Selected();
		const Entity named = selected.empty() ? Entity::None : world.Find(selected.back());
		if (named == Entity::None)
			workspace.WantsToRename = false;
		else if (Has(named)) // Else the other one does it.
		{
			workspace.WantsToRename = false;
			m_Renamed = selected.back();
			m_NewName = world.NameOf(named);
			m_IsRenameNew = true;
		}
	}
	Arrange(workspace);
	const size_t renamed = m_Renamed
							   ? static_cast<size_t>(std::ranges::find(m_Lines, m_Renamed, &Line::Id) - m_Lines.begin())
							   : m_Lines.size();
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(m_Lines.size()), RowHeight());
	if (renamed < m_Lines.size())
		clipper.IncludeItemByIndex(static_cast<int>(renamed)); // What is typed into has to be there.
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
			DrawLine(workspace, static_cast<size_t>(i), body->InnerRect.Min.x, body->InnerRect.Max.x, split);
	clipper.End();
	if (m_Lines.empty())
		DrawNothing(workspace);

	// Below them all: to select nothing, and to take something out of whatever it is below. Together they are as high
	// as what can be seen. Measured from where it is scrolled to, a list that got short would stay scrolled away.
	const float rest = body->InnerRect.GetHeight() - ImGui::GetCursorPosY();
	if (rest > 0)
	{
		ImGui::InvisibleButton("below", {std::max(1.0f, body->InnerRect.GetWidth()), rest},
			ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
		if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(1))
			m_Later.push_back(
				[this, at = ImGui::GetIO().MousePos]
				{
					if (m_Page)
						m_Page->OpenNew(at);
					else
						ImGui::OpenPopup("entity menu");
				});
		if (ImGui::IsItemClicked(0))
			workspace.Select({});
		if (workspace.IsEditing() && ImGui::BeginDragDropTarget())
		{
			const bool isPossible = std::ranges::all_of(workspace.Dragged,
				[&](EntityId id)
				{
					const Entity dragged = world.Find(id);
					return dragged != Entity::None && Has(dragged) && CanLieIn(world, dragged, Entity::None);
				});
			if (isPossible && ImGui::AcceptDragDropPayload(s_EntityPayload))
				m_Later.push_back(
					[&workspace, dragged = workspace.Dragged]
					{
						workspace.Run(
							"Entity.Reparent", Json::MakeObject({{"Entities", ToJson(dragged)}, {"Parent", Json()}}));
					});
			const ImGuiPayload* held = ImGui::GetDragDropPayload();
			if (held && held->IsDataType(s_AssetPayload) && !m_Page)
				if (const AssetId asset = *static_cast<const AssetId*>(held->Data);
					CanPlaceAsset(workspace, asset) && ImGui::AcceptDragDropPayload(s_AssetPayload))
					workspace.AssetToPlace = asset; // Where the viewport looks.
			ImGui::EndDragDropTarget();
		}
	}
	for (const std::function<void()>& run : std::exchange(m_Later, {}))
		run();
	if (BeginContextMenu("entity menu"))
	{
		DrawMenu(workspace);
		EndPopupMenu();
		for (const std::function<void()>& run : std::exchange(m_Later, {}))
			run();
	}
	ImGui::EndChild();
	ImGui::PopStyleVar();
	if (foot > 0)
		DrawFoot(workspace, left, right, bottom - foot, foot);
}

} // namespace Engine::Editor::Ui
