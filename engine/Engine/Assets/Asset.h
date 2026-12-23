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
#include <vector>

namespace Engine
{

struct Type;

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
	std::string Owner = {}; // The plugin's id; empty for the engine's own.
};

} // namespace Engine
