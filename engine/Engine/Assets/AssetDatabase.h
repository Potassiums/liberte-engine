#pragma once
// All assets of a project: which there are, and the ones that were read.
//
// Beside each file that is an asset lies a small one with its id, "Crate.glb.asset", which belongs to it like a label:
// both are renamed, moved and shared together. Should a file have been moved without it, it is found again by its
// content.
#include "Engine/Assets/Asset.h"
#include "Engine/Reflect/Value.h"

#include <functional>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>

namespace Engine
{

class AssetDatabase final : public AssetView
{
public:
	AssetDatabase(); // With what the engine reads and brings itself.
	AssetDatabase(const AssetDatabase&) = delete;
	AssetDatabase& operator=(const AssetDatabase&) = delete;

	void AddImporter(AssetImporter importer);
	// Its assets are listed with the next Refresh or RenewProviders.
	void AddProvider(std::shared_ptr<AssetProvider> provider, std::string owner);
	// Takes out the importers and providers of a plugin, and lets go of everything that needs its code.
	void RemoveOwner(std::string_view owner);
	// What the providers of a plugin gave out may be something else now, because its settings changed.
	Result<void> RenewProviders(std::string_view owner);
	const std::list<AssetImporter>& Importers() const { return m_Importers; }
	const AssetImporter* ImporterFor(const std::filesystem::path& path) const; // Null: no asset.

	// Looks through the folder and labels what has no id yet. Returns what is wrong with single files, which are assets
	// nevertheless.
	std::vector<Error> Open(const std::filesystem::path& folder);
	// Told while Open looks at files, of which a large project has many: how many it has seen, and how many there are.
	void FollowOpening(std::function<void(size_t done, size_t all)> follower) { m_Follower = std::move(follower); }
	std::vector<Error> Refresh(); // The same again: finds what was added, changed, moved and deleted.
	// Takes over what other programs saved into files of one kind, which has to be one that has a Content. Quick enough
	// to be called all the time: each time it looks at no more than `most` files and goes on with the others the next
	// time. True: something changed.
	bool FollowChanges(std::string_view kind, size_t most);
	void Close();
	const std::filesystem::path& Folder() const { return m_Folder; }
	// Another number whenever anything may have changed.
	uint64_t Revision() const override { return m_Revision; }

	const AssetEntry* Find(AssetId id) const override;
	const AssetEntry* FindFile(std::string_view path) const; // From the project's folder.
	// By path, each file followed by its parts; then what providers have, and what the engine brings.
	std::vector<const AssetEntry*> All() const override;
	// Whether it is there and of this kind; the message says what is wrong otherwise.
	Result<const AssetEntry*> Expect(AssetId id, std::string_view kind) const;
	// The same of every asset that is named anywhere in a value. `name`: of that, for the message. `before`: the value
	// as it was, if there is one. What that names already may be missing.
	Result<void> ExpectAllIn(
		const Type& type, const void* value, const std::string& name, const void* before = nullptr) const;

	using AssetView::Load;
	Result<std::shared_ptr<const void>> Load(AssetId id, std::string_view kind) override;
	// Files are kept open so that their parts are read quickly one after the other. To be called when that is over.
	void CloseFiles() { m_OpenFiles.clear(); }

	// What can be set of a file: what is in it, for the kinds that are made in the editor, or else how it is imported.
	// Null: nothing, as of all that is only a part of a file.
	const Type* EditableTypeOf(AssetId file) const;
	Result<AnyValue> ReadValues(AssetId file) const;
	Result<void> WriteValues(AssetId file, const AnyValue& values); // To the disk at once.

	// The small file beside one that is an asset, or would be one.
	static std::filesystem::path LabelOf(std::filesystem::path path);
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
		bool IsYoung = false; // It may change once more without its time changing, because clocks go in steps.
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
	void NoteContent(File& file); // What it is like now, also in its label.
	void Renew(AssetId file);     // It and its parts have to be read again.

	std::list<AssetImporter> m_Importers; // Files point at them.
	std::filesystem::path m_Folder;
	uint64_t m_Revision = 1;
	std::map<std::string, std::string, std::less<>>
		m_Followed;                      // The last file of each kind that FollowChanges looked at.
	std::map<std::string, File> m_Files; // By their path in the project.
	std::unordered_map<AssetId, AssetEntry> m_Entries;
	std::unordered_map<AssetId, std::vector<AssetId>> m_Parts;
	std::unordered_map<AssetId, std::string> m_Missing; // Labels without an asset, and what became of their file.
	struct Loaded
	{
		std::weak_ptr<const void> Data;
		uint32_t Version = 0;
	};
	std::unordered_map<AssetId, Loaded> m_Loaded;
	std::unordered_map<AssetId, std::unique_ptr<AssetFile>> m_OpenFiles;
	std::unique_ptr<AssetFile> m_BuiltIn;

	struct Provided
	{
		std::string Owner;
		std::shared_ptr<AssetProvider> Source;
		std::string Name; // "example.other/Library"
		std::unordered_map<AssetId, ProvidedAsset> Assets;
		std::vector<AssetId> Order;
		uint32_t Version = 1; // Of all of them: another one when they were listed again.
	};
	Result<void> ListProvided(Provided& provided);
	std::vector<Provided> m_Providers;
	std::function<void(size_t done, size_t all)> m_Follower;
	bool m_IsOpening = false;
};

} // namespace Engine
