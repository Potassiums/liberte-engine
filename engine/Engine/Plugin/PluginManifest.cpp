#include "Engine/Plugin/PluginManifest.h"

#include "Engine/Core/File.h"
#include "Engine/PluginApi/PluginStamp.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>

namespace Engine
{

static constexpr int s_ManifestFormat = 1;

static std::array<int, 3> ReadVersion(std::string_view text)
{
	std::array<int, 3> numbers{};
	const char *at = text.data(), *end = text.data() + text.size();
	for (int& number : numbers)
	{
		const auto [stop, error] = std::from_chars(at, end, number);
		if (error != std::errc() || stop == end || *stop != '.')
			break;
		at = stop + 1;
	}
	return numbers;
}

int CompareVersions(std::string_view a, std::string_view b)
{
	const std::array<int, 3> first = ReadVersion(a), second = ReadVersion(b);
	return first < second ? -1 : first > second ? 1 : 0;
}

int MajorVersion(std::string_view version)
{
	return ReadVersion(version)[0];
}

// One to three whole numbers with dots between.
static bool IsVersion(std::string_view text)
{
	const auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
	return !text.empty() && text.size() <= 20 && isDigit(text.front()) && isDigit(text.back()) &&
		   std::ranges::all_of(text, [&](char c) { return isDigit(c) || c == '.'; }) &&
		   text.find("..") == std::string_view::npos && std::ranges::count(text, '.') <= 2;
}

// Small letters, digits and -, in at least two parts with dots between: "example.terrain-tools". It is a part of the
// names of components, commands and folders.
static bool IsPluginId(std::string_view id)
{
	const auto isLetter = [](char c) { return c >= 'a' && c <= 'z'; };
	if (id.size() > 40 || id.find('.') == std::string_view::npos)
		return false;
	for (char before = '.'; const char c : id)
	{
		if (before == '.' ? !isLetter(c) : !isLetter(c) && !(c >= '0' && c <= '9') && c != '-' && c != '.')
			return false;
		before = c;
	}
	return id.back() != '.' && id.back() != '-';
}

// It becomes a part of a path, which must not lead out of the plugin's folder.
static bool IsModuleName(std::string_view name)
{
	return std::ranges::all_of(name,
			   [](char c)
			   {
				   return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
						  c == '-' || c == '_';
			   }) &&
		   !name.starts_with('.');
}

void Describe(StructBuilder<PluginNeed>& type)
{
	type.Name("PluginNeed");
	type.Field("Id", &PluginNeed::Id, {.IsRequired = true});
	type.Field("Version", &PluginNeed::Version, {.IsRequired = true});
}

void Describe(StructBuilder<PluginManifest>& type)
{
	type.Name("PluginManifest");
	type.Field("Id", &PluginManifest::Id, {.IsRequired = true});
	type.Field("Name", &PluginManifest::Name, {.IsRequired = true});
	type.Field("Note", &PluginManifest::Note);
	type.Field("Version", &PluginManifest::Version, {.IsRequired = true});
	type.Field("EngineApi", &PluginManifest::EngineApi, {.IsRequired = true});
	type.Field("Runtime", &PluginManifest::Runtime);
	type.Field("Editor", &PluginManifest::Editor);
	type.Field("Requires", &PluginManifest::Requires);
	type.Check(
		[](const PluginManifest& manifest) -> Result<void>
		{
			if (!IsPluginId(manifest.Id))
				return Error{std::format("'{}' is no id for a plugin: it takes small letters, digits and -, in two or "
										 "more parts with a dot between, as in example.terrain-tools",
					manifest.Id)};
			if (!IsVersion(manifest.Version) || !IsVersion(manifest.EngineApi))
				return Error{"Version and EngineApi have to be numbers with dots between, as in 1.2.0"};
			if (manifest.Runtime.empty() && manifest.Editor.empty())
				return Error{"it has neither a Runtime nor an Editor module, so there is nothing to load"};
			if (!IsModuleName(manifest.Runtime) || !IsModuleName(manifest.Editor))
				return Error{"Runtime and Editor are the names of modules, not paths"};
			return {};
		});
}

Result<PluginManifest> LoadPluginManifest(const std::filesystem::path& folder)
{
	const std::filesystem::path path = folder / s_ManifestFileName;
	const Result<Json> json = ReadJsonFile(path);
	if (!json)
		return json.GetError();
	const std::string file = PathToUtf8(path);
	const auto member = [&](const char* name) { return json->Find(name) ? *json->Find(name) : Json(); };
	const Json version = member("version");
	if (member("kind") != Json("Plugin") || member("format") != Json(s_ManifestFormat) || !version.IsInteger() ||
		version.AsInteger() < 1 || version.AsInteger() > 1'000'000)
		return json->ErrorHere(
			"this does not describe a plugin: \"kind\" has to be \"Plugin\", \"format\" 1 and \"version\" 1", file);
	PluginManifest manifest;
	const Result<void> good = FromVersionedJson(
		TypeOf<PluginManifest>(), &manifest, static_cast<int>(version.AsInteger()), member("plugin"), "plugin");
	if (good)
		return manifest;
	Error error = good.GetError();
	error.File = file;
	return error;
}

std::vector<FoundPlugin> FindPlugins(const std::vector<std::filesystem::path>& folders, std::vector<Error>& problems)
{
	std::vector<FoundPlugin> found;
	const auto look = [&](const std::filesystem::path& folder)
	{
		std::error_code code;
		if (!std::filesystem::is_regular_file(folder / s_ManifestFileName, code))
			return false;
		const Result<PluginManifest> manifest = LoadPluginManifest(folder);
		if (!manifest)
			problems.push_back(manifest.GetError());
		else if (const auto same = std::ranges::find_if(
					 found, [&](const FoundPlugin& other) { return other.Manifest.Id == manifest->Id; });
			same == found.end())
			found.push_back({folder, *manifest});
		else if (!std::filesystem::equivalent(same->Folder, folder, code))
			problems.push_back({std::format("{} is left out, because the one in {} was found first", manifest->Id,
									PathToUtf8(same->Folder)),
				PathToUtf8(folder)});
		return true;
	};
	for (const std::filesystem::path& folder : folders)
	{
		std::error_code code;
		if (look(folder))
			continue;
		std::vector<std::filesystem::path> inside;
		for (std::filesystem::directory_iterator at(folder, code), end; !code && at != end; at.increment(code))
			inside.push_back(at->path());
		std::ranges::sort(inside);
		std::ranges::for_each(inside, look);
	}
	return found;
}

} // namespace Engine
