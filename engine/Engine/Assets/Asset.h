#pragma once
// Assets: what a game is made of besides its scenes. Each has an id that stays the same when its file is renamed or
// moved, and that is what scenes and materials name it by.
//
// A file can hold many assets: a glTF file is a Model and has meshes, materials and textures as its parts. Assets that
// were read are shared and never changed; when the file changes, it is read again into new ones.
#include "Engine/Core/Hash.h"
#include "Engine/Core/Id.h"
#include "Engine/Core/Result.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Engine
{

struct Type;

// In a project, for the plugins it brings itself. What lies there is no asset.
inline constexpr const char* s_PluginsFolder = "Plugins";

// The type of a loaded asset says of which kind it is: static constexpr const char* s_AssetKind = "Mesh".
template <class T>
concept AssetType = requires { std::string_view(T::s_AssetKind); };

struct AssetPart
{
	std::string Kind;
	std::string Name; // Once for each kind in a file.
};

// The id of a part follows from the file's id and the part's name, so that it is the same on every computer without
// being written down anywhere.
inline AssetId PartId(AssetId file, std::string_view kind, std::string_view name)
{
	const uint64_t hash = HashText(name, HashText("/", HashText(kind, HashText(file.ToText()))));
	return {hash ? hash : 1};
}

// An opened file. It is closed again soon, so what it returns must not need it.
class AssetFile
{
public:
	virtual ~AssetFile() = default;
	// Without the file itself.
	virtual std::vector<AssetPart> Parts() const { return {}; }
	// A std::shared_ptr<const T> of the type that belongs to the kind. Null: the file itself, which is the asset that
	// its importer's kind names.
	virtual Result<std::shared_ptr<const void>> Read(const AssetPart* part) = 0;
};

// An asset as lists show it.
struct AssetEntry
{
	AssetId Id;
	std::string Kind;
	std::string Name;
	// Of the file, from the project's folder. Empty: the engine brings it. With a Provider: its place there.
	std::string Path;
	AssetId Whole;        // Of a part of a file: the asset that is the file itself.
	uint32_t Version = 1; // Another one, never used before, when the file, its settings or a file it needs changed.
	std::string Problem;  // Why the file cannot be opened, if it cannot.
	std::string Provider; // Not in the project but from this AssetProvider: "example.other/Library".
};

// To look and to load only.
class AssetView
{
public:
	virtual ~AssetView() = default;
	virtual const AssetEntry* Find(AssetId id) const = 0;
	virtual std::vector<const AssetEntry*> All() const = 0;
	// Another number whenever anything may have changed.
	virtual uint64_t Revision() const = 0;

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
	virtual Result<std::shared_ptr<const void>> Load(AssetId id, std::string_view kind) = 0;

	// What somebody has worked out from assets and wants to find again for as long as this is there, such as the hulls
	// around meshes. There is one of each type, T::s_KeptName, which is made from this when it is first asked for and
	// has to see by itself what of it is old. Not for plugins: their code may be gone before it.
	template <class T>
	T& Kept()
	{
		std::shared_ptr<void>& kept = m_Kept[T::s_KeptName];
		if (!kept)
			kept = std::make_shared<T>(*this);
		return *static_cast<T*>(kept.get());
	}

private:
	std::unordered_map<std::string_view, std::shared_ptr<void>> m_Kept;
};

struct ProvidedAsset
{
	std::string Key;  // What the provider calls it. It must stay the same, because the asset's id is made from it.
	std::string Kind; // "Mesh"
	std::string Path; // Where lists show it: "Models/Soldier". What follows the last slash is its name.
};

// Assets that lie outside of the project, in another program's files or an archive, say, and are not copied into it.
// They can be used like any other but not changed.
class AssetProvider
{
public:
	virtual ~AssetProvider() = default;
	virtual std::string Name() const = 0; // Letters and digits: "Library".
	// Whether an exported game may contain them. If not, the export names those that are used, and leaves them out.
	virtual bool MayExport() const { return false; }
	// Asked again whenever the assets are refreshed, so it has to be quick.
	virtual Result<std::vector<ProvidedAsset>> List() = 0;
	// A std::shared_ptr<const T> of the type that belongs to the kind.
	virtual Result<std::shared_ptr<const void>> Read(const ProvidedAsset& asset) = 0;
};

// The id of an asset from a provider, for one that names another: a mesh its materials.
inline AssetId ProvidedId(
	std::string_view plugin, std::string_view provider, std::string_view kind, std::string_view key)
{
	const uint64_t hash = HashText(provider, HashText("/", HashText(plugin)));
	return PartId({hash ? hash : 1}, kind, key);
}

struct AssetSource
{
	std::filesystem::path Path;
	AssetId Id;
	const void* Settings = nullptr; // Of the importer's type.
};

// How files of one kind are read.
struct AssetImporter
{
	std::string Kind;                    // Of the file itself: "Model".
	std::vector<std::string> Extensions; // In small letters: ".glb".
	const Type* Settings = nullptr;      // What can be set for each file; null: nothing.
	std::function<Result<std::unique_ptr<AssetFile>>(const AssetSource& source)> Open;
	// Other files that it does not work without, by their paths from the file's folder. May be missing.
	std::function<Result<std::vector<std::string>>(const std::filesystem::path& path)> ListCompanions = {};
	// For files that are made in the editor, as materials are: the type of what is in them, and how it is read into a
	// value of it and written.
	const Type* Content = nullptr;
	std::function<Result<void>(const std::filesystem::path& path, void* content)> ReadContent = {};
	std::function<Result<void>(const std::filesystem::path& path, const void* content)> WriteContent = {};
	// Where that is not also what they are when loaded, as with animations: makes the content out of a loaded one.
	std::function<void(const void* loaded, void* content)> MakeContent = {};
	// What a new one has in it, by the name of its file. Without it: default values.
	std::function<void(std::string_view name, void* content)> StartContent = {};
	std::string Owner = {}; // The plugin's id; empty for the engine's own.
};

} // namespace Engine
