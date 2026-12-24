#include "Editor/Commands/PluginCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Text.h"
#include "Engine/Reflect/Schema.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

struct UseArguments
{
	std::string Plugin;
	bool IsUsed = true;
};
void Describe(StructBuilder<UseArguments>& type)
{
	type.Name("UseArguments");
	type.Field("Plugin", &UseArguments::Plugin, {.Note = "Its id, as in Plugin.List", .IsRequired = true});
	type.Field("IsUsed", &UseArguments::IsUsed, {.Note = "False: the project does without it from now on"});
}

struct PluginArguments
{
	std::string Plugin;
};
void Describe(StructBuilder<PluginArguments>& type)
{
	type.Name("PluginArguments");
	type.Field("Plugin", &PluginArguments::Plugin, {.Note = "Its id, as in Plugin.List", .IsRequired = true});
}

struct SettingsArguments
{
	std::string Plugin;
	Json Values;
};
void Describe(StructBuilder<SettingsArguments>& type)
{
	type.Name("SettingsArguments");
	type.Field("Plugin", &SettingsArguments::Plugin, {.Note = "Its id, as in Plugin.List", .IsRequired = true});
	type.Field("Values", &SettingsArguments::Values,
		{.Note = "An object: the path of each setting to change with its new value", .IsRequired = true});
}

Json TextsOf(const std::vector<std::string>& texts)
{
	Json all = Json::MakeArray();
	for (const std::string& text : texts)
		all.Append(text);
	return all;
}

Json DescribePlugin(const PluginStatus& status)
{
	const PluginManifest& manifest = status.Manifest;
	Json needs = Json::MakeArray();
	for (const PluginNeed& need : manifest.Requires)
		needs.Append(need.Id);
	const char* state = status.IsActive ? "Active" : status.IsUsed ? "Failed" : "Unused";
	return Json::MakeObject({{"Id", status.Id}, {"State", state}, {"Name", TextOrNull(manifest.Name)},
		{"Note", TextOrNull(manifest.Note)}, {"Version", manifest.Id.empty() ? Json() : Json(manifest.Version)},
		{"Folder", TextOrNull(PathToUtf8(status.Folder))}, {"Requires", std::move(needs)},
		{"Problem", TextOrNull(status.Problem)}, {"Failures", TextsOf(status.Failures)}});
}

Result<Json> ListPlugins(Session& session)
{
	session.Plugins().Look(session.ProjectFolder());
	Json all = Json::MakeArray();
	for (const PluginStatus& status : session.Plugins().List())
		all.Append(DescribePlugin(status));
	Json places = Json::MakeArray();
	for (const std::filesystem::path& place : session.Plugins().Places(session.ProjectFolder()))
		places.Append(PathToUtf8(place));
	return Json::MakeObject({{"Plugins", std::move(all)}, {"Folders", std::move(places)}});
}

// Changes the list in the project's settings.
Result<Json> SetUses(EditContext& edit, const std::vector<PluginUse>& uses)
{
	Json all = Json::MakeArray();
	for (const PluginUse& use : uses)
		all.Append(ToJson(use));
	return EmptyOr(edit.SetProject(Json::MakeObject({{"Plugins", std::move(all)}})));
}

// With what it needs, before it.
Result<void> AddUse(const std::vector<PluginStatus>& all, const std::string& id, std::vector<PluginUse>& uses)
{
	if (std::ranges::find(uses, id, &PluginUse::Id) != uses.end())
		return {};
	const auto found = std::ranges::find(all, id, &PluginStatus::Id);
	if (found == all.end() || found->Manifest.Id.empty())
	{
		std::vector<std::string> names;
		for (const PluginStatus& status : all)
			if (!status.Manifest.Id.empty())
				names.push_back(status.Id);
		return Error{std::format("there is no plugin '{}'. There {}{}", id,
			names.empty() ? "are none; Plugin.List says in which folders they are looked for" : "are ",
			JoinWords(names))};
	}
	// First itself, so that a circle ends. The order in the project does not matter: the loader finds its own.
	uses.push_back({.Id = id, .Version = found->Manifest.Version, .SettingsVersion = 1, .Settings = {}});
	for (const PluginNeed& need : found->Manifest.Requires)
		if (const Result<void> good = AddUse(all, need.Id, uses); !good)
			return Error{std::format("{} needs {}: {}", id, need.Id, good.GetError().Message)};
	return {};
}

Result<Json> UsePlugin(Session& session, EditContext& edit, const UseArguments& arguments)
{
	if (!session.Project())
		return Error{std::string(NoProjectIsOpen)};
	session.Plugins().Look(session.ProjectFolder());
	const std::vector<PluginStatus> all = session.Plugins().List();
	std::vector<PluginUse> uses = session.Project()->Plugins;
	if (arguments.IsUsed)
	{
		if (const Result<void> good = AddUse(all, arguments.Plugin, uses); !good)
			return good.GetError();
		return SetUses(edit, uses);
	}
	if (std::erase_if(uses, [&](const PluginUse& use) { return use.Id == arguments.Plugin; }) == 0)
		return Error{std::format("the project does not use a plugin '{}'", arguments.Plugin)};
	std::vector<std::string> needing;
	for (const PluginStatus& status : all)
		if (status.IsUsed && std::ranges::find(status.Manifest.Requires, arguments.Plugin, &PluginNeed::Id) !=
								 status.Manifest.Requires.end())
			needing.push_back(status.Id);
	if (!needing.empty())
		return Error{
			std::format("{} is needed by {}, which would have to go first", arguments.Plugin, JoinWords(needing))};
	return SetUses(edit, uses);
}

Result<const LoadedPlugin*> FindActive(const Session& session, const std::string& id)
{
	if (const LoadedPlugin* plugin = session.Plugins().Find(id))
		return plugin;
	return Error{std::format("the plugin '{}' is not active. Plugin.List says which are and why not", id)};
}

Result<Json> ReadPlugin(const Session& session, const PluginArguments& arguments)
{
	const Result<const LoadedPlugin*> plugin = FindActive(session, arguments.Plugin);
	if (!plugin)
		return plugin.GetError();
	Json out = Json::MakeObject({{"Id", (*plugin)->Id}, {"Version", (*plugin)->Version}});
	for (const auto& [scope, settings] : (*plugin)->Settings)
	{
		const Type& type = settings.Value.GetType();
		out.Set(scope == SettingsScope::Project ? "ForProject" : "ForUser",
			Json::MakeObject({{"Values", ToJson(type, settings.Value.Data())}, {"Schema", MakeSchema(type)},
				{"Problem", TextOrNull(settings.Problem)}}));
	}
	Json components = Json::MakeArray(), commands = Json::MakeArray();
	for (const ComponentType* type : session.Scene().Registry().All())
		if (type->Owner == (*plugin)->Id)
			components.Append(type->Name);
	for (const auto& command : session.Commands().All())
		if (command->Owner == (*plugin)->Id)
			commands.Append(command->Id);
	out.Set("Components", std::move(components));
	out.Set("Commands", std::move(commands));
	Json functions = Json::MakeArray();
	for (const ScriptFunction& function : session.ScriptFunctions())
		if (function.Owner == (*plugin)->Id)
			functions.Append(function.Name);
	out.Set("ForScripts", std::move(functions));
	return out;
}

Result<Json> SetForProject(Session& session, EditContext& edit, const SettingsArguments& arguments)
{
	const Result<const LoadedPlugin*> plugin = FindActive(session, arguments.Plugin);
	if (!plugin)
		return plugin.GetError();
	const auto found = (*plugin)->Settings.find(SettingsScope::Project);
	if (found == (*plugin)->Settings.end())
		return Error{std::format("the plugin {} has no settings for a project", arguments.Plugin)};
	if (!found->second.Problem.empty())
		return Error{std::format("what the project has set for {} cannot be read and would be lost: {}. Project.Set "
								 "with a new Settings in Plugins replaces it",
			arguments.Plugin, found->second.Problem)};
	const Type& type = found->second.Value.GetType();
	AnyValue changed(type, found->second.Value.Data());
	if (const Result<void> good = SetFields(type, changed.Data(), arguments.Values, arguments.Plugin); !good)
		return good.GetError();
	std::vector<PluginUse> uses = session.Project()->Plugins;
	const auto use = std::ranges::find(uses, arguments.Plugin, &PluginUse::Id);
	use->SettingsVersion = type.Version;
	use->Settings = ToJson(type, changed.Data());
	return SetUses(edit, uses);
}

} // namespace

void AddPluginCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<NoArguments>(
		{"Plugin.List", "Plugins there are",
			"The plugins that were found and those the project uses. State is Active, Failed (used, but not loaded; "
			"Problem says why) or Unused. Failures are mistakes in a plugin's code since it was loaded. Folders is "
			"where they are looked for."},
		[&](const NoArguments&) { return ListPlugins(session); });
	commands.AddEdit<UseArguments>(
		{"Plugin.Use", "Use plugin",
			"Has the project use a plugin, with those it needs, or do without it. Its commands and component types "
			"are there at once, and what a scene has of its components is kept when it goes. A plugin is a program: "
			"use only those you trust. If Problems comes back, it could not be loaded."},
		[&](EditContext& edit, const UseArguments& arguments) { return UsePlugin(session, edit, arguments); });
	commands.AddAction<PluginArguments>(
		{"Plugin.Reload", "Reload plugin",
			"Loads a plugin of the project anew, after it was built again or because it failed."},
		[&](const PluginArguments& arguments) -> Result<Json>
		{
			const Result<std::vector<Error>> problems = session.ReloadPlugin(arguments.Plugin);
			if (!problems)
				return problems.GetError();
			return Json::MakeObject({{"Problems", ToAnswer(*problems)}});
		});
	commands.AddQuery<PluginArguments>(
		{"Plugin.Read", "Read plugin",
			"What an active plugin brings: its Commands and Components, and its settings ForProject and ForUser with "
			"what is valid in them."},
		[&](const PluginArguments& arguments) { return ReadPlugin(session, arguments); });
	commands.AddEdit<SettingsArguments>(
		{"Plugin.SetForProject", "Change a plugin's settings",
			"Changes what a plugin has set for this project, all or none. Project.Save writes it."},
		[&](EditContext& edit, const SettingsArguments& arguments) { return SetForProject(session, edit, arguments); });
	commands.AddAction<SettingsArguments>(
		{"Plugin.SetForUser", "Change a plugin's settings on this computer",
			"Changes what a plugin has set for this user, for all projects, all or none. It is saved at once and "
			"cannot be undone."},
		[&](const SettingsArguments& arguments)
		{ return EmptyOr(session.Plugins().SetUserSettings(arguments.Plugin, arguments.Values)); });
}

} // namespace Engine::Editor
