// What is done with files in the Content Browser: selecting, opening, naming, moving, copying and deleting them.
#include "Editor/Window/BrowserPanel.h"
#include "Editor/Window/CreateMenu.h"
#include "Editor/Window/ScriptEditorMenu.h"
#include "Editor/Window/SoundPlayer.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Core/File.h"
#include "Engine/World/Prefab.h"

#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

struct DeedText
{
	const char* Name;
	Icon Look;
	ImGuiKeyChord Keys;
};
// In the order of Deed.
constexpr DeedText s_Deeds[] = {
	{"New Folder", Icon::Folder, ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_N},
	{"Cut", Icon::Cut, ImGuiMod_Ctrl | ImGuiKey_X},
	{"Copy", Icon::Copy, ImGuiMod_Ctrl | ImGuiKey_C},
	{"Paste", Icon::Paste, ImGuiMod_Ctrl | ImGuiKey_V},
	{"Duplicate", Icon::Duplicate, ImGuiMod_Ctrl | ImGuiKey_D},
	{"Rename", Icon::Rename, ImGuiKey_F2},
	{"Delete", Icon::Trash, ImGuiKey_Delete},
};

// What a folder can be given.
constexpr std::pair<Icon, const char*> s_Marks[] = {{Icon::None, "As It Comes"}, {Icon::Cube, "Cube"},
	{Icon::Map, "Map"}, {Icon::World, "Mountains"}, {Icon::Person, "Person"}, {Icon::Target, "Target"},
	{Icon::Car, "Car"}, {Icon::Effect, "Sparkle"}, {Icon::Drop, "Drop"}, {Icon::Texture, "Squares"},
	{Icon::Picture, "Picture"}, {Icon::Animation, "Runner"}, {Icon::Sound, "Loudspeaker"}, {Icon::Film, "Film"},
	{Icon::Camera, "Camera"}, {Icon::Light, "Light Bulb"}, {Icon::Script, "Brackets"}, {Icon::Table, "Table"},
	{Icon::Text, "Text"}, {Icon::Nodes, "Nodes"}, {Icon::Layers, "Layers"}, {Icon::Gear, "Gear"}, {Icon::Star, "Star"},
	{Icon::Lock, "Lock"}, {Icon::Pin, "Pin"}, {Icon::Sun, "Sun"}, {Icon::Moon, "Moon"}, {Icon::Cloud, "Cloud"}};
// Of one lightness with the grey, so that none shouts and the icon can be read on each.
constexpr std::pair<const char*, const char*> s_FolderColors[] = {{"", "Grey"}, {"#c25f5c", "Red"},
	{"#c98a4b", "Orange"}, {"#c9b055", "Yellow"}, {"#93ae58", "Lime"}, {"#62a86f", "Green"}, {"#4fa79c", "Teal"},
	{"#58a2c6", "Sky Blue"}, {"#5285d0", "Blue"}, {"#8c79ce", "Violet"}, {"#c274a4", "Pink"}, {"#a17f63", "Brown"}};

std::string FolderOf(const std::string& path)
{
	const size_t slash = path.rfind('/');
	return slash == std::string::npos ? "" : path.substr(0, slash);
}

std::string Joined(const std::string& folder, const std::string& name)
{
	return folder.empty() ? name : folder + "/" + name;
}

} // namespace

// --- selecting and opening ---

bool BrowserPanel::IsSelected(const std::string& key) const
{
	return std::ranges::find(m_Selected, key) != m_Selected.end();
}

void BrowserPanel::SelectKeys(Workspace& workspace, std::vector<std::string> keys)
{
	m_Selected = std::move(keys);
	workspace.SelectedAssets.clear();
	for (const std::string& key : m_Selected)
		if (const Entry entry = FindEntry(key);
			entry && !entry.IsFolder && m_Files[static_cast<size_t>(entry.Index)].Asset)
			workspace.SelectedAssets.push_back(m_Files[static_cast<size_t>(entry.Index)].Asset);
	workspace.IsAssetInDetails = !workspace.SelectedAssets.empty();
}

void BrowserPanel::Pick(Workspace& workspace, size_t index)
{
	const ImGuiIO& io = ImGui::GetIO();
	const std::string key = KeyOf(m_Shown[index]);
	std::vector<std::string> now;
	if (io.KeyCtrl)
		now = m_Selected;
	const auto from = std::ranges::find_if(m_Shown, [&](Entry entry) { return KeyOf(entry) == m_Anchor; });
	if (io.KeyShift && from != m_Shown.end())
	{
		const auto to = m_Shown.begin() + static_cast<ptrdiff_t>(index);
		for (auto at = from;; at < to ? ++at : --at)
		{
			std::erase(now, KeyOf(*at));
			now.push_back(KeyOf(*at));
			if (at == to)
				break;
		}
	}
	else
	{
		if (!io.KeyCtrl || std::erase(now, key) == 0)
			now.push_back(key);
		m_Anchor = key;
	}
	SelectKeys(workspace, std::move(now));
}

void BrowserPanel::OpenEntry(Workspace& workspace, Entry entry)
{
	if (entry.IsFolder)
	{
		Go(entry.Index);
		return;
	}
	const File& file = m_Files[static_cast<size_t>(entry.Index)];
	if (file.Kind == "Scene" || (file.Kind == Prefab::s_AssetKind && !file.Path.empty()))
		workspace.SceneToOpen = file.Path;
	else if (file.Inside >= 0)
		Go(file.Inside);
	else
	{
		SelectKeys(workspace, {file.Key});
		workspace.NoteUse(file.Asset);
		if (file.Kind == "Sound")
			SwitchListening(workspace, file.Asset);
		if (file.Kind == "Script")
			workspace.OpenScript(file.Asset);
		workspace.Show(file.Kind == "Shader"           ? PanelId::ShaderEditor
					   : file.Kind == "Animation"      ? PanelId::Timeline
					   : file.Kind == "AnimationGraph" ? PanelId::AnimationGraph
					   : file.Kind == "ParticleEffect" ? PanelId::Effects
													   : PanelId::Details);
	}
}

// --- what is done to files ---

std::string BrowserPanel::WhyNot(Deed deed, const std::vector<std::string>& keys) const
{
	const Folder& here = m_Folders[static_cast<size_t>(m_Here)];
	if (deed == Deed::NewFolder || deed == Deed::Paste)
	{
		const Entry into = keys.empty() ? Entry{true, m_Here} : FindEntry(keys.back());
		const bool isProject =
			into && (into.IsFolder ? m_Folders[static_cast<size_t>(into.Index)].IsProject : here.IsProject);
		if (!isProject)
			return "This folder does not belong to the project";
		return deed == Deed::Paste && m_Cut.empty() ? "Nothing was cut or copied" : "";
	}
	if (keys.empty())
		return "Nothing is selected";
	for (const std::string& key : keys)
	{
		const Entry entry = FindEntry(key);
		if (!entry || PathOf(entry).empty())
			return "Only the project's own files and folders can be changed";
	}
	return "";
}

void BrowserPanel::PutInto(
	Workspace& workspace, const std::vector<std::string>& keys, const std::string& folder, bool isMoved)
{
	std::vector<std::string> paths;
	for (const std::string& key : keys)
		if (const Entry entry = FindEntry(key); entry && !PathOf(entry).empty())
			paths.push_back(PathOf(entry));
	std::vector<std::string> now;
	for (const std::string& path : paths)
	{
		if (isMoved && FolderOf(path) == folder)
			continue; // It is there.
		const std::string name = path.substr(path.rfind('/') + 1),
						  to = isMoved ? Joined(folder, name) : FreePath(workspace.Edited, folder, name);
		if (!workspace.Run(isMoved ? "File.Move" : "File.Copy", Json::MakeObject({{"Path", path}, {"To", to}})))
			break;
		// How the user marked a folder goes along with it.
		if (KnownProject* known = isMoved ? workspace.Known() : nullptr)
			for (FolderMark& mark : known->Marks)
				if (mark.Folder == path || mark.Folder.starts_with(path + "/"))
					mark.Folder = to + mark.Folder.substr(path.size());
		now.push_back(to);
	}
	Gather(workspace);
	std::vector<std::string> selected;
	for (const std::string& path : now)
	{
		const auto file = std::ranges::find(m_Files, path, &File::Path);
		selected.push_back(file != m_Files.end() ? file->Key : "/" + path);
	}
	if (!selected.empty())
		SelectKeys(workspace, std::move(selected));
}

void BrowserPanel::Do(Workspace& workspace, Deed deed, const std::vector<std::string>& keys)
{
	if (const std::string reason = WhyNot(deed, keys); !reason.empty())
	{
		workspace.Say(reason, LogLevel::Warning);
		return;
	}
	const Entry entry = keys.empty() ? Entry() : FindEntry(keys.back());
	const int into = entry.IsFolder && entry ? entry.Index : m_Here;
	switch (deed)
	{
	case Deed::NewFolder:
	{
		const std::string path = FreePath(workspace.Edited, m_Folders[static_cast<size_t>(into)].Path, "New Folder");
		if (!workspace.Run("File.MakeFolder", Json::MakeObject({{"Path", path}})))
			break;
		Gather(workspace);
		if (into != m_Here)
			Go(FindFolder(entry ? keys.back() : m_HereKey));
		BeginNaming("/" + path);
		break;
	}
	case Deed::Cut:
	case Deed::Copy:
		m_Cut = keys;
		m_IsCut = deed == Deed::Cut;
		workspace.Say(m_IsCut ? "Cut. Ctrl+V puts it into the folder that is shown" : "Copied");
		break;
	case Deed::Paste:
		PutInto(workspace, m_Cut, m_Folders[static_cast<size_t>(into)].Path, m_IsCut);
		if (std::exchange(m_IsCut, false))
			m_Cut.clear();
		break;
	case Deed::Duplicate:
		PutInto(workspace, keys, FolderOf(PathOf(entry)), false);
		break;
	case Deed::Rename:
		BeginNaming(keys.back(), m_IsMenuOfTree && entry.IsFolder);
		break;
	case Deed::Delete:
		m_ToDelete = keys;
		m_AsksToDelete = true;
		break;
	}
}

void BrowserPanel::DeedItem(Workspace& workspace, Deed deed, const std::vector<std::string>& keys)
{
	const DeedText& text = s_Deeds[static_cast<size_t>(deed)];
	const std::string reason = WhyNot(deed, keys);
	if (MenuItem(text.Name, text.Look, NameOfKeys(text.Keys).c_str(), false, reason.empty()))
		m_Later.push_back([this, &workspace, deed, keys] { Do(workspace, deed, keys); });
	if (!reason.empty())
		Hint(reason);
}

void BrowserPanel::ReadDeedKeys(Workspace& workspace)
{
	if (!ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) || ImGui::GetIO().WantTextInput ||
		ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		return;
	m_IsMenuOfTree = m_IsTreeInUse;
	// In the tree it is about the folder that is shown.
	const std::vector<std::string> keys = m_IsTreeInUse ? std::vector{m_HereKey} : m_Selected;
	for (size_t i = 0; i < std::size(s_Deeds); i++)
	{
		if (!ImGui::IsKeyChordPressed(s_Deeds[i].Keys))
			continue;
		const Deed deed = static_cast<Deed>(i);
		const bool isInto = deed == Deed::NewFolder || deed == Deed::Paste;
		if (isInto || !keys.empty())
			m_Later.push_back([this, &workspace, deed, keys = isInto ? std::vector<std::string>() : keys]
				{ Do(workspace, deed, keys); });
	}
}

void BrowserPanel::MakeAsset(Workspace& workspace, const AssetImporter& importer)
{
	const std::string folder = m_Folders[static_cast<size_t>(m_Here)].Path, ending = importer.Extensions.front(),
					  path =
						  FreePath(workspace.Edited, folder, std::format("New {}{}", WordsOf(importer.Kind), ending));
	if (importer.StartContent)
	{
		NameUnmade(workspace, {importer.Kind, folder, PathToUtf8(PathFromUtf8(path).stem()), ending});
		return;
	}
	const std::optional<Json> made = workspace.Run("Asset.Create", Json::MakeObject({{"Path", path}}));
	if (!made)
		return;
	Gather(workspace);
	SelectKeys(workspace, {made->Find("Asset")->AsString()});
	BeginNaming(made->Find("Asset")->AsString());
}

void BrowserPanel::NameUnmade(Workspace& workspace, Unmade file)
{
	m_Unmade = std::move(file);
	Gather(workspace);
	ShowEntry(s_UnmadeKey); // No filter may hide it.
	BeginNaming(s_UnmadeKey);
}

void BrowserPanel::MakeUnmade(Workspace& workspace, bool isEntered)
{
	Unmade file = *std::exchange(m_Unmade, {});
	file.Name = m_NewName;
	m_NamedKey.clear();
	m_Later.push_back(
		[this, &workspace, file = std::move(file), isEntered]
		{
			const std::string path = Joined(file.Folder, file.Name + file.Ending);
			const bool isName = IsFileName(workspace, file.Name);
			const std::optional<Json> made =
				isName ? workspace.Run("Asset.Create", Json::MakeObject({{"Path", path}})) : std::nullopt;
			Gather(workspace);
			if (made)
				SelectKeys(workspace, {made->Find("Asset")->AsString()});
			else if (isEntered) // Why not has been said. Who clicked elsewhere wants to be there.
				NameUnmade(workspace, file);
		});
}

void BrowserPanel::Import(Workspace& workspace, const std::vector<std::filesystem::path>& files)
{
	if (files.empty())
		return;
	if (m_Folders.empty() || m_IsOld)
		Gather(workspace);
	const Folder& here = m_Folders[static_cast<size_t>(m_Here)];
	Json paths = Json::MakeArray();
	for (const std::filesystem::path& file : files)
		paths.Append(PathToUtf8(file));
	const std::optional<Json> made = workspace.Run(
		"Asset.Import", Json::MakeObject({{"Files", std::move(paths)}, {"Folder", here.IsProject ? here.Path : ""}}));
	if (!made)
		return;
	Gather(workspace);
	std::vector<std::string> keys;
	for (const Json& asset : made->Find("Assets")->AsArray())
		keys.push_back(asset.Find("Asset")->AsString());
	for (const Json& problem : made->Find("Problems")->AsArray())
		workspace.Say(
			problem.IsString() ? problem.AsString() : WriteJson(problem, JsonStyle::Compact), LogLevel::Warning);
	if (keys.empty())
		return;
	workspace.Say(std::format("{} {} into the project", keys.size(), keys.size() == 1 ? "file came" : "files came"));
	SelectKeys(workspace, std::move(keys));
	m_WantsToReveal = true;
	workspace.Show(PanelId::Browser);
}

// --- names typed in place ---

void BrowserPanel::BeginNaming(const std::string& key, bool isInTree)
{
	const Entry entry = FindEntry(key);
	if (!entry)
		return;
	m_NamedKey = key;
	m_NewName = NameOfEntry(entry);
	m_IsNamingNew = true;
	m_IsNamedInTree = isInTree;
	if (isInTree)
		return;
	if (!IsSelected(key) || m_Selected.back() != key)
	{
		std::erase(m_Selected, key);
		m_Selected = {key};
	}
	m_WantsToReveal = true;
}

void BrowserPanel::DrawNameField(Workspace& workspace, ImVec2 at, float width)
{
	ImGui::SetCursorScreenPos(at);
	ImGui::SetNextItemWidth(std::max(Pixels(40), width));
	m_IsNameDrawn = true;
	if (std::exchange(m_IsNamingNew, false))
		ImGui::SetKeyboardFocusHere();
	const bool isEntered = ImGui::InputText(
		"##new name", &m_NewName, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	if (!isEntered && !ImGui::IsItemDeactivated())
		return;
	if (m_Unmade && m_NamedKey == s_UnmadeKey)
	{
		if (!ImGui::IsKeyPressed(ImGuiKey_Escape) && m_NewName.find_first_not_of(' ') != std::string::npos)
		{
			MakeUnmade(workspace, isEntered);
			return;
		}
		m_Unmade.reset(); // It was not wanted.
		m_NamedKey.clear();
		m_Later.push_back([this, &workspace] { Gather(workspace); });
		return;
	}
	const Entry entry = FindEntry(m_NamedKey);
	const std::string key = std::exchange(m_NamedKey, {});
	if (!entry || ImGui::IsKeyPressed(ImGuiKey_Escape) || m_NewName.empty() || m_NewName == NameOfEntry(entry))
		return;
	const std::string path = PathOf(entry), ending = entry.IsFolder ? "" : PathToUtf8(PathFromUtf8(path).extension());
	if (!IsFileName(workspace, m_NewName))
		return;
	m_Later.push_back(
		[this, &workspace, path, key, isHere = key == m_HereKey, to = Joined(FolderOf(path), m_NewName + ending)]
		{
			if (!workspace.Run("File.Move", Json::MakeObject({{"Path", path}, {"To", to}})))
				return;
			if (KnownProject* known = workspace.Known())
				for (FolderMark& mark : known->Marks)
					if (mark.Folder == path || mark.Folder.starts_with(path + "/"))
						mark.Folder = to + mark.Folder.substr(path.size());
			// What is known by its path has another key now.
			if (isHere || m_HereKey.starts_with("/" + path + "/"))
				m_HereKey = "/" + to + m_HereKey.substr(path.size() + 1);
			Gather(workspace);
			const auto file = std::ranges::find(m_Files, to, &File::Path);
			SelectKeys(workspace, {file != m_Files.end() ? file->Key : "/" + to});
		});
}

// --- menus ---

void BrowserPanel::DrawMarkMenus(Workspace& workspace, const Folder& folder)
{
	KnownProject* known = workspace.Known();
	if (!known || !folder.IsProject || folder.Path.empty())
		return;
	const auto found = std::ranges::find(known->Marks, folder.Path, &FolderMark::Folder);
	const FolderMark now = found == known->Marks.end() ? FolderMark{.Folder = folder.Path} : *found;
	const auto set = [&](FolderMark mark)
	{
		std::erase_if(known->Marks, [&](const FolderMark& one) { return one.Folder == folder.Path; });
		if (!mark.Icon.empty() || !mark.Color.empty())
			known->Marks.push_back(std::move(mark));
	};
	ImGui::Separator();
	if (BeginMenu("Icon", Icon::Tiles))
	{
		// In a square, because there are many.
		const float cell = Pixels(30);
		int i = 0;
		for (const auto& [icon, name] : s_Marks)
		{
			if (i++ % 6 != 0)
				ImGui::SameLine(0, Pixels(2));
			const std::string text = icon == Icon::None ? "" : NameOf(icon);
			if (Button(std::format("##mark {}", name).c_str(), icon == Icon::None ? Icon::Reset : icon,
					{.IsOn = now.Icon == text, .Width = cell}, name))
			{
				set({folder.Path, text, now.Color});
				ImGui::CloseCurrentPopup();
			}
		}
		EndMenu();
	}
	if (BeginMenu("Colour", Icon::Drop))
	{
		for (const auto& [color, name] : s_FolderColors)
		{
			if (MenuItem(std::format("{}##colour", name).c_str(), Icon::None, nullptr, now.Color == color))
				set({folder.Path, now.Icon, color});
			if (*color)
			{
				const ImVec2 low = ImGui::GetItemRectMin(), high = ImGui::GetItemRectMax();
				uint32_t number = 0;
				for (const char* at = color + 1; *at; at++)
					number = number * 16 + static_cast<uint32_t>(*at <= '9' ? *at - '0' : *at - 'a' + 10);
				ImGui::GetWindowDrawList()->AddCircleFilled({low.x + Pixels(13), (low.y + high.y) / 2}, Pixels(6),
					IM_COL32(number >> 16 & 255, number >> 8 & 255, number & 255, 255));
			}
		}
		EndMenu();
	}
}

void BrowserPanel::DrawEntryMenu(Workspace& workspace)
{
	if (!BeginContextMenu("file menu"))
		return;
	const std::vector<std::string> keys = m_MenuKeys;
	const Entry entry = keys.empty() ? Entry() : FindEntry(keys.back());
	if (!entry)
	{
		ImGui::CloseCurrentPopup();
		EndPopupMenu();
		return;
	}
	const bool isOne = keys.size() == 1;
	if (!isOne)
		MenuHeading(std::format("{} files", keys.size()).c_str());
	const File* file = entry.IsFolder ? nullptr : &m_Files[static_cast<size_t>(entry.Index)];
	const Folder* folder = entry.IsFolder ? &m_Folders[static_cast<size_t>(entry.Index)] : nullptr;
	if (isOne && MenuItem("Open", entry.IsFolder ? Icon::FolderOpen : Icon::Eye, "Enter"))
		m_Later.push_back([this, &workspace, entry] { OpenEntry(workspace, entry); });
	if (isOne && file && file->Asset)
	{
		if (const bool isPlayed = IsListeningTo(workspace, file->Asset);
			file->Kind == "Sound" && MenuItem(isPlayed ? "Stop" : "Listen", isPlayed ? Icon::Stop : Icon::Play))
			m_Later.push_back([&workspace, sound = file->Asset] { SwitchListening(workspace, sound); });
		if (file->Kind == "Script")
		{
			const bool canGive = workspace.IsEditing() && !workspace.Selected().empty();
			if (MenuItem("Give to What Is Selected", Icon::Plus, nullptr, false, canGive))
				m_Later.push_back(
					[&workspace, script = file->Asset] { GiveScript(workspace, workspace.Selected(), script); });
			if (workspace.CanOpenScript(file->Asset) && BeginMenu("Open With"))
			{
				OpenWithItems(workspace, file->Asset);
				EndMenu();
			}
		}
		else if (MenuItem("Put into the Scene", Icon::CreateNew, nullptr, false,
					 file->Kind != "Material" && CanPlaceAsset(workspace, file->Asset)))
			workspace.AssetToPlace = file->Asset;
		if (KnownProject* known = workspace.Known())
		{
			const bool isFavorite = std::ranges::find(known->Favorites, file->Asset) != known->Favorites.end();
			if (MenuItem(isFavorite ? "Remove from Favourites" : "Add to Favourites", Icon::Star))
			{
				if (isFavorite)
					std::erase(known->Favorites, file->Asset);
				else
					known->Favorites.push_back(file->Asset);
			}
		}
		if (file->In != m_Here && MenuItem("Show in Its Folder", Icon::Folder))
			m_Later.push_back([this, key = file->Key] { ShowEntry(key); });
	}
	const bool isOwn = !PathOf(entry).empty() || (folder && folder->IsProject);
	if (isOwn)
	{
		ImGui::Separator();
		if (folder && isOne)
		{
			DeedItem(workspace, Deed::NewFolder, keys);
			DeedItem(workspace, Deed::Paste, keys);
		}
		for (const Deed deed : {Deed::Cut, Deed::Copy, Deed::Duplicate, Deed::Rename, Deed::Delete})
			if (deed != Deed::Rename || isOne)
				DeedItem(workspace, deed, keys);
	}
	if (folder && isOne)
		DrawMarkMenus(workspace, *folder);
	if (isOne)
	{
		ImGui::Separator();
		if (MenuItem("Copy Name"))
			ImGui::SetClipboardText(NameOfEntry(entry).c_str());
		if (!PathOf(entry).empty() && MenuItem("Copy Path"))
			ImGui::SetClipboardText(PathOf(entry).c_str());
		if (file && file->Asset && MenuItem("Copy Id"))
			ImGui::SetClipboardText(file->Asset.ToText().c_str());
		if (isOwn && workspace.Dialogs.Reveal && MenuItem("Show in Explorer"))
			workspace.Dialogs.Reveal(workspace.Edited.ProjectFolder() / PathFromUtf8(PathOf(entry)));
	}
	EndPopupMenu();
}

void BrowserPanel::DrawEmptyMenu(Workspace& workspace)
{
	if (!BeginContextMenu("empty menu"))
		return;
	const Folder& here = m_Folders[static_cast<size_t>(m_Here)];
	if (here.IsProject)
	{
		DeedItem(workspace, Deed::NewFolder, {});
		if (BeginMenu("New", Icon::CreateNew))
		{
			for (const AssetImporter& importer : workspace.Edited.Assets().Importers())
				if (importer.Content && MenuItem(WordsOf(importer.Kind).c_str(), IconOfAsset(importer.Kind)))
					m_Later.push_back([this, &workspace, &importer] { MakeAsset(workspace, importer); });
			EndMenu();
		}
		if (workspace.Dialogs.AskForFiles && MenuItem("Import Files...", Icon::Download))
			m_Later.push_back([this, &workspace]
				{ Import(workspace, workspace.Dialogs.AskForFiles("Bring files into the project")); });
		DeedItem(workspace, Deed::Paste, {});
		ImGui::Separator();
	}
	if (MenuItem("Look for Changed Files", Icon::Refresh, nullptr, false, workspace.Edited.Project() != nullptr))
		m_Later.push_back(
			[this, &workspace]
			{
				workspace.Run("Asset.Refresh");
				m_IsOld = true;
			});
	if (here.IsProject && workspace.Dialogs.Reveal && MenuItem("Show in Explorer"))
		workspace.Dialogs.Reveal(workspace.Edited.ProjectFolder() / PathFromUtf8(here.Path));
	EndPopupMenu();
}

bool DrawDeleteFiles(
	Workspace& workspace, const char* id, const std::vector<std::string>& paths, const std::string& remark)
{
	if (!BeginQuestion(id, "Delete?"))
		return false;
	const std::string what = paths.size() == 1 ? paths[0] : std::format("{} files and folders", paths.size());
	ImGui::TextUnformatted(std::format("{} {} to the Recycle Bin.", what, paths.size() == 1 ? "goes" : "go").c_str());
	if (!remark.empty())
		ImGui::TextDisabled("%s", remark.c_str());
	ImGui::TextDisabled("What uses it will not find it any more.");
	constexpr const char* answers[] = {"Delete", "Cancel"};
	const int answer = Answers(answers);
	if (answer >= 0)
		ImGui::CloseCurrentPopup();
	EndQuestion();
	if (answer != 0 || paths.empty())
		return false;
	Json list = Json::MakeArray();
	for (const std::string& path : paths)
		list.Append(path);
	if (workspace.Run("File.Delete", Json::MakeObject({{"Paths", std::move(list)}})))
		workspace.Say("Moved to the Recycle Bin");
	return true;
}

void BrowserPanel::DrawDeleteQuestion(Workspace& workspace)
{
	if (std::exchange(m_AsksToDelete, false))
		ImGui::OpenPopup("delete files");
	if (!ImGui::IsPopupOpen("delete files"))
		return;
	std::vector<std::string> paths;
	size_t files = 0;
	for (const std::string& key : m_ToDelete)
		if (const Entry entry = FindEntry(key); entry && !PathOf(entry).empty())
		{
			paths.push_back(PathOf(entry));
			files += entry.IsFolder ? m_Folders[static_cast<size_t>(entry.Index)].Total : 1;
		}
	if (!DrawDeleteFiles(workspace, "delete files", paths, files > 1 ? std::format("{} files in all.", files) : ""))
		return;
	m_ToDelete.clear();
	Gather(workspace);
	SelectKeys(workspace, m_Selected);
}

} // namespace Engine::Editor::Ui
