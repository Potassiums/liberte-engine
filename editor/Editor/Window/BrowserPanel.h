#pragma once
// The Content Browser: the project's files as folders and tiles, to look through, to use and to put in order. Whatever
// changes on the disk goes through the File and Asset commands.
#include "Editor/Window/Panel.h"

namespace Engine::Editor::Ui
{

// The question before files and folders go to the Recycle Bin, while it is open under this name. `remark`: what else
// there is to say of them. True: they went there just now.
bool DrawDeleteFiles(
	Workspace& workspace, const char* id, const std::vector<std::string>& paths, const std::string& remark);

class BrowserPanel final : public Panel
{
public:
	void Update(Workspace& workspace) override;
	void Draw(Workspace& workspace) override;

private:
	// A folder, or a file with parts that one can look into like one.
	struct Folder
	{
		std::string Key; // Keeps what is open or selected while the files change: "/Models/Trees" of the project.
		std::string Name;
		std::string Path; // From the project's folder. Empty: it is not on the disk, or the project's folder itself.
		int Parent = -1;
		std::vector<int> Folders;
		std::vector<int> Files;
		size_t Total = 0;       // Files, with those in the folders below.
		std::string MainKind;   // Of most of them.
		bool IsProject = false; // It or what is in it can be changed.
		int File = -1;          // That it is the inside of; then it is not in the tree.
	};
	struct File
	{
		std::string Key;
		AssetId Asset; // None: a scene.
		std::string Kind;
		std::string Name;
		std::string Path; // From the project's folder. Empty: of a part, or it is not on the disk.
		int In = 0;
		int Inside = -1; // The folder with its parts.
		bool HasProblem = false;
	};
	struct Entry
	{
		bool IsFolder = false;
		int Index = -1;
		explicit operator bool() const { return Index >= 0; }
		bool operator==(const Entry&) const = default;
	};
	struct Unmade // A file that is made only once it has its name, because what is in it follows from that.
	{
		std::string Kind;
		std::string Folder; // From the project's folder.
		std::string Name;   // That is suggested, or was typed.
		std::string Ending;
	};
	static constexpr const char* s_UnmadeKey = "unmade";
	enum class Order : uint8_t
	{
		Name,
		Kind,
	};
	enum class Deed : uint8_t
	{
		NewFolder,
		Cut,
		Copy,
		Paste,
		Duplicate,
		Rename,
		Delete,
	};

	// --- what there is ---
	void Gather(Workspace& workspace);
	int AddFolder(Folder folder);
	int FolderAt(const std::string& path); // Of the project; made with those above it.
	void GatherScenes(const std::filesystem::path& root);
	int FindFolder(std::string_view key) const;
	Entry FindEntry(std::string_view key) const;
	const std::string& KeyOf(Entry entry) const;
	const std::string& NameOfEntry(Entry entry) const;
	const std::string& PathOf(Entry entry) const;
	int IndexOfUnmade() const;       // In what is shown. -1: there is none.
	void List(Workspace& workspace); // What is shown of it.
	void Go(int folder, bool isRemembered = true);
	void GoBack(std::vector<std::string>& from, std::vector<std::string>& to);
	void ShowEntry(const std::string& key); // Wherever it is.

	// --- drawing ---
	void DrawTop(Workspace& workspace);
	void DrawTree(Workspace& workspace, float width);
	void DrawTreeRow(Workspace& workspace, int folder, int depth);
	void DrawFilters(Workspace& workspace);
	void DrawTiles(Workspace& workspace);
	void DrawTile(Workspace& workspace, size_t index, ImVec2 at, float side);
	void DrawList(Workspace& workspace);
	void DrawFoot(Workspace& workspace, float left, float right, float y, float height);
	FolderLook LookOfFolder(Workspace& workspace, const Folder& folder) const;
	void ReadKeys(Workspace& workspace, int across);
	// Of the last item: a click, a double click, a drag, a right click.
	void Behave(Workspace& workspace, size_t index);
	void AcceptFiles(Workspace& workspace, int folder);  // Onto the last item.
	void AcceptThings(Workspace& workspace, int folder); // Of the scene, which become prefabs.
	void DrawFacts(const Workspace& workspace, const File& file) const;

	// --- doing ---
	void Pick(Workspace& workspace, size_t index);
	void SelectKeys(Workspace& workspace, std::vector<std::string> keys);
	bool IsSelected(const std::string& key) const;
	void OpenEntry(Workspace& workspace, Entry entry);
	// Empty: it can be done; else why not.
	std::string WhyNot(Deed deed, const std::vector<std::string>& keys) const;
	void Do(Workspace& workspace, Deed deed, const std::vector<std::string>& keys);
	void DeedItem(Workspace& workspace, Deed deed, const std::vector<std::string>& keys);
	void ReadDeedKeys(Workspace& workspace);
	void PutInto(Workspace& workspace, const std::vector<std::string>& keys, const std::string& folder, bool isMoved);
	void MakeAsset(Workspace& workspace, const AssetImporter& importer);
	void NameUnmade(Workspace& workspace, Unmade file); // Shows it where it will be, with a field for its name.
	void MakeUnmade(Workspace& workspace, bool isEntered);
	void Import(Workspace& workspace, const std::vector<std::filesystem::path>& files);
	void BeginNaming(const std::string& key, bool isInTree = false);
	void DrawNameField(Workspace& workspace, ImVec2 at, float width);
	bool IsNamed(const std::string& key, bool isInTree) const
	{
		return m_NamedKey == key && m_IsNamedInTree == isInTree;
	}
	void DrawEntryMenu(Workspace& workspace);
	void DrawEmptyMenu(Workspace& workspace);
	void DrawMarkMenus(Workspace& workspace, const Folder& folder);
	void DrawDeleteQuestion(Workspace& workspace);

	std::vector<Folder> m_Folders; // The first is the project, or what the engine brings if none is open.
	std::vector<File> m_Files;
	uint64_t m_Revision = 0;
	std::filesystem::path m_Project;
	bool m_IsOld = true;

	int m_Here = 0;
	std::string m_HereKey;
	std::vector<std::string> m_Back, m_Ahead;
	std::unordered_set<std::string> m_Unfolded{"/"};
	std::vector<Entry> m_Shown;
	std::vector<std::string> m_Selected; // Keys, the main one last.
	std::string m_Anchor;                // From where Shift selects.
	bool m_WantsToReveal = false, m_WantsTreeToReveal = false, m_WantsTop = false;

	std::string m_Search;
	std::unordered_set<std::string> m_Kinds; // Empty: all.
	bool m_HasOnlyFavorites = false, m_HasOnlyRecent = false;
	Order m_Order = Order::Name;
	bool m_IsDown = false;

	std::vector<std::string> m_Cut; // Keys; or those that were copied.
	bool m_IsCut = false;
	std::string m_NamedKey, m_NewName;
	bool m_IsNamingNew = false, m_IsNamedInTree = false, m_IsNameDrawn = false;
	std::optional<Unmade> m_Unmade; // While its name is typed.
	bool m_IsTreeInUse = false;
	std::vector<std::string> m_MenuKeys;
	bool m_WantsMenu = false, m_WantsEmptyMenu = false, m_IsMenuOfTree = false;
	std::vector<std::string> m_ToDelete;
	bool m_AsksToDelete = false;
	std::vector<std::function<void()>> m_Later; // What changes the files, after they were drawn.
};

} // namespace Engine::Editor::Ui
