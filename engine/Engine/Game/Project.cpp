#include "Engine/Game/Project.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <format>

namespace Engine
{

void Describe(StructBuilder<PluginUse>& type)
{
	type.Name("PluginUse");
	type.Field("Id", &PluginUse::Id, {.Note = "Plugin.List has those there are", .IsRequired = true});
	type.Field("Version", &PluginUse::Version, {.Note = "At least this one is needed"});
	type.Field("SettingsVersion", &PluginUse::SettingsVersion, {.Min = 1});
	type.Field("Settings", &PluginUse::Settings,
		{.Note = "Plugin.SetForProject changes them, and Plugin.Read describes them"});
}

void Describe(StructBuilder<ProjectSettings>& type)
{
	type.Name("ProjectSettings");
	type.Field("Name", &ProjectSettings::Name, {.Note = "What the game is called", .IsRequired = true});
	type.Field("StartScene", &ProjectSettings::StartScene,
		{.Note = "The scene the game begins with, as its path in the project: Scenes/Main.scene"});
	type.Field("StepsPerSecond", &ProjectSettings::StepsPerSecond,
		{.Note = "How often the simulation takes a step, whatever the frame rate is", .Min = 1, .Max = 1000});
	type.Field("Input", &ProjectSettings::Input);
	type.Field("CollisionLayers", &ProjectSettings::CollisionLayers,
		{.Note = "What Collider.Layer can name: say here what passes through what"});
	type.Field("Audio", &ProjectSettings::Audio, {.Note = "How loud it is, and what SoundSource.Group can name"});
	type.Field("Plugins", &ProjectSettings::Plugins, {.Note = "What it needs. Plugin.Use changes that"});
	type.Check(
		[](const ProjectSettings& settings) -> Result<void>
		{
			if (settings.Name.empty())
				return Error{"Name must not be empty"};
			for (auto at = settings.Plugins.begin(); at != settings.Plugins.end(); ++at)
				if (std::find_if(
						settings.Plugins.begin(), at, [&](const PluginUse& use) { return use.Id == at->Id; }) != at)
					return Error{std::format("Plugins names '{}' twice", at->Id)};
			return CheckLayers(settings.CollisionLayers);
		});
}

static Result<ProjectFile> ReadProject(const Json& json)
{
	const auto member = [&](const char* name) { return json.Find(name) ? *json.Find(name) : Json(); };
	if (!json.IsObject() || member("kind") != Json("Project"))
		return json.ErrorHere("this is no project file: \"kind\" has to be \"Project\"");
	const Json format = member("format"), version = member("version");
	if (!format.IsInteger() || format.AsInteger() < 1)
		return json.ErrorHere("\"format\" has to be a whole number of at least 1");
	if (format.AsInteger() > s_ProjectFormat)
		return format.ErrorHere(
			std::format("the project has format {}; this program reads up to {}", format.AsInteger(), s_ProjectFormat));
	if (!version.IsInteger() || version.AsInteger() < 1 || version.AsInteger() > 1'000'000)
		return json.ErrorHere("\"version\" has to be a whole number of at least 1");
	const Json engine = member("engine");
	if (json.Find("engine") && !engine.IsString())
		return engine.ErrorHere("\"engine\" has to be a text: the version that wrote the file");
	for (const Json::Member& known : json.AsObject())
		if (known.Name != "kind" && known.Name != "format" && known.Name != "engine" && known.Name != "version" &&
			known.Name != "settings")
			return known.Value.ErrorHere(std::format("\"{}\" does not belong here", known.Name));
	ProjectFile file;
	if (engine.IsString())
		file.EngineVersion = engine.AsString();
	const Result<void> good = FromVersionedJson(TypeOf<ProjectSettings>(), &file.Settings,
		static_cast<int>(version.AsInteger()), member("settings"), "settings");
	if (!good)
		return good.GetError();
	return file;
}

Result<ProjectFile> ReadProjectFile(const std::filesystem::path& path)
{
	const Result<Json> json = ReadJsonFile(path);
	if (!json)
		return json.GetError();
	Result<ProjectFile> file = ReadProject(*json);
	if (file)
		return file;
	Error error = file.GetError();
	error.File = PathToUtf8(path);
	return error;
}

Result<ProjectSettings> LoadProjectFile(const std::filesystem::path& path)
{
	Result<ProjectFile> file = ReadProjectFile(path);
	if (!file)
		return file.GetError();
	return std::move(file->Settings);
}

Result<void> SaveProjectFile(const std::filesystem::path& path, const ProjectSettings& settings)
{
	return WriteJsonFile(
		path, Json::MakeObject({{"format", s_ProjectFormat}, {"kind", "Project"}, {"engine", ProductVersion},
				  {"version", TypeOf<ProjectSettings>().Version}, {"settings", ToJson(settings)}}));
}

} // namespace Engine
