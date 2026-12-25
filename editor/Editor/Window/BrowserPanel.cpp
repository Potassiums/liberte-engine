#include "Editor/Window/BrowserPanel.h"

#include "Editor/Window/ItemBook.h"
#include "Editor/Window/PrefabParts.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Core/File.h"
#include "Engine/Math/Color.h"

#include <imgui_internal.h>

#include <algorithm>
#include <charconv>
#include <format>
#include <map>

namespace Engine::Editor::Ui
{

namespace
{

constexpr const char* s_FilePayload = "files"; // Within the browser only: folders and scenes, which are no assets.

// A name on two lines at most, broken at a blank or an underscore.
void NameIn(ImDrawList* list, ImVec2 low, float width, std::string_view name, ImU32 color, float alignment = 0)
{
	const float line = ImGui::GetTextLineHeight();
	if (TextWidth(name) <= width)
	{
		TextIn(list, low, {low.x + width, low.y + line}, name, color, alignment);
		return;
	}
	size_t fits = 0;
	for (size_t from = 1, to = name.size(); from <= to;)
	{
		const size_t middle = (from + to) / 2;
		if (TextWidth(name.substr(0, middle)) <= width)
		{
			fits = middle;
			from = middle + 1;
		}
		else
			to = middle - 1;
	}
	const auto isGap = [&](size_t at) { return name[at] == ' ' || name[at] == '_'; };
	size_t at = fits;
	while (at > fits / 2 && at > 0 && !isGap(at - 1))
		at--;
	if (at == 0 || !isGap(at - 1)) // There is none in its second half.
		at = fits;
	while (at > 0 && at < name.size() && (name[at] & 0xC0) == 0x80) // Not within a letter.
		at--;
	if (at == 0)
		at = name.size();
	TextIn(list, low, {low.x + width + Pixels(2), low.y + line}, name.substr(0, at), color, alignment);
	std::string_view rest = name.substr(at);
	while (rest.starts_with(' '))
		rest.remove_prefix(1);
	TextIn(list, {low.x, low.y + line}, {low.x + width, low.y + 2 * line}, rest, color, alignment);
}

// For folders whose name says what they hold, even while they are empty.
constexpr std::pair<std::string_view, Icon> s_KnownFolders[] = {{"Models", Icon::Cube}, {"Textures", Icon::Texture},
	{"Materials", Icon::Sphere}, {"Scenes", Icon::World}, {"Levels", Icon::World}, {"Sounds", Icon::Sound},
	{"Music", Icon::Sound}, {"Scripts", Icon::Script}, {"Animations", Icon::Animation}, {"Clips", Icon::Animation},
	{"Sprites", Icon::Picture}, {"Characters", Icon::Person}, {"Effects", Icon::Effect}, {"Fonts", Icon::Text},
	{"Vehicles", Icon::Car}, {"Cameras", Icon::Camera}, {"Engine", Icon::Gear}};

ImU32 ColorFromText(std::string_view text)
{
	uint32_t number = 0;
	if (text.size() != 7 || text[0] != '#' ||
		std::from_chars(text.data() + 1, text.data() + 7, number, 16).ptr != text.data() + 7)
		return 0;
	return IM_COL32(number >> 16 & 255, number >> 8 & 255, number & 255, 255);
}

} // namespace

// --- what there is ---

int BrowserPanel::AddFolder(Folder folder)
{
	const int index = static_cast<int>(m_Folders.size());
	if (folder.Parent >= 0 && folder.File < 0)
		m_Folders[static_cast<size_t>(folder.Parent)].Folders.push_back(index);
	m_Folders.push_back(std::move(folder));
	return index;
}

int BrowserPanel::FindFolder(std::string_view key) const
{
	const auto found = std::ranges::find(m_Folders, key, &Folder::Key);
	return found == m_Folders.end() ? -1 : static_cast<int>(found - m_Folders.begin());
}

int BrowserPanel::FolderAt(const std::string& path)
{
	if (path.empty() || path == ".")
		return 0;
	if (const int known = FindFolder("/" + path); known >= 0)
		return known;
	const size_t slash = path.rfind('/');
	const int parent = FolderAt(slash == std::string::npos ? "" : path.substr(0, slash));
	return AddFolder({.Key = "/" + path,
		.Name = path.substr(slash == std::string::npos ? 0 : slash + 1),
		.Path = path,
		.Parent = parent,
		.IsProject = true});
}

// Folders that are empty, and scenes, which are no assets.
void BrowserPanel::GatherScenes(const std::filesystem::path& root)
{
	std::error_code code;
	std::filesystem::recursive_directory_iterator at(
		root, std::filesystem::directory_options::skip_permission_denied, code);
	for (const std::filesystem::recursive_directory_iterator end; !code && at != end; at.increment(code))
	{
		std::error_code ignored;
		const bool isFolder = at->is_directory(ignored);
		if (PathToUtf8(at->path().filename()).starts_with('.') ||
			(at.depth() == 0 && isFolder && at->path().filename() == s_PluginsFolder))
		{
			if (isFolder)
				at.disable_recursion_pending();
			continue;
		}
		const std::string path = PathToUtf8(at->path().lexically_relative(root));
		if (isFolder)
			FolderAt(path);
		else if (at->path().extension() == ".scene")
		{
			const int in = FolderAt(PathToUtf8(at->path().parent_path().lexically_relative(root)));
			m_Folders[static_cast<size_t>(in)].Files.push_back(static_cast<int>(m_Files.size()));
			m_Files.push_back({.Key = "scene " + path,
				.Kind = "Scene",
				.Name = PathToUtf8(at->path().stem()),
				.Path = path,
				.In = in});
		}
	}
}

void BrowserPanel::Gather(Workspace& workspace)
{
	const Session& session = workspace.Edited;
	m_IsOld = false;
	m_Revision = session.Assets().Revision();
	const bool isOther = m_Project != session.ProjectFolder();
	m_Project = session.ProjectFolder();
	if (isOther)
		m_Unmade.reset();
	m_Folders.clear();
	m_Files.clear();
	if (session.Project())
	{
		AddFolder({.Key = "/", .Name = session.Project()->Name, .IsProject = true});
		GatherScenes(m_Project);
	}
	std::map<std::string, int> others; // What does not lie in the project, by who brings it.
	std::unordered_map<AssetId, int> wholes;
	const auto folderOf = [&](const AssetEntry& entry)
	{
		if (entry.Whole)
			if (const auto whole = wholes.find(entry.Whole); whole != wholes.end())
			{
				const int file = whole->second;
				int inside = m_Files[static_cast<size_t>(file)].Inside;
				if (inside < 0)
				{
					const File& around = m_Files[static_cast<size_t>(file)];
					inside =
						AddFolder({.Key = "in " + around.Key, .Name = around.Name, .Parent = around.In, .File = file});
					m_Files[static_cast<size_t>(file)].Inside = inside;
				}
				return inside;
			}
		if (entry.Provider.empty() && !entry.Path.empty())
			return FolderAt(PathToUtf8(PathFromUtf8(entry.Path).parent_path()));
		const std::string name = entry.Provider.empty() ? "Engine" : entry.Provider;
		auto [other, isNew] = others.emplace(name, 0);
		if (isNew)
			other->second = AddFolder({.Key = "from " + name,
				.Name = name.substr(name.rfind('/') + 1),
				.Parent = m_Folders.empty() ? -1 : 0});
		int in = other->second;
		// A provider may have folders of its own.
		const std::string path = entry.Provider.empty() ? "" : PathToUtf8(PathFromUtf8(entry.Path).parent_path());
		for (size_t at = 0; at < path.size();)
		{
			const size_t slash = std::min(path.find('/', at), path.size());
			const std::string key = std::format("from {}/{}", name, path.substr(0, slash));
			const int known = FindFolder(key);
			in = known >= 0 ? known : AddFolder({.Key = key, .Name = path.substr(at, slash - at), .Parent = in});
			at = slash + 1;
		}
		return in;
	};
	for (const AssetEntry* entry : session.Assets().All())
	{
		const int in = folderOf(*entry), index = static_cast<int>(m_Files.size());
		m_Folders[static_cast<size_t>(in)].Files.push_back(index);
		const bool isOwn = entry->Provider.empty() && !entry->Whole;
		m_Files.push_back({.Key = entry->Id.ToText(),
			.Asset = entry->Id,
			.Kind = entry->Kind,
			.Name = entry->Name,
			.Path = isOwn ? entry->Path : "",
			.In = in,
			.HasProblem = !entry->Problem.empty()});
		wholes[entry->Id] = index;
	}
	if (m_Unmade)
	{
		const int in = FolderAt(m_Unmade->Folder);
		m_Folders[static_cast<size_t>(in)].Files.push_back(static_cast<int>(m_Files.size()));
		m_Files.push_back({.Key = s_UnmadeKey, .Kind = m_Unmade->Kind, .Name = m_Unmade->Name, .In = in});
	}
	if (m_Folders.empty())
		AddFolder({.Key = "/", .Name = "Nothing"});

	// By name, as people sort: folders of a kind together, whatever their case.
	const auto lowerOf = [](std::string text)
	{
		std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return text;
	};
	std::vector<std::map<std::string, size_t>> kinds(m_Folders.size());
	for (const File& file : m_Files)
		if (m_Folders[static_cast<size_t>(file.In)].File < 0)
			for (int in = file.In; in >= 0; in = m_Folders[static_cast<size_t>(in)].Parent)
			{
				m_Folders[static_cast<size_t>(in)].Total++;
				kinds[static_cast<size_t>(in)][file.Kind]++;
			}
	for (size_t i = 0; i < m_Folders.size(); i++)
	{
		// What does not belong to the project comes after what does.
		std::ranges::stable_sort(m_Folders[i].Folders, {},
			[&](int index)
			{
				return std::pair(!m_Folders[static_cast<size_t>(index)].IsProject,
					lowerOf(m_Folders[static_cast<size_t>(index)].Name));
			});
		const auto most = std::ranges::max_element(kinds[i], {}, [](const auto& kind) { return kind.second; });
		if (most != kinds[i].end())
			m_Folders[i].MainKind = most->first;
	}

	// Where one was before, or what is left of the way there.
	if (isOther)
	{
		m_HereKey = "/";
		m_Back.clear();
		m_Ahead.clear();
		m_Selected.clear();
		m_Unfolded = {"/"};
	}
	m_Here = FindFolder(m_HereKey);
	while (m_Here < 0)
	{
		const size_t slash = m_HereKey.rfind('/');
		m_HereKey = slash == std::string::npos || slash == 0 ? m_Folders[0].Key : m_HereKey.substr(0, slash);
		m_Here = FindFolder(m_HereKey);
	}
	std::erase_if(m_Selected, [&](const std::string& key) { return !FindEntry(key); });
}

BrowserPanel::Entry BrowserPanel::FindEntry(std::string_view key) const
{
	if (const int folder = FindFolder(key); folder >= 0)
		return {true, folder};
	const auto found = std::ranges::find(m_Files, key, &File::Key);
	return found == m_Files.end() ? Entry() : Entry{false, static_cast<int>(found - m_Files.begin())};
}

const std::string& BrowserPanel::KeyOf(Entry entry) const
{
	return entry.IsFolder ? m_Folders[static_cast<size_t>(entry.Index)].Key
						  : m_Files[static_cast<size_t>(entry.Index)].Key;
}

const std::string& BrowserPanel::NameOfEntry(Entry entry) const
{
	return entry.IsFolder ? m_Folders[static_cast<size_t>(entry.Index)].Name
						  : m_Files[static_cast<size_t>(entry.Index)].Name;
}

const std::string& BrowserPanel::PathOf(Entry entry) const
{
	return entry.IsFolder ? m_Folders[static_cast<size_t>(entry.Index)].Path
						  : m_Files[static_cast<size_t>(entry.Index)].Path;
}

int BrowserPanel::IndexOfUnmade() const
{
	const auto found =
		std::ranges::find_if(m_Shown, [&](Entry entry) { return m_Unmade && KeyOf(entry) == s_UnmadeKey; });
	return found == m_Shown.end() ? -1 : static_cast<int>(found - m_Shown.begin());
}

void BrowserPanel::List(Workspace& workspace)
{
	m_Shown.clear();
	const bool isSearching = m_Search.find_first_not_of(' ') != std::string::npos,
			   isEverywhere = m_HasOnlyFavorites || m_HasOnlyRecent,
			   isFiltered = isSearching || isEverywhere || !m_Kinds.empty();
	const KnownProject* known = workspace.Known();
	const Folder& here = m_Folders[static_cast<size_t>(m_Here)];
	if (!isFiltered)
	{
		for (const int folder : here.Folders)
			m_Shown.push_back({true, folder});
		for (const int file : here.Files)
			m_Shown.push_back({false, file});
	}
	else
	{
		const auto isBelow = [&](int in)
		{
			while (in >= 0 && in != m_Here)
				in = m_Folders[static_cast<size_t>(in)].Parent;
			return in >= 0;
		};
		if (isSearching && !isEverywhere && m_Kinds.empty())
			for (size_t i = 0; i < m_Folders.size(); i++)
				if (static_cast<int>(i) != m_Here && m_Folders[i].File < 0 && isBelow(static_cast<int>(i)) &&
					HasWords(m_Folders[i].Name, m_Search))
					m_Shown.push_back({true, static_cast<int>(i)});
		for (size_t i = 0; i < m_Files.size(); i++)
		{
			const File& file = m_Files[i];
			if ((!isEverywhere && !isBelow(file.In)) || (!m_Kinds.empty() && !m_Kinds.contains(file.Kind)) ||
				(isSearching && !HasWords(file.Name + " " + file.Kind, m_Search)))
				continue;
			if (m_HasOnlyFavorites &&
				(!known || !file.Asset || std::ranges::find(known->Favorites, file.Asset) == known->Favorites.end()))
				continue;
			if (m_HasOnlyRecent && (!known || !file.Asset ||
									   std::ranges::find(known->RecentAssets, file.Asset) == known->RecentAssets.end()))
				continue;
			m_Shown.push_back({false, static_cast<int>(i)});
		}
	}
	const auto textOf = [&](Entry entry)
	{
		std::string text =
			m_Order == Order::Kind && !entry.IsFolder ? m_Files[static_cast<size_t>(entry.Index)].Kind + "\n" : "";
		text += NameOfEntry(entry);
		std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return text;
	};
	if (m_HasOnlyRecent && known) // The last one first, whatever else is wanted.
		std::ranges::stable_sort(m_Shown, {},
			[&](Entry entry)
			{
				return std::ranges::find(known->RecentAssets, m_Files[static_cast<size_t>(entry.Index)].Asset) -
					   known->RecentAssets.begin();
			});
	else
		std::ranges::stable_sort(m_Shown,
			[&](Entry a, Entry b)
			{
				if (a.IsFolder != b.IsFolder)
					return a.IsFolder;
				if (a.IsFolder && !isFiltered && !m_IsDown)
					return false; // They are in order already, the project's own before the others.
				return m_IsDown ? textOf(b) < textOf(a) : textOf(a) < textOf(b);
			});
}

void BrowserPanel::Go(int folder, bool isRemembered)
{
	if (folder < 0)
		return;
	const std::string& key = m_Folders[static_cast<size_t>(folder)].Key;
	if (isRemembered && key != m_HereKey)
	{
		m_Back.push_back(m_HereKey);
		if (m_Back.size() > 100)
			m_Back.erase(m_Back.begin());
		m_Ahead.clear();
	}
	m_Here = folder;
	m_HereKey = key;
	for (int up = m_Folders[static_cast<size_t>(folder)].Parent; up >= 0;
		up = m_Folders[static_cast<size_t>(up)].Parent)
		m_Unfolded.insert(m_Folders[static_cast<size_t>(up)].Key);
	m_WantsTreeToReveal = m_WantsTop = true;
}

void BrowserPanel::GoBack(std::vector<std::string>& from, std::vector<std::string>& to)
{
	while (!from.empty())
	{
		const int folder = FindFolder(from.back());
		from.pop_back();
		if (folder < 0)
			continue; // It is gone.
		to.push_back(m_HereKey);
		Go(folder, false);
		return;
	}
}

void BrowserPanel::ShowEntry(const std::string& key)
{
	const Entry entry = FindEntry(key);
	if (!entry)
		return;
	m_Search.clear();
	m_Kinds.clear();
	m_HasOnlyFavorites = m_HasOnlyRecent = false;
	Go(entry.IsFolder ? m_Folders[static_cast<size_t>(entry.Index)].Parent
					  : m_Files[static_cast<size_t>(entry.Index)].In);
	m_WantsToReveal = true;
}

void BrowserPanel::Update(Workspace& workspace)
{
	m_IsOld |= m_Revision != workspace.Edited.Assets().Revision() || m_Project != workspace.Edited.ProjectFolder();
	if (!workspace.DroppedFiles.empty())
		Import(workspace, std::exchange(workspace.DroppedFiles, {}));
	if (m_IsOld && (workspace.AssetToShow || m_Folders.empty()))
		Gather(workspace);
	if (const AssetId asset = std::exchange(workspace.AssetToShow, {}))
	{
		ShowEntry(asset.ToText());
		SelectKeys(workspace, {asset.ToText()});
	}
}

// --- drawing ---

FolderLook BrowserPanel::LookOfFolder(Workspace& workspace, const Folder& folder) const
{
	FolderLook look;
	const auto known = std::ranges::find(s_KnownFolders, folder.Name, &std::pair<std::string_view, Icon>::first);
	if (folder.Parent >= 0)
		look.Mark = known != std::end(s_KnownFolders) ? known->second
					: folder.MainKind.empty()         ? Icon::None
													  : IconOfAsset(folder.MainKind);
	// What the user gave it counts more.
	if (KnownProject* project = folder.IsProject ? workspace.Known() : nullptr)
		if (const auto mark = std::ranges::find(project->Marks, folder.Path, &FolderMark::Folder);
			mark != project->Marks.end() && !folder.Path.empty())
		{
			if (!mark->Icon.empty())
				look.Mark = FindIcon(mark->Icon);
			look.Color = ColorFromText(mark->Color);
		}
	return look;
}

void BrowserPanel::DrawTop(Workspace& workspace)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x + Pixels(8), right = window->InnerRect.Max.x - Pixels(8);
	ImGui::SetCursorScreenPos({left, ImGui::GetCursorScreenPos().y + Pixels(6)});
	if (Button("##back", Icon::Back, {.IsEnabled = !m_Back.empty(), .Width = Pixels(26)}, "Back"))
		GoBack(m_Back, m_Ahead);
	ImGui::SameLine(0, Pixels(2));
	if (Button("##ahead", Icon::Forward, {.IsEnabled = !m_Ahead.empty(), .Width = Pixels(26)}, "Forward"))
		GoBack(m_Ahead, m_Back);
	ImGui::SameLine(0, Pixels(6));

	// Where one is, each part of it to be clicked. The first ones give way where there is no room.
	const float tools = Pixels(170), end = right - tools;
	const ImVec2 at = ImGui::GetCursorScreenPos();
	ImDrawList* list = window->DrawList;
	if (end > at.x)
	{
		list->AddRectFilled(at, {end, at.y + FieldHeight()}, s_Colors.Well, Pixels(3));
		list->AddRect(at, {end, at.y + FieldHeight()}, s_Colors.Edge, Pixels(3));
	}
	std::vector<int> trail;
	for (int up = m_Here; up >= 0; up = m_Folders[static_cast<size_t>(up)].Parent)
		trail.insert(trail.begin(), up);
	const auto widthOf = [&](int folder) { return TextWidth(m_Folders[static_cast<size_t>(folder)].Name); };
	float total = 0;
	for (const int folder : trail)
		total += widthOf(folder) + Pixels(28);
	size_t from = 0;
	for (; from + 1 < trail.size() && total > end - at.x - Pixels(16); from++)
		total -= widthOf(trail[from]) + Pixels(28);
	float x = at.x + Pixels(4);
	int to = -1;
	list->PushClipRect(at, {end - Pixels(2), at.y + FieldHeight()}, true);
	for (size_t i = from; i < trail.size(); i++)
	{
		if (i > 0)
		{
			DrawIcon(list, Icon::Right, {x, at.y + std::floor((FieldHeight() - Pixels(10)) / 2)}, Pixels(10),
				s_Colors.Faint);
			x += Pixels(12);
		}
		ImGui::SetCursorScreenPos({x, at.y});
		if (Button(std::format("{}##way {}", m_Folders[static_cast<size_t>(trail[i])].Name, i).c_str(), Icon::None))
			to = trail[i];
		x = ImGui::GetItemRectMax().x;
	}
	list->PopClipRect();

	Preferences& settings = workspace.Settings();
	ImGui::SetCursorScreenPos({end + Pixels(10), at.y});
	ImGui::BeginDisabled(!settings.HasTiles);
	double size = settings.TileSize;
	if (NumberField(
			"##tile size", size, {.Low = 48, .High = 256, .Step = 1, .IsWhole = true}, tools - Pixels(10) - Pixels(62)))
		settings.TileSize = static_cast<float>(size);
	Hint("How large the tiles are (Ctrl and the wheel)");
	ImGui::EndDisabled();
	ImGui::SetCursorScreenPos({right - Pixels(56), at.y});
	if (Button("##tiles", Icon::Tiles, {.IsOn = settings.HasTiles, .Width = Pixels(27), .IconSize = 14}, "Tiles"))
		settings.HasTiles = true;
	ImGui::SameLine(0, Pixels(2));
	if (Button("##list", Icon::List, {.IsOn = !settings.HasTiles, .Width = Pixels(27), .IconSize = 14}, "A list"))
		settings.HasTiles = false;
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, at.y + FieldHeight() + Pixels(6)});
	Go(to);
}

void BrowserPanel::DrawTreeRow(Workspace& workspace, int index, int depth)
{
	const Folder& folder = m_Folders[static_cast<size_t>(index)];
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float height = Pixels(24), left = window->InnerRect.Min.x, right = window->InnerRect.Max.x;
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y), end(right, at.y + height);
	const bool isOpen = m_Unfolded.contains(folder.Key), isHere = index == m_Here, isNamed = IsNamed(folder.Key, true);
	if (m_WantsTreeToReveal && isHere)
	{
		m_WantsTreeToReveal = false;
		if (at.y < window->InnerRect.Min.y || end.y > window->InnerRect.Max.y)
			ImGui::SetScrollY(std::max(
				0.0f, at.y - window->InnerRect.Min.y + ImGui::GetScrollY() - window->InnerRect.GetHeight() / 2));
	}
	if (end.y >= window->ClipRect.Min.y && at.y <= window->ClipRect.Max.y)
	{
		ImGui::PushID(folder.Key.c_str());
		const float size = Pixels(15), indent = left + Pixels(4) + float(depth) * Pixels(13), x = indent + Pixels(17);
		if (isHere)
			DrawSelectedRow(list, at, end, m_IsTreeInUse);
		else if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(at, end))
			list->AddRectFilled(at, end, s_Colors.Hover);
		const auto fold = [&]
		{
			if (!m_Unfolded.erase(folder.Key))
				m_Unfolded.insert(folder.Key);
		};
		ImGui::SetCursorScreenPos({x, at.y});
		ImGui::InvisibleButton("folder", {isNamed ? Pixels(20) : std::max(1.0f, right - x), height},
			ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
		NameItem(ImGui::GetItemID(), folder.Name.c_str());
		if (ImGui::IsItemHovered())
		{
			if (ImGui::IsMouseClicked(0))
				m_Later.push_back([this, index] { Go(index); });
			if (ImGui::IsMouseDoubleClicked(0) && !folder.Folders.empty())
				fold();
			if (ImGui::IsMouseReleased(1))
			{
				m_MenuKeys = {folder.Key};
				m_WantsMenu = m_IsMenuOfTree = true;
			}
		}
		AcceptFiles(workspace, index);
		if (!folder.Folders.empty())
		{
			ImGui::SetCursorScreenPos({indent, at.y});
			if (ImGui::InvisibleButton("fold", {Pixels(16), height}))
				fold();
			DrawIcon(list, isOpen ? Icon::Down : Icon::Right,
				{indent + Pixels(3), at.y + std::floor((height - Pixels(10)) / 2)}, Pixels(10), s_Colors.Dim);
		}
		FolderLook look = LookOfFolder(workspace, folder);
		look.IsOpen = isOpen && !folder.Folders.empty();
		DrawFolder(list, {x, at.y + std::floor((height - size) / 2)}, size, look);
		const std::string count = std::to_string(folder.Total);
		const float room = right - x > Pixels(130) ? TextWidth(count) + Pixels(6) : 0;
		if (room > 0)
			TextIn(list, {right - Pixels(6) - room, at.y}, {right - Pixels(6), end.y}, count,
				isHere ? s_Colors.Text : s_Colors.Faint, 1);
		if (isNamed)
			DrawNameField(
				workspace, {x + Pixels(20), at.y + std::floor((height - FieldHeight()) / 2)}, right - x - Pixels(24));
		else
			TextIn(list, {x + Pixels(21), at.y}, {right - Pixels(10) - room, end.y}, folder.Name,
				isHere ? s_Colors.Bright : s_Colors.Text);
		ImGui::PopID();
	}
	ImGui::SetCursorScreenPos(at);
	ImGui::Dummy({1, height});
	if (isOpen)
		for (const int below : folder.Folders)
			DrawTreeRow(workspace, below, depth + 1);
}

void BrowserPanel::DrawTree(Workspace& workspace, float width)
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_Colors.Side);
	ImGui::BeginChild("folders", {width, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	m_IsTreeInUse = ImGui::IsWindowFocused();
	DrawTreeRow(workspace, 0, 0);
	ImGui::EndChild();
	ImGui::PopStyleColor();
}

void BrowserPanel::DrawFilters(Workspace&)
{
	const float right = ImGui::GetCurrentWindow()->InnerRect.Max.x - Pixels(8),
				room = right - ImGui::GetCursorScreenPos().x;
	const bool hasWords = room >= Pixels(250);
	const size_t count = m_Kinds.size();
	SearchField("search files", std::format("Search {}...", m_Folders[static_cast<size_t>(m_Here)].Name).c_str(),
		m_Search, std::clamp(room - Pixels(hasWords ? 174.0f : 112.0f), Pixels(60), Pixels(420)));
	ImGui::SameLine(0, Pixels(6));
	const std::string name = !hasWords    ? ""
							 : count == 0 ? "Filters"
										  : std::format("{} {}", count, count == 1 ? "filter" : "filters");
	if (Button((name + "###filters").c_str(), Icon::Filter, {.IsOn = count > 0, .IsFlat = false, .Opens = true},
			"Show only some kinds"))
		ImGui::OpenPopup("filters");
	const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
	std::map<std::string, size_t> kinds;
	for (const File& file : m_Files)
		kinds[file.Kind]++;
	if (BeginPopupMenu("filters", {low.x, high.y + Pixels(2)}))
	{
		ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
		if (MenuItem("All Kinds", Icon::Layers, nullptr, m_Kinds.empty()))
			m_Kinds.clear();
		ImGui::Separator();
		for (const auto& [kind, many] : kinds)
			if (MenuItem(
					WordsOf(kind).c_str(), IconOfAsset(kind), std::to_string(many).c_str(), m_Kinds.contains(kind)) &&
				!m_Kinds.erase(kind))
				m_Kinds.insert(kind);
		ImGui::PopItemFlag();
		EndPopupMenu();
	}
	ImGui::SetCursorScreenPos({high.x + Pixels(6), low.y});
	if (Button("##favourites", Icon::Star,
			{.IsOn = m_HasOnlyFavorites, .Width = Pixels(27), .IconColor = m_HasOnlyFavorites ? s_Colors.Warning : 0},
			"Only favourites, from everywhere"))
	{
		m_HasOnlyFavorites = !m_HasOnlyFavorites;
		m_HasOnlyRecent = false;
	}
	ImGui::SameLine(0, Pixels(2));
	if (Button("##recent", Icon::Clock, {.IsOn = m_HasOnlyRecent, .Width = Pixels(27)},
			"Only what was used lately, from everywhere"))
	{
		m_HasOnlyRecent = !m_HasOnlyRecent;
		m_HasOnlyFavorites = false;
	}
	// The filters that are on, each to be taken off again.
	std::string off;
	for (const auto& [kind, many] : kinds)
	{
		if (!m_Kinds.contains(kind))
			continue;
		ImGui::SameLine(0, Pixels(6));
		if (ImGui::GetCursorScreenPos().x + TextWidth(WordsOf(kind)) + Pixels(48) > right)
			break;
		if (Button((WordsOf(kind) + "##chip").c_str(), IconOfAsset(kind),
				{.IsFlat = false, .IconSize = 14, .IconColor = ColorOfAsset(kind)}, "Take this filter off"))
			off = kind;
	}
	m_Kinds.erase(off);
}

void BrowserPanel::DrawFacts(const Workspace& workspace, const File& file) const
{
	if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_DelayNormal))
		return;
	const AssetEntry* entry = workspace.Edited.Assets().Find(file.Asset);
	std::string text = std::format("{}\n{}", file.Name, WordsOf(file.Kind));
	if (!file.Path.empty())
		text += "\n" + file.Path;
	if (file.Inside >= 0)
		text += std::format(
			"\n{} parts; a double click shows them", m_Folders[static_cast<size_t>(file.Inside)].Files.size());
	if (entry && !entry->Problem.empty())
		text += "\n" + entry->Problem;
	Hint(text);
}

void BrowserPanel::Behave(Workspace& workspace, size_t index)
{
	const Entry entry = m_Shown[index];
	const std::string& key = KeyOf(entry);
	if (key == s_UnmadeKey)
		return; // There is nothing yet to be done with it.
	const bool isHovered = ImGui::IsItemHovered();
	if (isHovered && ImGui::IsMouseDoubleClicked(0) && !ImGui::GetIO().KeyMods)
	{
		m_Later.push_back([this, &workspace, entry] { OpenEntry(workspace, entry); });
		return;
	}
	// On release, so that several can be dragged; and what is dragged is not shown in the Details, where it may go.
	if (isHovered && ImGui::IsMouseReleased(0) && ImGui::IsItemDeactivated() && !ImGui::GetDragDropPayload())
		Pick(workspace, index);
	if (isHovered && ImGui::IsMouseReleased(1))
	{
		if (!IsSelected(key))
			Pick(workspace, index);
		m_MenuKeys = m_Selected;
		m_WantsMenu = true;
		m_IsMenuOfTree = false;
	}
	if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoDisableHover))
	{
		if (!IsSelected(key))
			m_Selected = {key};
		workspace.DraggedAssets.clear();
		for (const std::string& chosen : m_Selected)
			if (const Entry other = FindEntry(chosen); other && !other.IsFolder)
				if (const AssetId asset = m_Files[static_cast<size_t>(other.Index)].Asset)
					workspace.DraggedAssets.push_back(asset);
		const File* file = entry.IsFolder ? nullptr : &m_Files[static_cast<size_t>(entry.Index)];
		if (file && file->Asset)
			ImGui::SetDragDropPayload(s_AssetPayload, &file->Asset, sizeof(file->Asset));
		else
			ImGui::SetDragDropPayload(s_FilePayload, nullptr, 0);
		const float glyph = Pixels(16);
		const ImVec2 at = ImGui::GetCursorScreenPos();
		DrawIcon(ImGui::GetWindowDrawList(), file ? IconOfAsset(file->Kind) : Icon::Folder, at, glyph, s_Colors.Text);
		ImGui::SetCursorScreenPos({at.x + glyph + Pixels(6), at.y});
		ImGui::TextUnformatted(
			m_Selected.size() > 1 ? std::format("{} files", m_Selected.size()).c_str() : NameOfEntry(entry).c_str());
		ImGui::EndDragDropSource();
	}
	if (entry.IsFolder)
		AcceptFiles(workspace, entry.Index);
	else if (m_NamedKey.empty())
		DrawFacts(workspace, m_Files[static_cast<size_t>(entry.Index)]);
}

void BrowserPanel::AcceptThings(Workspace& workspace, int index)
{
	const Folder& folder = m_Folders[static_cast<size_t>(index)];
	if (!folder.IsProject || !workspace.IsEditing() || !ImGui::BeginDragDropTarget())
		return;
	if (ImGui::AcceptDragDropPayload(s_EntityPayload))
		m_Later.push_back(
			[&workspace, things = workspace.Dragged, to = folder.Path]
			{
				for (const EntityId thing : things)
					MakePrefab(workspace, thing, to);
			});
	ImGui::EndDragDropTarget();
}

void BrowserPanel::AcceptFiles(Workspace& workspace, int index)
{
	AcceptThings(workspace, index);
	const Folder& folder = m_Folders[static_cast<size_t>(index)];
	const ImGuiPayload* held = ImGui::GetDragDropPayload();
	if (!held || !folder.IsProject || m_Selected.empty() ||
		(!held->IsDataType(s_AssetPayload) && !held->IsDataType(s_FilePayload)))
		return;
	// Only what is a file of the project, and only elsewhere.
	const bool canGo = std::ranges::all_of(m_Selected,
		[&](const std::string& key)
		{
			const Entry entry = FindEntry(key);
			return entry && !PathOf(entry).empty() && !(entry == Entry{true, index}) &&
				   (!entry.IsFolder || !folder.Key.starts_with(key + "/"));
		});
	if (!canGo || !ImGui::BeginDragDropTarget())
		return;
	if (ImGui::AcceptDragDropPayload(held->DataType))
		m_Later.push_back(
			[this, &workspace, keys = m_Selected, to = folder.Path] { PutInto(workspace, keys, to, true); });
	ImGui::EndDragDropTarget();
}

void BrowserPanel::DrawTile(Workspace& workspace, size_t index, ImVec2 at, float side)
{
	const Entry entry = m_Shown[index];
	const std::string& key = KeyOf(entry);
	const std::string& name = NameOfEntry(entry);
	const bool isNamed = IsNamed(key, false), isSelected = IsSelected(key);
	ImDrawList* list = ImGui::GetWindowDrawList();
	// A square: two lines for the name below, its picture in what is left.
	const float line = ImGui::GetTextLineHeight(), high = side - 2 * line - Pixels(6), radius = Pixels(4);
	const ImVec2 middle(at.x + side, at.y + high), end(at.x + side, at.y + side);
	const float field = middle.y + std::floor((side - high - FieldHeight()) / 2);
	ImGui::SetCursorScreenPos(at);
	ImGui::PushID(key.c_str());
	ImGui::InvisibleButton("tile", {side, isNamed ? field - at.y : side},
		ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
	NameItem(ImGui::GetItemID(), name.c_str());
	const bool isHovered = ImGui::IsItemHovered(), isInUse = ImGui::IsWindowFocused();
	const ImU32 body = isSelected  ? isInUse ? s_Colors.Selected : s_Colors.SelectedDim
					   : isHovered ? s_Colors.HeaderHot
								   : s_Colors.Tile;
	const ImU32 ink = isSelected || isHovered ? s_Colors.Bright : s_Colors.Text;
	if (entry.IsFolder)
	{
		if (isSelected || isHovered)
			list->AddRectFilled(at, end, isSelected ? body : s_Colors.Hover, radius);
		// The folder and its name together in the middle.
		const float room = side - Pixels(10), size = high * 0.96f, tall = size * 0.6f, gap = Pixels(8);
		const float lines = TextWidth(name) <= room ? 1.0f : 2.0f,
					top = std::floor(at.y + (side - tall - gap - lines * line) / 2);
		FolderLook look = LookOfFolder(workspace, m_Folders[static_cast<size_t>(entry.Index)]);
		look.Light = isHovered || isSelected ? 0.18f : 0;
		DrawFolder(list, {std::floor(at.x + (side - size) / 2), std::floor(top - size * 0.2f)}, size, look);
		if (!isNamed)
			NameIn(list, {at.x + Pixels(5), top + tall + gap}, room, name, ink, 0.5f);
	}
	else
	{
		const File& file = m_Files[static_cast<size_t>(entry.Index)];
		const ImU32 color = ColorOfAsset(file.Kind);
		list->AddRectFilled({at.x, middle.y}, end, body, radius, ImDrawFlags_RoundBottom);
		list->AddRectFilled(at, middle, s_Colors.Well, radius, ImDrawFlags_RoundTop);
		const float size = std::floor(high * 0.46f);
		DrawIcon(list, file.HasProblem ? Icon::Warning : IconOfAsset(file.Kind),
			{std::floor(at.x + (side - size) / 2), std::floor(at.y + (high - size) / 2)}, size,
			file.HasProblem ? Fade(s_Colors.Warning, 0.7f) : Mixed(color, s_Colors.Text, 0.25f));
		list->AddRectFilled({at.x, middle.y - Pixels(2)}, middle, Mixed(color, s_Colors.Well, 0.35f));
		if (!isSelected)
			list->AddRect(at, end, isHovered ? s_Colors.EdgeHot : s_Colors.Edge, radius);
		const KnownProject* known = workspace.Known();
		if (known && file.Asset && std::ranges::find(known->Favorites, file.Asset) != known->Favorites.end())
			DrawIcon(list, Icon::Star, {middle.x - Pixels(18), at.y + Pixels(4)}, Pixels(14), s_Colors.Warning);
		if (file.Inside >= 0) // There is more in it.
			DrawIcon(list, Icon::Layers, {at.x + Pixels(4), middle.y - Pixels(20)}, Pixels(13), s_Colors.Faint);
	}
	if (m_IsCut && std::ranges::find(m_Cut, key) != m_Cut.end())
		list->AddRectFilled(at, end, Fade(s_Colors.Panel, 0.55f), radius);
	if (isSelected)
		list->AddRect(at, end, s_Colors.AccentHot, radius);
	if (!entry.IsFolder && !isNamed)
		NameIn(list, {at.x + Pixels(5), middle.y + Pixels(2)}, side - Pixels(9), name, ink);
	Behave(workspace, index);
	if (isNamed)
		DrawNameField(workspace, {at.x + Pixels(3), field}, side - Pixels(6));
	ImGui::PopID();
}

void BrowserPanel::DrawTiles(Workspace& workspace)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float side = Pixels(workspace.Settings().TileSize + 28), gap = Pixels(8), high = side + gap;
	const float left = window->InnerRect.Min.x + Pixels(8), room = window->InnerRect.GetWidth() - Pixels(16);
	const int count = static_cast<int>(m_Shown.size()),
			  across = std::max(1, static_cast<int>((room + gap) / (side + gap)));
	ReadKeys(workspace, across);
	const float top = ImGui::GetCursorPosY() + Pixels(4), seen = window->InnerRect.GetHeight();
	if (m_WantsToReveal && !m_Selected.empty())
	{
		const auto found =
			std::ranges::find_if(m_Shown, [&](Entry entry) { return KeyOf(entry) == m_Selected.back(); });
		if (found != m_Shown.end())
		{
			const float y = top + float((found - m_Shown.begin()) / across) * high;
			if (y < ImGui::GetScrollY())
				ImGui::SetScrollY(y - Pixels(4));
			else if (y + high > ImGui::GetScrollY() + seen)
				ImGui::SetScrollY(y + high - seen);
			m_WantsToReveal = false;
		}
	}
	ImGui::SetCursorPosY(top);
	ImGuiListClipper clipper;
	clipper.Begin((count + across - 1) / across, high);
	if (const int named = IndexOfUnmade(); named >= 0)
		clipper.IncludeItemByIndex(named / across); // What is typed there would be lost out of sight.
	while (clipper.Step())
		for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++)
		{
			const float y = ImGui::GetCursorScreenPos().y;
			for (int i = row * across; i < std::min(count, (row + 1) * across); i++)
				DrawTile(workspace, static_cast<size_t>(i), {left + float(i % across) * (side + gap), y}, side);
			ImGui::SetCursorScreenPos({left, y});
			ImGui::Dummy({1, high});
		}
	clipper.End();
	if (count % across == 0)
		ImGui::Dummy({1, Pixels(36)}); // Somewhere to click beside them all.
}

void BrowserPanel::DrawList(Workspace& workspace)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x, height = RowHeight(),
				glyph = Pixels(16);
	const float kindAt = left + std::floor((right - left) * 0.42f), pathAt = left + std::floor((right - left) * 0.6f);
	ReadKeys(workspace, 1);
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(m_Shown.size()), height);
	if (const int named = IndexOfUnmade(); named >= 0)
		clipper.IncludeItemByIndex(named);
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
		{
			const Entry entry = m_Shown[static_cast<size_t>(i)];
			const std::string& key = KeyOf(entry);
			const bool isNamed = IsNamed(key, false), isSelected = IsSelected(key);
			const ImVec2 at(left, ImGui::GetCursorScreenPos().y), end(right, at.y + height);
			ImGui::SetCursorScreenPos(at);
			ImGui::PushID(key.c_str());
			ImGui::InvisibleButton("row", {isNamed ? Pixels(28) : right - left, height},
				ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
			NameItem(ImGui::GetItemID(), NameOfEntry(entry).c_str());
			const bool isHovered = ImGui::IsItemHovered();
			if (isSelected)
				DrawSelectedRow(list, at, end, ImGui::IsWindowFocused(), key == m_Selected.back());
			else if (isHovered)
				list->AddRectFilled(at, end, s_Colors.Hover);
			const ImU32 quiet = isSelected ? s_Colors.Text : s_Colors.Dim;
			const ImVec2 icon(at.x + Pixels(8), at.y + std::floor((height - glyph) / 2));
			if (entry.IsFolder)
			{
				const Folder& folder = m_Folders[static_cast<size_t>(entry.Index)];
				DrawFolder(list, icon, glyph, LookOfFolder(workspace, folder));
				TextIn(list, {kindAt, at.y}, {pathAt - Pixels(8), end.y},
					std::format("{} {}", folder.Total, folder.Total == 1 ? "file" : "files"), quiet);
			}
			else
			{
				const File& file = m_Files[static_cast<size_t>(entry.Index)];
				DrawIcon(list, IconOfAsset(file.Kind), icon, glyph, ColorOfAsset(file.Kind));
				TextIn(list, {kindAt, at.y}, {pathAt - Pixels(8), end.y}, WordsOf(file.Kind), quiet);
				TextIn(list, {pathAt, at.y}, {right - Pixels(8), end.y}, file.Path, quiet);
			}
			if (!isNamed)
				TextIn(list, {at.x + Pixels(32), at.y}, {kindAt - Pixels(8), end.y}, NameOfEntry(entry),
					isSelected || isHovered ? s_Colors.Bright : s_Colors.Text);
			Behave(workspace, static_cast<size_t>(i));
			if (isNamed)
				DrawNameField(workspace, {at.x + Pixels(28), at.y}, kindAt - at.x - Pixels(36));
			ImGui::PopID();
			ImGui::SetCursorScreenPos(at);
			ImGui::Dummy({1, height});
		}
	clipper.End();
	ImGui::Dummy({1, 2 * height}); // As below the tiles.
}

void BrowserPanel::ReadKeys(Workspace& workspace, int across)
{
	if (!ImGui::IsWindowFocused() || ImGui::GetIO().WantTextInput)
		return;
	const ImGuiIO& io = ImGui::GetIO();
	if (!io.KeyMods && ImGui::IsKeyPressed(ImGuiKey_Backspace))
		m_Later.push_back([this] { Go(m_Folders[static_cast<size_t>(m_Here)].Parent); });
	const int count = static_cast<int>(m_Shown.size());
	if (count == 0)
		return;
	const auto found = std::ranges::find_if(
		m_Shown, [&](Entry entry) { return !m_Selected.empty() && KeyOf(entry) == m_Selected.back(); });
	const int now = found == m_Shown.end() ? -1 : static_cast<int>(found - m_Shown.begin());
	int to = now;
	if (ImGui::IsKeyPressed(ImGuiKey_RightArrow))
		to++;
	if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
		to--;
	if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
		to += now < 0 ? 1 : across;
	if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
		to -= across;
	if (ImGui::IsKeyPressed(ImGuiKey_Home))
		to = 0;
	if (ImGui::IsKeyPressed(ImGuiKey_End))
		to = count - 1;
	if (to != now && !io.KeyCtrl)
	{
		Pick(workspace, static_cast<size_t>(std::clamp(to, 0, count - 1)));
		m_WantsToReveal = true;
	}
	if (!io.KeyMods && now >= 0 &&
		(ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)))
		m_Later.push_back(
			[this, &workspace, entry = m_Shown[static_cast<size_t>(now)]] { OpenEntry(workspace, entry); });
}

void BrowserPanel::DrawFoot(Workspace&, float left, float right, float y, float height)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const size_t count = m_Shown.size();
	std::string text = std::format("{} {}", count, count == 1 ? "thing" : "things");
	if (m_Selected.size() == 1)
	{
		const Entry entry = FindEntry(m_Selected[0]);
		text += "    " + (PathOf(entry).empty() ? NameOfEntry(entry) : PathOf(entry));
	}
	else if (!m_Selected.empty())
		text += std::format(" ({} selected)", m_Selected.size());
	TextIn(list, {left, y}, {right - Pixels(96), y + height}, text, s_Colors.Dim);
	ImGui::SetCursorScreenPos({right - Pixels(88), y});
	if (Button(m_Order == Order::Name ? "Name###sort" : "Type###sort", m_IsDown ? Icon::Up : Icon::Down,
			{.Width = Pixels(80), .IconSize = 11, .IconColor = s_Colors.Dim}, "How they are sorted"))
		ImGui::OpenPopup("sort");
	if (BeginContextMenu("sort"))
	{
		if (MenuItem("Name", Icon::None, nullptr, m_Order == Order::Name))
			m_Order = Order::Name;
		if (MenuItem("Type", Icon::None, nullptr, m_Order == Order::Kind))
			m_Order = Order::Kind;
		ImGui::Separator();
		if (MenuItem("From A to Z", Icon::None, nullptr, !m_IsDown))
			m_IsDown = false;
		if (MenuItem("From Z to A", Icon::None, nullptr, m_IsDown))
			m_IsDown = true;
		EndPopupMenu();
	}
}

void BrowserPanel::Draw(Workspace& workspace)
{
	if (m_IsOld)
		Gather(workspace);
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x, bottom = window->InnerRect.Max.y;
	Preferences& settings = workspace.Settings();
	DrawTop(workspace);

	const float width = std::floor(std::min(Pixels(settings.FoldersWidth), (right - left) * 0.6f)),
				top = ImGui::GetCursorScreenPos().y;
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	DrawTree(workspace, width);
	ImGui::SetCursorScreenPos({left + width - Pixels(2), top});
	ImGui::InvisibleButton("folders' width", {Pixels(5), std::max(1.0f, bottom - top)});
	if (ImGui::IsItemHovered() || ImGui::IsItemActive())
	{
		ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
		window->DrawList->AddRectFilled({left + width, top}, {left + width + 1, bottom}, s_Colors.Accent);
	}
	if (ImGui::IsItemActive())
		settings.FoldersWidth = std::clamp((ImGui::GetIO().MousePos.x - left) / ThemeScale(), 80.0f, 800.0f);

	const float x = left + width + Pixels(8), entries = top + FieldHeight() + Pixels(6);
	const float foot = bottom - entries >= Pixels(60) ? Pixels(24) : 0;
	ImGui::SetCursorScreenPos({x, top});
	DrawFilters(workspace);
	List(workspace);
	ImGui::SetCursorScreenPos({left + width + 1, entries});
	ImGui::BeginChild("files",
		{std::max(Pixels(20), right - left - width - 1), std::max(Pixels(20), bottom - entries - foot)}, 0,
		ImGuiWindowFlags_NoNavInputs);
	if (ImGui::IsWindowHovered() && ImGui::GetIO().KeyCtrl && ImGui::GetIO().MouseWheel != 0)
	{
		settings.TileSize = std::clamp(settings.TileSize + ImGui::GetIO().MouseWheel * 12, 48.0f, 256.0f);
		ImGui::SetScrollY(ImGui::GetScrollY());
	}
	if (std::exchange(m_WantsTop, false) && !m_WantsToReveal)
		ImGui::SetScrollY(0);
	if (m_Shown.empty())
	{
		const bool isFiltered = m_Search.find_first_not_of(' ') != std::string::npos || !m_Kinds.empty();
		if (isFiltered)
			EmptyNote(Icon::Search, "Nothing fits", "Try fewer letters, or all kinds");
		else if (m_HasOnlyFavorites || m_HasOnlyRecent)
			EmptyNote(m_HasOnlyFavorites ? Icon::Star : Icon::Clock,
				m_HasOnlyFavorites ? "No favourites yet" : "Nothing was used yet");
		else if (m_Folders[static_cast<size_t>(m_Here)].IsProject)
			EmptyNote(Icon::Folder, "Nothing in this folder",
				"Drop files here to bring them into the project, or right-click");
		else
			EmptyNote(Icon::Folder, "Nothing in this folder");
		ReadKeys(workspace, 1);
	}
	else if (settings.HasTiles)
		DrawTiles(workspace);
	else
		DrawList(workspace);
	if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered())
	{
		if (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1))
			SelectKeys(workspace, {});
		m_WantsEmptyMenu |= ImGui::IsMouseReleased(1);
	}
	ImGui::EndChild();
	AcceptThings(workspace, m_Here);
	ImGui::PopStyleVar();
	// Whoever went to another folder has left the field, as with a click beside it.
	if (!std::exchange(m_IsNameDrawn, false) && m_Unmade && !m_IsNamingNew)
		MakeUnmade(workspace, false);
	ReadDeedKeys(workspace);
	if (std::exchange(m_WantsMenu, false))
		ImGui::OpenPopup("file menu");
	if (std::exchange(m_WantsEmptyMenu, false))
		ImGui::OpenPopup("empty menu");
	DrawEntryMenu(workspace);
	DrawEmptyMenu(workspace);
	if (foot > 0)
		DrawFoot(workspace, x, right, bottom - foot, foot);
	for (const std::function<void()>& run : std::exchange(m_Later, {}))
		run();
	DrawDeleteQuestion(workspace);
}

} // namespace Engine::Editor::Ui
