#include "Engine/Assets/AssetDatabase.h"

#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Gltf.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Interface/Font.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/Script/Script.h"
#include "Engine/ShaderGraph/ShaderGraph.h"
#include "Engine/World/Prefab.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <set>
#include <system_error>
#include <unordered_set>

namespace Engine
{

static constexpr const char* s_LabelExtension = ".asset";
static constexpr int s_LabelFormat = 1;

static std::string NoImporterFor(const std::string& path)
{
	return path + ", which nothing here can read. The plugin that does may not be loaded";
}

struct AssetDatabase::Label
{
	AssetId Id;
	uintmax_t Size = 0;
	uint64_t Hash = 0;
	std::optional<AnyValue> Settings;
};

std::filesystem::path AssetDatabase::LabelOf(std::filesystem::path path)
{
	path += s_LabelExtension;
	return path;
}

AssetDatabase::AssetDatabase()
	: m_BuiltIn(OpenBuiltIn())
{
	AddImporter(MakeGltfImporter());
	AddImporter(MakeMaterialImporter());
	AddImporter(MakePictureImporter());
	AddImporter(MakeAnimationImporter());
	AddImporter(MakeAnimationGraphImporter());
	AddImporter(MakeShaderGraphImporter());
	AddImporter(MakeSoundImporter());
	AddImporter(MakeFontImporter());
	AddImporter(MakeScriptImporter());
	AddImporter(MakePrefabImporter());
	AddImporter(MakeParticleEffectImporter());
	ListBuiltIn();
}

void AssetDatabase::AddImporter(AssetImporter importer)
{
	m_Importers.push_back(std::move(importer));
}

void AssetDatabase::AddProvider(std::shared_ptr<AssetProvider> provider, std::string owner)
{
	std::string name = owner + "/" + provider->Name();
	m_Providers.push_back(
		{std::move(owner), std::move(provider), std::move(name), {}, {}, static_cast<uint32_t>(++m_Revision)});
}

void AssetDatabase::RemoveOwner(std::string_view owner)
{
	m_Revision++;
	m_OpenFiles.clear();
	const auto forget = [&](AssetId id)
	{
		m_Entries.erase(id);
		m_Loaded.erase(id);
	};
	std::erase_if(m_Providers,
		[&](const Provided& provided)
		{
			if (provided.Owner != owner)
				return false;
			std::ranges::for_each(provided.Order, forget);
			return true;
		});
	std::erase_if(m_Files,
		[&](const auto& file)
		{
			if (file.second.Importer->Owner != owner)
				return false;
			forget(file.second.Id);
			if (const auto parts = m_Parts.find(file.second.Id); parts != m_Parts.end())
			{
				std::ranges::for_each(parts->second, forget);
				m_Parts.erase(parts);
			}
			m_Missing[file.second.Id] = NoImporterFor(file.first);
			return true;
		});
	std::erase_if(m_Importers, [&](const AssetImporter& importer) { return importer.Owner == owner; });
}

Result<void> AssetDatabase::RenewProviders(std::string_view owner)
{
	Result<void> all;
	if (m_Folder.empty())
		return all;
	m_Revision++;
	for (Provided& provided : m_Providers)
		if (provided.Owner == owner)
		{
			provided.Version = static_cast<uint32_t>(m_Revision);
			if (const Result<void> good = ListProvided(provided); !good)
				all = good;
		}
	return all;
}

const AssetImporter* AssetDatabase::ImporterFor(const std::filesystem::path& path) const
{
	std::string extension = PathToUtf8(path.extension());
	std::ranges::transform(
		extension, extension.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; });
	for (const AssetImporter& importer : m_Importers)
		if (std::ranges::find(importer.Extensions, extension) != importer.Extensions.end())
			return &importer;
	return nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------

Result<AssetDatabase::Label> AssetDatabase::ReadLabel(const std::filesystem::path& path, const Type* settings)
{
	const Result<Json> json = ReadJsonFile(path);
	if (!json)
		return json.GetError();
	const std::string file = PathToUtf8(path);
	const auto member = [&](const char* name) { return json->Find(name) ? *json->Find(name) : Json(); };
	const Json id = member("id"), size = member("size"), hash = member("hash"), version = member("version");
	if (member("kind") != Json("Asset") || member("format") != Json(s_LabelFormat))
		return json->ErrorHere("this does not label an asset: \"kind\" has to be \"Asset\" and \"format\" 1", file);
	Label label;
	const std::optional<AssetId> readId = id.IsString() ? AssetId::Parse(id.AsString()) : std::nullopt;
	if (!readId || !*readId)
		return json->ErrorHere("\"id\" has to be 16 hexadecimal digits", file);
	label.Id = *readId;
	// Only needed to find the file again: without them it still works.
	label.Size = size.IsInteger() && size.AsInteger() >= 0 ? static_cast<uintmax_t>(size.AsInteger()) : 0;
	label.Hash = hash.IsString() ? ParseId(hash.AsString()).value_or(0) : 0;
	if (!settings)
		return label;
	label.Settings.emplace(*settings);
	if (const Json values = member("settings"); !values.IsNull())
	{
		const int written = version.IsInteger() && version.AsInteger() > 0 && version.AsInteger() < 1'000'000
								? static_cast<int>(version.AsInteger())
								: 1;
		if (const Result<void> good = FromVersionedJson(*settings, label.Settings->Data(), written, values, "settings");
			!good)
		{
			Error error = good.GetError();
			error.File = file;
			return error;
		}
	}
	return label;
}

Result<void> AssetDatabase::WriteLabel(const File& file)
{
	Json json = Json::MakeObject({{"format", s_LabelFormat}, {"kind", "Asset"}, {"id", file.Id.ToText()},
		{"size", static_cast<int64_t>(file.Size)}, {"hash", IdToText(file.Hash)}});
	if (file.Settings)
	{
		json.Set("version", file.Settings->GetType().Version);
		json.Set("settings", ToJson(file.Settings->GetType(), file.Settings->Data()));
	}
	return WriteJsonFile(LabelOf(file.Path), json);
}

uint64_t AssetDatabase::StampCompanions(const File& file)
{
	uint64_t stamp = HashText("");
	for (const std::string& companion : file.Companions)
	{
		const std::filesystem::path path = file.Path.parent_path() / PathFromUtf8(companion);
		std::error_code code;
		const uintmax_t size = std::filesystem::file_size(path, code);
		const auto changed = std::filesystem::last_write_time(path, code).time_since_epoch().count();
		stamp = HashText(code ? companion : std::format("{} {} {}", companion, size, changed), stamp);
	}
	return stamp;
}

static uint64_t HashFile(const std::filesystem::path& path)
{
	const Result<std::vector<std::byte>> bytes = ReadFile(path);
	return bytes ? HashBytes(*bytes) : 0;
}

// ---------------------------------------------------------------------------------------------------------------------

std::vector<Error> AssetDatabase::Open(const std::filesystem::path& folder)
{
	Close();
	// FindInside answers with whole paths, which are compared with this one.
	std::error_code code;
	m_Folder = std::filesystem::weakly_canonical(folder, code);
	if (code)
		m_Folder = folder;
	m_IsOpening = true;
	std::vector<Error> problems = Refresh();
	m_IsOpening = false;
	return problems;
}

void AssetDatabase::Close()
{
	m_Revision++;
	m_Folder.clear();
	m_Files.clear();
	m_Entries.clear();
	m_Parts.clear();
	m_Missing.clear();
	m_Loaded.clear();
	m_OpenFiles.clear();
	for (Provided& provided : m_Providers)
	{
		provided.Assets.clear();
		provided.Order.clear();
	}
	ListBuiltIn();
}

std::vector<Error> AssetDatabase::Refresh()
{
	std::vector<Error> problems;
	m_Revision++;
	if (m_Folder.empty())
		return problems;
	m_OpenFiles.clear();

	// What is there.
	std::map<std::string, File> files;
	std::map<std::string, std::filesystem::path> labels; // By the path of the file they belong to.
	std::set<std::string> unread;                        // What is there but no asset.
	std::error_code code;
	std::filesystem::recursive_directory_iterator at(
		m_Folder, std::filesystem::directory_options::skip_permission_denied, code);
	for (const std::filesystem::recursive_directory_iterator end; !code && at != end; at.increment(code))
	{
		std::error_code ignored;
		if (PathToUtf8(at->path().filename()).starts_with('.')) // .git and the like.
		{
			if (at->is_directory(ignored))
				at.disable_recursion_pending();
			continue;
		}
		if (at.depth() == 0 && at->path().filename() == s_PluginsFolder && at->is_directory(ignored))
		{
			at.disable_recursion_pending(); // What lies there belongs to the plugins.
			continue;
		}
		if (!at->is_regular_file(ignored))
			continue;
		const std::string relative = PathToUtf8(at->path().lexically_relative(m_Folder));
		if (relative.ends_with(s_LabelExtension))
			labels[relative.substr(0, relative.size() - std::string_view(s_LabelExtension).size())] = at->path();
		else if (const AssetImporter* importer = ImporterFor(at->path()))
		{
			File file;
			file.Importer = importer;
			file.Path = at->path();
			file.Relative = relative;
			file.Changed = at->last_write_time(ignored);
			file.IsYoung = file.Changed > std::filesystem::file_time_type::clock::now() - std::chrono::seconds(2);
			file.Size = at->file_size(ignored);
			files.emplace(relative, std::move(file));
		}
		else
			unread.insert(relative);
	}
	if (code)
		problems.push_back({"cannot be looked through: " + code.message(), PathToUtf8(m_Folder)});

	// The labels: first those that lie beside their file.
	std::set<std::string> unlabelled, broken, changed;
	std::map<std::string, Label> orphans;
	for (auto& [relative, file] : files)
	{
		const auto label = labels.find(relative);
		if (label == labels.end())
		{
			unlabelled.insert(relative);
			continue;
		}
		Result<Label> read = ReadLabel(label->second, file.Importer->Settings);
		if (!read)
		{
			// Whoever repairs it gets the old id back; a new one would break every reference for good.
			problems.push_back(read.GetError());
			broken.insert(relative);
			continue;
		}
		file.Id = read->Id;
		file.Hash = read->Hash;
		file.Settings = std::move(read->Settings);
		const auto before = m_Files.find(relative);
		const bool isTouched =
			before != m_Files.end() &&
			(before->second.Changed != file.Changed || before->second.Size != file.Size || before->second.IsYoung);
		if (isTouched || read->Size != file.Size)
		{
			const uint64_t hash = HashFile(file.Path);
			if (hash != file.Hash || read->Size != file.Size)
				changed.insert(relative);
			file.Hash = hash;
		}
	}
	for (const auto& [relative, path] : labels)
		if (!files.contains(relative))
		{
			const AssetImporter* importer = ImporterFor(PathFromUtf8(relative));
			if (Result<Label> label = ReadLabel(path, importer ? importer->Settings : nullptr))
				orphans.emplace(relative, label.Take());
			else
				problems.push_back(label.GetError());
		}

	// Then the files without one: moved from where a label was left behind, or new.
	for (const std::string& relative : unlabelled)
	{
		File& file = files.at(relative);
		file.Hash = HashFile(file.Path);
		const auto from = std::ranges::find_if(orphans,
			[&](const auto& orphan)
			{
				return !unread.contains(orphan.first) && orphan.second.Size == file.Size &&
					   orphan.second.Hash == file.Hash && ImporterFor(PathFromUtf8(orphan.first)) == file.Importer;
			});
		if (from != orphans.end())
		{
			Log::Info("Assets", "{} was moved to {}", from->first, relative);
			file.Id = from->second.Id;
			file.Settings = std::move(from->second.Settings);
			std::filesystem::remove(labels.at(from->first), code);
			orphans.erase(from);
		}
		else
		{
			file.Id = AssetId::Make();
			if (file.Importer->Settings)
				file.Settings.emplace(*file.Importer->Settings);
		}
		changed.insert(relative);
	}

	// Somebody copied a file together with its label: only one can keep the id. That is the one that had it before or,
	// since copies get longer names ("Crate (2).glb"), the one with the shortest path.
	std::map<AssetId, std::string> owners;
	for (const auto& [relative, file] : files)
	{
		if (broken.contains(relative))
			continue;
		const auto [owner, isNew] = owners.emplace(file.Id, relative);
		if (isNew)
			continue;
		const auto hadIt = [&](const std::string& path)
		{
			const auto before = m_Files.find(path);
			return before != m_Files.end() && before->second.Id == file.Id;
		};
		const bool isOwner =
			hadIt(relative) != hadIt(owner->second) ? hadIt(relative) : relative.size() < owner->second.size();
		const std::string copy = isOwner ? owner->second : relative;
		if (isOwner)
			owner->second = relative;
		File& other = files.at(copy);
		other.Id = AssetId::Make();
		changed.insert(copy);
		Log::Info("Assets", "{} is a copy of {} and gets an id of its own", copy, owner->second);
	}
	for (const std::string& relative : changed)
		if (const Result<void> good = WriteLabel(files.at(relative)); !good)
			problems.push_back(good.GetError());

	// The list of assets.
	std::unordered_map<AssetId, AssetEntry> before;
	before.swap(m_Entries);
	std::unordered_map<AssetId, std::vector<AssetId>> partsBefore;
	partsBefore.swap(m_Parts);
	m_Missing.clear();
	ListBuiltIn();
	size_t seen = 0;
	for (auto& [relative, file] : files)
	{
		if (m_IsOpening && m_Follower)
			m_Follower(++seen, files.size());
		if (broken.contains(relative))
			continue;
		const auto old = before.find(file.Id);
		const auto oldFile = old == before.end() ? m_Files.end() : m_Files.find(old->second.Path);
		bool isSame = oldFile != m_Files.end() && oldFile->second.Hash == file.Hash &&
					  oldFile->second.Importer == file.Importer &&
					  (!file.Settings ||
						  AreEqual(file.Settings->GetType(), file.Settings->Data(), oldFile->second.Settings->Data()));
		if (isSame)
		{
			file.Companions = oldFile->second.Companions;
			file.CompanionStamp = StampCompanions(file);
			isSame = file.CompanionStamp == oldFile->second.CompanionStamp;
		}
		if (!isSame || old->second.Path != relative || !old->second.Problem.empty())
		{
			List(file, isSame ? old->second.Version : static_cast<uint32_t>(m_Revision), problems);
			continue;
		}
		// Most files are as they were. A large project would take long to open them all again each time.
		m_Entries[file.Id] = std::move(old->second);
		if (const auto parts = partsBefore.find(file.Id); parts != partsBefore.end())
		{
			for (const AssetId part : parts->second)
				m_Entries[part] = std::move(before.at(part));
			m_Parts[file.Id] = std::move(parts->second);
		}
	}
	for (const std::string& relative : broken)
		files.erase(relative);
	for (const auto& [relative, label] : orphans)
	{
		const bool isThere = unread.contains(relative);
		m_Missing[label.Id] = isThere ? NoImporterFor(relative) : relative;
		problems.push_back({isThere ? "cannot be read by anything here. The plugin that does may not be loaded"
									: "is missing, but its label is still there. Whatever uses it cannot find it",
			relative});
	}
	m_Files = std::move(files);
	for (Provided& provided : m_Providers)
		if (const Result<void> good = ListProvided(provided); !good)
			problems.push_back({provided.Name + " cannot be listed: " + good.GetError().Describe()});
	return problems;
}

void AssetDatabase::ListBuiltIn()
{
	for (const AssetPart& part : m_BuiltIn->Parts())
	{
		const AssetId id = PartId(s_BuiltInFile, part.Kind, part.Name);
		m_Entries[id] = {.Id = id, .Kind = part.Kind, .Name = part.Name};
		m_Parts[s_BuiltInFile].push_back(id);
	}
}

Result<void> AssetDatabase::ListProvided(Provided& provided)
{
	for (const AssetId id : provided.Order)
		m_Entries.erase(id);
	provided.Order.clear();
	provided.Assets.clear();
	Result<std::vector<ProvidedAsset>> all = provided.Source->List();
	if (!all)
		return all.GetError();
	const std::string name = provided.Source->Name();
	for (ProvidedAsset& asset : *all)
	{
		const AssetId id = ProvidedId(provided.Owner, name, asset.Kind, asset.Key);
		const std::string_view path = asset.Path;
		AssetEntry entry{.Id = id,
			.Kind = asset.Kind,
			.Name = std::string(path.substr(path.find_last_of('/') + 1)),
			.Path = asset.Path,
			.Version = provided.Version,
			.Provider = provided.Name};
		if (!provided.Assets.emplace(id, std::move(asset)).second)
			continue; // It gave the same key twice.
		m_Entries[id] = std::move(entry);
		provided.Order.push_back(id);
	}
	return {};
}

void AssetDatabase::List(File& file, uint32_t version, std::vector<Error>& problems)
{
	AssetEntry entry{.Id = file.Id,
		.Kind = file.Importer->Kind,
		.Name = PathToUtf8(file.Path.stem()),
		.Path = file.Relative,
		.Version = version};
	file.Companions.clear();
	if (file.Importer->ListCompanions)
		if (Result<std::vector<std::string>> companions = file.Importer->ListCompanions(file.Path))
			file.Companions = companions.Take();
	file.CompanionStamp = StampCompanions(file);
	Result<std::unique_ptr<AssetFile>> opened =
		file.Importer->Open({file.Path, file.Id, file.Settings ? file.Settings->Data() : nullptr});
	if (opened)
		for (const AssetPart& part : (*opened)->Parts())
		{
			const AssetId id = PartId(file.Id, part.Kind, part.Name);
			m_Entries[id] = {.Id = id,
				.Kind = part.Kind,
				.Name = part.Name,
				.Path = file.Relative,
				.Whole = file.Id,
				.Version = version};
			m_Parts[file.Id].push_back(id);
		}
	else
	{
		entry.Problem = opened.GetError().Describe();
		problems.push_back(opened.GetError());
	}
	m_Entries[file.Id] = std::move(entry);
}

// ---------------------------------------------------------------------------------------------------------------------

const AssetEntry* AssetDatabase::Find(AssetId id) const
{
	const auto found = m_Entries.find(id);
	return found == m_Entries.end() ? nullptr : &found->second;
}

const AssetEntry* AssetDatabase::FindFile(std::string_view path) const
{
	const auto found = m_Files.find(std::string(path));
	return found == m_Files.end() ? nullptr : Find(found->second.Id);
}

std::vector<const AssetEntry*> AssetDatabase::All() const
{
	std::vector<const AssetEntry*> all;
	const auto addParts = [&](AssetId file)
	{
		if (const auto parts = m_Parts.find(file); parts != m_Parts.end())
			for (const AssetId part : parts->second)
				all.push_back(Find(part));
	};
	for (const auto& [relative, file] : m_Files)
	{
		all.push_back(Find(file.Id));
		addParts(file.Id);
	}
	for (const Provided& provided : m_Providers)
		for (const AssetId id : provided.Order)
			all.push_back(Find(id));
	addParts(s_BuiltInFile);
	return all;
}

Result<const AssetEntry*> AssetDatabase::Expect(AssetId id, std::string_view kind) const
{
	const AssetEntry* entry = Find(id);
	if (entry && (entry->Kind == kind || kind == AnyAssetKind))
		return entry;
	if (entry)
		return Error{std::format("{} ('{}'{}) is of the kind {}, but one of the kind {} is needed here", id.ToText(),
			entry->Name, entry->Path.empty() ? "" : " in " + entry->Path, entry->Kind, kind)};
	if (const auto missing = m_Missing.find(id); missing != m_Missing.end())
		return Error{std::format("the file of the {} {} is missing: {}", kind, id.ToText(), missing->second)};
	return Error{std::format("there is no asset {} (one of the kind {} is needed here)", id.ToText(), kind)};
}

Result<void> AssetDatabase::ExpectAllIn(
	const Type& type, const void* value, const std::string& name, const void* before) const
{
	std::unordered_set<AssetId> known;
	if (before)
		static_cast<void>(CheckAssets(
			type, before,
			[&](AssetId id, const std::string&) -> Result<void>
			{
				known.insert(id);
				return {};
			},
			name));
	return CheckAssets(
		type, value,
		[&](AssetId id, const std::string& kind) -> Result<void>
		{
			const Result<const AssetEntry*> found = Expect(id, kind);
			return found || known.contains(id) ? Result<void>() : found.GetError();
		},
		name);
}

Result<std::shared_ptr<const void>> AssetDatabase::Load(AssetId id, std::string_view kind)
{
	const Result<const AssetEntry*> expected = Expect(id, kind);
	if (!expected)
		return expected.GetError();
	const AssetEntry& entry = **expected;
	Loaded& loaded = m_Loaded[id];
	if (std::shared_ptr<const void> data = loaded.Data.lock(); data && loaded.Version == entry.Version)
		return data;

	if (!entry.Provider.empty())
	{
		const auto from = std::ranges::find(m_Providers, entry.Provider, &Provided::Name);
		Result<std::shared_ptr<const void>> data = from->Source->Read(from->Assets.at(id));
		if (data)
			m_Loaded[id] = {*data, entry.Version};
		return data;
	}
	const AssetPart part{entry.Kind, entry.Name};
	AssetFile* opened = m_BuiltIn.get();
	if (!entry.Path.empty())
	{
		std::unique_ptr<AssetFile>& kept = m_OpenFiles[entry.Whole ? entry.Whole : id];
		if (!kept)
		{
			const File& file = m_Files.at(entry.Path);
			Result<std::unique_ptr<AssetFile>> fresh =
				file.Importer->Open({file.Path, file.Id, file.Settings ? file.Settings->Data() : nullptr});
			if (!fresh)
				return fresh.GetError();
			kept = fresh.Take();
		}
		opened = kept.get();
	}
	Result<std::shared_ptr<const void>> data = opened->Read(entry.Whole || entry.Path.empty() ? &part : nullptr);
	if (data)
		loaded = {*data, entry.Version};
	return data;
}

const AssetDatabase::File* AssetDatabase::FindWhole(AssetId id) const
{
	const AssetEntry* entry = Find(id);
	const auto found = entry && !entry->Whole && entry->Provider.empty() ? m_Files.find(entry->Path) : m_Files.end();
	return found == m_Files.end() ? nullptr : &found->second;
}

const Type* AssetDatabase::EditableTypeOf(AssetId id) const
{
	const File* file = FindWhole(id);
	return !file ? nullptr : file->Importer->Content ? file->Importer->Content : file->Importer->Settings;
}

Result<AnyValue> AssetDatabase::ReadValues(AssetId id) const
{
	assert(EditableTypeOf(id));
	const File& file = *FindWhole(id);
	if (!file.Importer->Content)
		return AnyValue(file.Settings->GetType(), file.Settings->Data());
	AnyValue content(*file.Importer->Content);
	if (const Result<void> good = file.Importer->ReadContent(file.Path, content.Data()); !good)
		return good.GetError();
	return content;
}

Result<void> AssetDatabase::WriteValues(AssetId id, const AnyValue& values)
{
	assert(EditableTypeOf(id) == &values.GetType());
	File& file = m_Files.at(Find(id)->Path);
	if (file.Importer->Content)
	{
		if (const Result<void> good = file.Importer->WriteContent(file.Path, values.Data()); !good)
			return good;
		NoteContent(file);
	}
	else
	{
		std::optional<AnyValue> before = std::exchange(file.Settings, AnyValue(values.GetType(), values.Data()));
		if (const Result<void> good = WriteLabel(file); !good)
		{
			file.Settings = std::move(before);
			return good;
		}
	}
	Renew(id);
	return {};
}

void AssetDatabase::NoteContent(File& file)
{
	std::error_code code;
	file.Changed = std::filesystem::last_write_time(file.Path, code);
	file.IsYoung = true;
	file.Size = std::filesystem::file_size(file.Path, code);
	file.Hash = HashFile(file.Path);
	// Only needed to find the file again should somebody move it. So failing is no reason to say that nothing was set.
	if (const Result<void> good = WriteLabel(file); !good)
		Log::Warning("Assets", "{}", good.GetError().Describe());
}

void AssetDatabase::Renew(AssetId id)
{
	m_Revision++;
	m_OpenFiles.erase(id);
	AssetEntry& entry = m_Entries.at(id);
	entry.Version = static_cast<uint32_t>(m_Revision);
	entry.Problem.clear();
	if (const auto parts = m_Parts.find(id); parts != m_Parts.end())
		for (const AssetId part : parts->second)
			m_Entries.at(part).Version = entry.Version;
}

bool AssetDatabase::FollowChanges(std::string_view kind, size_t most)
{
	bool hasChanged = false;
	std::string& last = m_Followed.try_emplace(std::string(kind)).first->second;
	auto at = m_Files.upper_bound(last);
	for (size_t left = m_Files.size(); left > 0 && most > 0; left--, ++at)
	{
		if (at == m_Files.end())
			at = m_Files.begin();
		File& file = at->second;
		if (file.Importer->Kind != kind)
			continue;
		most--;
		last = at->first;
		std::error_code code;
		const auto changed = std::filesystem::last_write_time(file.Path, code);
		const uintmax_t size = code ? 0 : std::filesystem::file_size(file.Path, code);
		if (code) // It is gone, or is just being replaced. Refresh finds out.
			continue;
		if (changed == file.Changed && size == file.Size && !file.IsYoung)
			continue;
		// A file is mostly emptied first and then written. Only when it has come to rest it is what was meant.
		const auto age = std::filesystem::file_time_type::clock::now() - changed;
		if (age > std::chrono::seconds(0) && age < std::chrono::milliseconds(100))
			continue;
		if (HashFile(file.Path) != file.Hash)
		{
			NoteContent(file);
			Renew(file.Id);
			hasChanged = true;
		}
		file.Changed = changed;
		file.Size = size;
		file.IsYoung = age > std::chrono::seconds(0) && age < std::chrono::seconds(2);
	}
	return hasChanged;
}

Result<std::filesystem::path> AssetDatabase::PlaceOf(const std::string& path) const
{
	if (m_Folder.empty())
		return Error{"assets lie in a project's folder, and no project is open"};
	Result<std::filesystem::path> whole = FindInside(m_Folder, PathFromUtf8(path));
	if (whole)
	{
		const std::filesystem::path relative = whole->lexically_relative(m_Folder);
		for (const std::filesystem::path& part : relative)
			if (PathToUtf8(part).starts_with('.'))
				return Error{
					"no assets are looked for there: folders and files whose names begin with a dot are left out",
					path};
		if (*relative.begin() == s_PluginsFolder)
			return Error{std::format("no assets are looked for there: {} is for plugins", s_PluginsFolder), path};
	}
	return whole;
}

Result<std::filesystem::path> AssetDatabase::FindNewPlace(
	const std::string& path, const std::filesystem::path& moved) const
{
	Result<std::filesystem::path> whole = PlaceOf(path);
	std::error_code code;
	if (whole && std::filesystem::exists(*whole, code) &&
		(moved.empty() || !std::filesystem::equivalent(*whole, moved, code)))
		return Error{"is there already", path};
	return whole;
}

Result<AssetId> AssetDatabase::Create(const std::string& path, const AnyValue& content)
{
	const Result<std::filesystem::path> whole = FindNewPlace(path);
	if (!whole)
		return whole.GetError();
	const AssetImporter* importer = ImporterFor(*whole);
	assert(importer && importer->Content == &content.GetType());
	if (const Result<void> good = importer->WriteContent(*whole, content.Data()); !good)
		return good.GetError();
	Refresh();
	const AssetEntry* entry = FindFile(PathToUtf8(whole->lexically_relative(m_Folder)));
	if (!entry)
		return Error{"was written, but its label is damaged", path};
	return entry->Id;
}

Result<void> AssetDatabase::Move(AssetId id, const std::string& path)
{
	const File* file = FindWhole(id);
	assert(file);
	const std::filesystem::path from = file->Path;
	const Result<std::filesystem::path> whole = FindNewPlace(path, from);
	if (!whole)
		return whole.GetError();
	if (ImporterFor(*whole) != file->Importer || whole->extension() != from.extension())
		return Error{std::format("'{}' has to go on ending in {}", path, PathToUtf8(from.extension()))};
	if (whole->parent_path() != from.parent_path() && !file->Companions.empty())
		return Error{std::format("{} does not work without {}, so it cannot go to another folder alone. Move the "
								 "whole folder outside of the editor and refresh the assets: they keep their ids",
			file->Relative, file->Companions.front())};

	std::error_code code;
	std::filesystem::create_directories(whole->parent_path(), code);
	std::filesystem::rename(from, *whole, code);
	if (code)
		return Error{std::format("cannot be moved to {}: {}", path, code.message()), file->Relative};
	// Should this fail, Refresh still finds it by its content.
	std::filesystem::rename(LabelOf(from), LabelOf(*whole), code);
	Refresh();
	return {};
}

} // namespace Engine
