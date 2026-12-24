#pragma once
// What a plugin is, and what it can add to the engine. docs/PLUGIN.md tells the whole story.
//
// A plugin links engine_base, which has values, files, pictures and described types, and reaches everything else
// through the interfaces it is given here. Its module for games knows this header only, the one for the editor also
// Editor/PluginApi/EditorPlugin.h.
#include "Engine/Assets/Asset.h"
#include "Engine/Input/InputMap.h"
#include "Engine/PluginApi/AudioView.h"
#include "Engine/PluginApi/PhysicsView.h"
#include "Engine/PluginApi/WorldAccess.h"
#include "Engine/Reflect/Type.h"

#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <string_view>
#include <type_traits>

namespace Engine
{

// What a system gets in each step of a game.
struct PluginStep
{
	WorldAccess& World;
	AssetView& Assets;
	const InputView& Input;
	const PhysicsView& Physics;
	AudioAccess& Audio;
	float Seconds = 0; // How long the step is. Never ask a clock instead: the same input has to give the same game.
	uint64_t Step = 0; // From 1.
};

// Does something in every step of a game.
struct PluginSystem
{
	std::string Name; // Letters and digits: "Wind".
	// It is copied for each game, so what it holds by value begins anew with each.
	std::function<void(PluginStep& step)> Run;
	// The names of systems it comes after or before: "Animation" is the engine's, "example.other/Wind" a plugin's. With
	// neither it comes last.
	std::string After = {};
	std::string Before = {};
};

// Something that scripts can call: PluginRegistrar::AddFunction makes one.
struct PluginFunction
{
	std::string Name;                // Letters and digits: "Blow".
	std::string Note;                // Is shown to whoever writes a script.
	const Type* Arguments = nullptr; // Null: it takes nothing.
	const Type* Answer = nullptr;    // Null: it gives nothing back.
	std::function<Result<void>(PluginStep& step, const void* arguments, void* answer)> Run;
};

enum class SettingsScope : uint8_t
{
	Project, // Saved with the project, the same for everybody who works on it.
	User,    // Of this user on this computer, for all projects: where something is installed, say.
};

// Takes in what a plugin has. What it refuses says what is wrong; return that from Register, and the plugin is taken
// out again as a whole.
class PluginRegistrar
{
public:
	virtual ~PluginRegistrar() = default;

	// A described struct. Files, the inspector, Lua and automation follow from the description. It is called
	// "<plugin>/<name>" everywhere.
	template <class T>
	Result<void> AddComponent()
	{
		return AddComponent(TypeOf<T>());
	}
	virtual Result<void> AddSystem(PluginSystem system) = 0;
	// Something for scripts. What it takes and what it gives back are described structs, or void:
	//     registrar.AddFunction<Gust, Damage>("Blow", "Blows once", [](PluginStep& step, const Gust& gust) { ... });
	// A script writes Plugins["<plugin>"].Blow{ Strength = 3 }, may leave out any field, and gets a table with those of
	// the answer. An error from here (`run` gives back a Result<Damage>) stops that script and tells its author.
	template <class Arguments, class Answer, class Run>
	Result<void> AddFunction(std::string name, std::string note, Run run)
	{
		PluginFunction function{.Name = std::move(name), .Note = std::move(note)};
		if constexpr (!std::is_void_v<Arguments>)
			function.Arguments = &TypeOf<Arguments>();
		if constexpr (!std::is_void_v<Answer>)
			function.Answer = &TypeOf<Answer>();
		function.Run = [run = std::move(run)](PluginStep& step, [[maybe_unused]] const void* arguments,
						   [[maybe_unused]] void* answer) -> Result<void>
		{
			const auto call = [&]() -> Result<Answer>
			{
				if constexpr (std::is_void_v<Arguments>)
					return run(step);
				else
					return run(step, *static_cast<const Arguments*>(arguments));
			};
			Result<Answer> result = call();
			if (!result)
				return result.GetError();
			if constexpr (!std::is_void_v<Answer>)
				*static_cast<Answer*>(answer) = std::move(*result);
			return {};
		};
		return AddFunction(std::move(function));
	}
	// Reads files of the project. Its kind is one of the engine's or begins with the plugin's id and a slash.
	virtual Result<void> AddImporter(AssetImporter importer) = 0;
	virtual Result<void> AddProvider(std::unique_ptr<AssetProvider> provider) = 0;
	// A described struct, one for each scope. PluginHost::Settings reads it.
	template <class T>
	Result<void> AddSettings(SettingsScope scope)
	{
		return AddSettings(TypeOf<T>(), scope);
	}

protected:
	virtual Result<void> AddComponent(const Type& type) = 0;
	virtual Result<void> AddFunction(PluginFunction function) = 0;
	virtual Result<void> AddSettings(const Type& type, SettingsScope scope) = 0;
};

// The engine, as a plugin that is running sees it. To be used from the main thread only, except for Log.
class PluginHost
{
public:
	virtual ~PluginHost() = default;

	enum class Level : uint8_t
	{
		Debug,
		Info,
		Warning,
		Error,
	};
	virtual void Log(Level level, std::string_view message) = 0; // From any thread.

	virtual const std::filesystem::path& Folder() const = 0; // Where the plugin lies. To read only.
	// For what it wants to keep on this computer and can do without. Made when it is asked for.
	virtual std::filesystem::path CacheFolder() = 0;

	virtual AssetView& Assets() = 0;
	// As they are now. T has to be what was given to AddSettings for this scope.
	template <class T>
	const T& Settings(SettingsScope scope) const
	{
		return *static_cast<const T*>(ReadSettings(TypeKey<T>, scope));
	}

	// Does `work` on a thread of its own and `done` on the main thread later. When the plugin has to stop, `stop` says
	// so, and the work has to end soon: everybody waits for it. `done` is not called any more then.
	virtual void RunTask(
		std::string name, std::function<void(std::stop_token stop)> work, std::function<void()> done = {}) = 0;

protected:
	virtual const void* ReadSettings(uint64_t type, SettingsScope scope) const = 0;
};

// The base of the plugin's class. An exception that leaves one of these functions, or anything that was registered, is
// caught and told to the user; it never goes on into the engine.
class Plugin
{
public:
	virtual ~Plugin() = default;
	virtual Result<void> Register(PluginRegistrar& registrar) = 0;
	virtual Result<void> Start(PluginHost&) { return {}; } // The host stays there until after Stop.
	virtual void SettingsChanged() {}
	virtual void Stop() {}
};

} // namespace Engine
