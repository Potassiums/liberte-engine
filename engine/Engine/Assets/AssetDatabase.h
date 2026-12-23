#pragma once
// All assets of a project: which there are, and the ones that were read.
//
// Beside each file that is an asset lies a small one with its id, "Crate.glb.asset", which belongs to it like a label:
// both are renamed, moved and shared together. Should a file have been moved without it, it is found again by its
// content.
#include "Engine/Assets/Asset.h"
#include "Engine/Reflect/Value.h"

#include <deque>
#include <map>
#include <optional>
#include <unordered_map>

namespace Engine
{

struct AssetEntry
{
	AssetId Id;
	std::string Kind;
	std::string Name;
	std::string Path;     // Of the file, from the project's folder. Empty: the engine brings it.
	AssetId Whole;        // Of a part of a file: the asset that is the file itself.
	uint32_t Version = 1; // Another one, never used before, when the file, its settings or a file it needs changed.
	std::string Problem;  // Why the file cannot be opened, if it cannot.
};

class AssetDatabase
{
public:
	AssetDatabase(); // With what the engine reads and brings itself.
	AssetDatabase(const AssetDatabase&) = delete;
	AssetDatabase& operator=(const AssetDatabase&) = delete;

	void AddImporter(AssetImporter importer);
	const std::deque<AssetImporter>& Importers() const { return m_Importers; }
	const AssetImporter* ImporterFor(const std::filesystem::path& path) const; // Null: no asset.

	// Looks through the folder and labels what has no id yet. Returns what is wrong with single files, which are assets
	// nevertheless.
	std::vector<Error> Open(const std::filesystem::path& folder);
	std::vector<Error> Refresh(); // The same again: finds what was added, changed, moved and deleted.
	void Close();
	const std::filesystem::path& Folder() const { return m_Folder; }
	// Another number whenever anything may have changed.
	uint64_t Revision() const { return m_Revision; }

	const AssetEntry* Find(AssetId id) const;
	const AssetEntry* FindFile(std::string_view path) const; // From the project's folder.
	std::vector<const AssetEntry*> All() const;              // By path, each file followed by its parts.
	// Whether it is there and of this kind; the message says what is wrong otherwise.
	Result<const AssetEntry*> Expect(AssetId id, std::string_view kind) const;

	// Read once and then shared for as long as somebody holds it.
	template <AssetType T>
	Result<std::shared_ptr<const T>> Load(AssetId id)
	{
		Result<std::shared_ptr<const void>> data = Load(id, T::s_AssetKind);
		if (!data)
			return data.GetError();
		return std::static_pointer_cast<const T>(data.Take());
	}
	// For a kind that is only known while running: the data is of the type that belongs to it.
	Result<std::shared_ptr<const void>> Load(AssetId id, std::string_view kind);
	// Files are kept open so that their parts are read quickly one after the other. To be called when that is over.
	void CloseFiles() { m_OpenFiles.clear(); }

	// What can be set of a file: what is in it, for the kinds that are made in the editor, or else how it is imported.
	// Null: nothing, as of all that is only a part of a file.
	const Type* EditableTypeOf(AssetId file) const;
	Result<AnyValue> ReadValues(AssetId file) const;
	Result<void> WriteValues(AssetId file, const AnyValue& values); // To the disk at once.

	// Where a file with this path from the project's folder lies, if it may lie there and would be found.
	Result<std::filesystem::path> PlaceOf(const std::string& path) const;
	// A new file of a kind that is made in the editor. `path` begins at the project's folder.
	Result<AssetId> Create(const std::string& path, const AnyValue& content);
	// It keeps its id, so nothing that uses it has to be changed.
	Result<void> Move(AssetId file, const std::string& path);

private:
	struct File
	{
		AssetId Id;
		const AssetImporter* Importer = nullptr;
		std::filesystem::path Path;
		std::string Relative;
		std::filesystem::file_time_type Changed;
		uintmax_t Size = 0;
		uint64_t Hash = 0;
		std::optional<AnyValue> Settings;
		std::vector<std::string> Companions; // By their paths from the file's folder.
		uint64_t CompanionStamp = 0;         // Another one when they changed.
	};
	struct Label;

	static Result<Label> ReadLabel(const std::filesystem::path& path, const Type* settings);
	static Result<void> WriteLabel(const File& file);
	static uint64_t StampCompanions(const File& file);
	// Nothing may be there yet, but the file that is moved: "crate.png" can become "Crate.png".
	Result<std::filesystem::path> FindNewPlace(const std::string& path, const std::filesystem::path& moved = {}) const;
	const File* FindWhole(AssetId file) const;
	void List(File& file, uint32_t version, std::vector<Error>& problems);
	void ListBuiltIn();

	std::deque<AssetImporter> m_Importers; // Files point at them.
	std::filesystem::path m_Folder;
	uint64_t m_Revision = 1;
	std::map<std::string, File> m_Files; // By their path in the project.
	std::unordered_map<AssetId, AssetEntry> m_Entries;
	std::unordered_map<AssetId, std::vector<AssetId>> m_Parts;
	std::unordered_map<AssetId, std::string> m_Missing; // Labels whose file is gone, by the path it had.
	struct Loaded
	{
		std::weak_ptr<const void> Data;
		uint32_t Version = 0;
	};
	std::unordered_map<AssetId, Loaded> m_Loaded;
	std::unordered_map<AssetId, std::unique_ptr<AssetFile>> m_OpenFiles;
	std::unique_ptr<AssetFile> m_BuiltIn;
};

} // namespace Engine
