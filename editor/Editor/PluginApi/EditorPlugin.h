#pragma once
// What a plugin can add to the editor: commands, which are at once menu entry, automation method and undo step, and
// what Engine/PluginApi/Plugin.h offers to games as well.
#include "Editor/Commands/CommandText.h"
#include "Engine/PluginApi/Plugin.h"

namespace Engine::Editor
{

// The scene that is open, to a command that edits it. All that one call does is one step of the history, and is taken
// back as a whole when the command returns an error. There is no other way to change a scene.
class EditAccess
{
public:
	static constexpr size_t AtEnd = static_cast<size_t>(-1);

	virtual ~EditAccess() = default;
	virtual const WorldView& Scene() const = 0;
	virtual AssetView& Assets() = 0;

	// The entity with this id, or an error that says it does not exist.
	virtual Result<Entity> Find(EntityId id) const = 0;
	virtual Result<Entity> Create(const std::string& name, Entity parent = Entity::None, size_t index = AtEnd) = 0;
	virtual void Delete(Entity entity) = 0; // With everything below it.
	virtual Result<Entity> Duplicate(Entity entity) = 0;
	virtual Result<void> Rename(Entity entity, const std::string& name) = 0;
	// Its Transform stays as it is, so it may jump.
	virtual Result<void> Move(Entity entity, Entity parent, size_t index = AtEnd) = 0;

	// Adds or replaces a component.
	template <class T>
	Result<void> Set(Entity entity, const T& value)
	{
		return SetComponent(entity, TypeKey<T>, &value);
	}
	// By name: an object with the path of each field and its new value, {"Position.y": 2}.
	virtual Result<void> SetFields(Entity entity, const std::string& component, const Json& values) = 0;
	virtual Result<void> RemoveComponent(Entity entity, const std::string& component) = 0;

protected:
	virtual Result<void> SetComponent(Entity entity, uint64_t type, const void* value) = 0;
};

class EditorRegistrar : public PluginRegistrar
{
public:
	// Command names are letters and digits: "Raise". Everywhere else it is called "<plugin>/Raise". The arguments are a
	// described struct; Note is what an agent gets to read, so say there what it cannot guess.
	//
	// run(EditAccess&, const A&) -> Result<Json>. Changes the scene, as one step that can be undone.
	template <class A, class Run>
	Result<void> AddEdit(const CommandText& text, Run run)
	{
		return AddCommand(text, CommandKind::Edit, TypeOf<A>(),
			[run = std::move(run)](EditAccess* edit, const void* arguments) -> Result<Json>
			{ return run(*edit, *static_cast<const A*>(arguments)); });
	}
	// run(const A&) -> Result<Json>. Does something that is no step of the history.
	template <class A, class Run>
	Result<void> AddAction(const CommandText& text, Run run)
	{
		return AddPlain<A>(text, CommandKind::Action, std::move(run));
	}
	// run(const A&) -> Result<Json>. Only tells something.
	template <class A, class Run>
	Result<void> AddQuery(const CommandText& text, Run run)
	{
		return AddPlain<A>(text, CommandKind::Query, std::move(run));
	}

protected:
	virtual Result<void> AddCommand(const CommandText& text, CommandKind kind, const Type& arguments,
		std::function<Result<Json>(EditAccess* edit, const void* arguments)> run) = 0;

private:
	template <class A, class Run>
	Result<void> AddPlain(const CommandText& text, CommandKind kind, Run run)
	{
		return AddCommand(text, kind, TypeOf<A>(),
			[run = std::move(run)](EditAccess*, const void* arguments) -> Result<Json>
			{ return run(*static_cast<const A*>(arguments)); });
	}
};

class EditorHost : public PluginHost
{
public:
	virtual const WorldView& Scene() const = 0;
	// Runs any command by its name, "Entity.Create", with its arguments as an object. Not from inside another command.
	virtual Result<Json> Run(std::string_view command, const Json& arguments) = 0;
};

// The base of the class in the editor's module. The one for games, if there is one, is loaded and started before it.
class EditorPlugin
{
public:
	virtual ~EditorPlugin() = default;
	virtual Result<void> Register(EditorRegistrar& registrar) = 0;
	virtual Result<void> Start(EditorHost&) { return {}; }
	virtual void SettingsChanged() {}
	virtual void Stop() {}
};

} // namespace Engine::Editor
