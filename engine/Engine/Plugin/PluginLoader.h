#pragma once
// Finds the plugins a project needs, loads them in the right order and takes them out again without a trace. The editor
// and an exported game both use it; the editor adds what its own modules bring (EditorPlugins.h).
#include "Engine/Game/Simulation.h"
#include "Engine/Plugin/PluginGuard.h"
#include "Engine/Plugin/PluginManifest.h"
#include "Engine/Plugin/PluginModule.h"
#include "Engine/Plugin/PluginTasks.h"
#include "Engine/PluginApi/Plugin.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>

namespace Engine
{

// Where what plugins bring goes to.
struct PluginTargets
{
	ComponentRegistry& Components;
	std::vector<System>& Systems;           // Of the games that begin from now on.
	std::vector<ScriptFunction>& Functions; // Likewise: for their scripts.
	AssetDatabase& Assets;
	// Calls run for every world that may have components of plugins.
	std::function<void(const std::function<void(World& world)>& run)> EachWorld;
};

struct PluginFolders
{
	std::vector<std::filesystem::path> Places; // Where plugins are looked for, besides the project.
	std::filesystem::path User;                // Where settings, caches and copies of modules go: UserFolder().
};

struct PluginSettings
{
	AnyValue Value;
	std::string Problem; // Why what was saved could not be read. The values are the defaults then.
};

// What a program adds to a plugin that is running: the editor its part for the editor.
class PluginExtra
{
public:
	virtual ~PluginExtra() = default;
};

// A plugin that is running, or is on its way there or back.
struct LoadedPlugin
{
	std::string Id;
	std::string Version;
	std::filesystem::path Folder;
	std::vector<std::string> Needs;
	PluginUse Use; // What the project says about it.
	std::filesystem::path UserSettings;

	// From here on in the order in which they are made. All that comes after the modules may need their code to go
	// away.
	std::shared_ptr<PluginGuard> Guard;
	std::vector<std::shared_ptr<PluginModule>> Modules;
	std::map<SettingsScope, PluginSettings> Settings;
	std::unique_ptr<PluginTasks> Tasks;
	std::unique_ptr<PluginHost> Host;
	std::unique_ptr<Plugin> Object; // The part for games; null if it has none.
	bool IsStarted = false;
	std::unique_ptr<PluginExtra> Extra;
};

struct PluginStatus
{
	std::string Id;
	PluginManifest Manifest;      // Of the one that was found; without an id if none was.
	std::filesystem::path Folder; // Likewise.
	bool IsUsed = false;          // By the project.
	bool IsActive = false;
	std::string Problem; // Why it is not active though it is used.
	std::vector<std::string> Failures;
};

class PluginLoader
{
public:
	PluginLoader(PluginTargets targets, PluginFolders folders);
	virtual ~PluginLoader();
	PluginLoader(const PluginLoader&) = delete;
	PluginLoader& operator=(const PluginLoader&) = delete;

	// Loads what the project uses and is not loaded yet, takes out what it does not use any more, with whatever needs
	// that, and tells the others what the project has set for them. Returns what went wrong; the others work. Nothing
	// of the plugins may be running: no game, no command.
	std::vector<Error> Sync(const std::filesystem::path& project, const std::vector<PluginUse>& uses);
	// Told by Sync how many of those that are used it is done with, and how many there are.
	void FollowLoading(std::function<void(size_t done, size_t all)> follower) { m_Follower = std::move(follower); }
	void UnloadAll();
	// Takes it out, with what needs it, and lets Sync try it once more even if the program ended while it was loaded.
	void Forget(const std::string& id);

	void Look(const std::filesystem::path& project); // For what was added to the folders or taken away.
	// The folders in which that is done. `project` may be empty.
	std::vector<std::filesystem::path> Places(const std::filesystem::path& project) const;
	std::vector<PluginStatus> List() const;
	const LoadedPlugin* Find(std::string_view id) const; // Null: it is not active.
	// Changes those of the user, as SetFields, and saves them.
	Result<void> SetUserSettings(const std::string& id, const Json& values);

	// To be called again and again on the main thread: tells plugins what they were waiting for.
	void Poll();
	bool HasTasks() const;

protected:
	// What the program adds to a plugin. The part for games was registered and started already, or is not stopped yet.
	virtual Result<void> LoadMore(LoadedPlugin&, const PluginManifest&) { return {}; }
	virtual void StopMore(LoadedPlugin&) {}
	virtual void RemoveMore(LoadedPlugin&) {} // Takes out what it registered.
	virtual void TellSettingsChanged(LoadedPlugin&) {}

	PluginTargets& Targets() { return m_Targets; }
	std::filesystem::path CopyFolder() const { return m_Folders.User / "PluginModules"; }
	std::filesystem::path CacheOf(const LoadedPlugin& plugin) const
	{
		return m_Folders.User / "PluginCaches" / plugin.Id;
	}

private:
	struct Known // Of the plugins that are used or were found.
	{
		std::optional<FoundPlugin> Found;
		bool IsUsed = false;
		std::string Problem;
	};
	Result<void> LoadWithNeeds(const std::string& id, std::vector<std::string>& path);
	Result<void> Load(const FoundPlugin& found, const PluginUse& use);
	Result<void> LoadParts(LoadedPlugin& plugin, const PluginManifest& manifest);
	Result<void> Check(const FoundPlugin& found, const PluginUse& use) const;
	void UnloadLast();
	void UnloadFrom(size_t first); // It and all that came later, which may need it.
	// Written while a plugin is loaded. One that is there without a program that wrote it: that one did not survive it.
	std::filesystem::path MarkerOf(const std::string& id) const { return m_Folders.User / "PluginsBeingLoaded" / id; }
	void SettingsHaveChanged(LoadedPlugin& plugin);
	LoadedPlugin* FindLoaded(std::string_view id) const;

	PluginTargets m_Targets;
	PluginFolders m_Folders;
	std::map<std::string, Known> m_Known;
	std::function<void(size_t done, size_t all)> m_Follower;
	std::vector<PluginUse> m_Uses;
	std::vector<std::unique_ptr<LoadedPlugin>> m_Loaded; // In the order in which they were.
};

// Takes in what a plugin registers, for a registrar of the engine's or the editor's.
class PluginIntake
{
public:
	PluginIntake(PluginTargets& targets, LoadedPlugin& plugin, std::shared_ptr<PluginModule> module)
		: m_Targets(targets),
		  m_Plugin(plugin),
		  m_Module(std::move(module))
	{
	}
	Result<void> AddComponent(const Type& type);
	Result<void> AddSystem(PluginSystem system);
	Result<void> AddFunction(PluginFunction function);
	Result<void> AddImporter(AssetImporter importer);
	Result<void> AddProvider(std::unique_ptr<AssetProvider> provider);
	Result<void> AddSettings(const Type& type, SettingsScope scope);

private:
	PluginTargets& m_Targets;
	LoadedPlugin& m_Plugin;
	std::shared_ptr<PluginModule> m_Module;
};

// Implements the registrar's functions by an intake; Base is PluginRegistrar or EditorRegistrar.
template <class Base>
class RegistrarOn : public Base
{
public:
	explicit RegistrarOn(PluginIntake intake)
		: m_Intake(std::move(intake))
	{
	}
	Result<void> AddSystem(PluginSystem system) override { return m_Intake.AddSystem(std::move(system)); }
	Result<void> AddImporter(AssetImporter importer) override { return m_Intake.AddImporter(std::move(importer)); }
	Result<void> AddProvider(std::unique_ptr<AssetProvider> provider) override
	{
		return m_Intake.AddProvider(std::move(provider));
	}

protected:
	Result<void> AddComponent(const Type& type) override { return m_Intake.AddComponent(type); }
	Result<void> AddFunction(PluginFunction function) override { return m_Intake.AddFunction(std::move(function)); }
	Result<void> AddSettings(const Type& type, SettingsScope scope) override
	{
		return m_Intake.AddSettings(type, scope);
	}

private:
	PluginIntake m_Intake;
};

// The same for the host; Base is PluginHost or EditorHost.
void LogForPlugin(const LoadedPlugin& plugin, PluginHost::Level level, std::string_view message);
template <class Base>
class HostOn : public Base
{
public:
	HostOn(PluginTargets& targets, LoadedPlugin& plugin, std::filesystem::path cache)
		: m_Targets(targets),
		  m_Plugin(plugin),
		  m_Cache(std::move(cache))
	{
	}
	void Log(PluginHost::Level level, std::string_view message) override { LogForPlugin(m_Plugin, level, message); }
	const std::filesystem::path& Folder() const override { return m_Plugin.Folder; }
	std::filesystem::path CacheFolder() override
	{
		std::error_code ignored;
		std::filesystem::create_directories(m_Cache, ignored);
		return m_Cache;
	}
	AssetView& Assets() override { return m_Targets.Assets; }
	void RunTask(std::string name, std::function<void(std::stop_token)> work, std::function<void()> done) override
	{
		m_Plugin.Tasks->Add(std::move(name), std::move(work), std::move(done));
	}

protected:
	const void* ReadSettings(uint64_t type, SettingsScope scope) const override
	{
		const auto found = m_Plugin.Settings.find(scope);
		const bool isRight = found != m_Plugin.Settings.end() && found->second.Value.GetType().Key == type;
		if (!isRight)
			throw std::logic_error("Settings was asked for something that AddSettings was not given for this scope");
		return found->second.Value.Data();
	}

private:
	PluginTargets& m_Targets;
	LoadedPlugin& m_Plugin;
	std::filesystem::path m_Cache;
};

} // namespace Engine
