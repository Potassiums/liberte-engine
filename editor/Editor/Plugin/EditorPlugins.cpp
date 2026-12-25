#include "Editor/Plugin/EditorPlugins.h"

#include "Editor/Session.h"
#include "Engine/Plugin/WorldPort.h"

#include <format>
#include <optional>

namespace Engine::Editor
{

namespace
{

class EditPort final : public EditAccess
{
public:
	explicit EditPort(EditContext& edit)
		: m_Edit(edit),
		  m_Scene(const_cast<World&>(edit.Scene())) // Given on as a view, which changes nothing.
	{
	}
	const WorldView& Scene() const override { return m_Scene; }
	AssetView& Assets() override { return m_Edit.Assets(); }
	Result<Entity> Find(EntityId id) const override { return m_Edit.Find(id); }
	Result<Entity> Create(const std::string& name, Entity parent, size_t index) override
	{
		return m_Edit.Create(name, m_Scene.CheckedOrNone(parent), index);
	}
	void Delete(Entity entity) override { m_Edit.Delete(m_Scene.Checked(entity)); }
	Result<Entity> Duplicate(Entity entity) override
	{
		const Result<std::vector<Entity>> copies = m_Edit.Duplicate({m_Scene.Checked(entity)});
		return copies ? Result<Entity>(copies->front()) : copies.GetError();
	}
	Result<void> Rename(Entity entity, const std::string& name) override
	{
		return m_Edit.Rename(m_Scene.Checked(entity), name);
	}
	Result<void> Move(Entity entity, Entity parent, size_t index) override
	{
		return m_Edit.Move(m_Scene.Checked(entity), m_Scene.CheckedOrNone(parent), index);
	}
	Result<void> SetFields(Entity entity, const std::string& component, const Json& values) override
	{
		return m_Edit.SetFields(m_Scene.Checked(entity), component, values);
	}
	Result<void> RemoveComponent(Entity entity, const std::string& component) override
	{
		return m_Edit.RemoveComponent(m_Scene.Checked(entity), component);
	}

protected:
	Result<void> SetComponent(Entity entity, uint64_t key, const void* value) override
	{
		const ComponentType* type = m_Edit.Scene().Registry().FindKey(key);
		if (!type)
			return Error{"a component was to be set that nobody has registered"};
		return m_Edit.SetComponent(m_Scene.Checked(entity), *type, value);
	}

private:
	EditContext& m_Edit;
	WorldPort m_Scene;
};

// The commands of a plugin, besides all that its module for games could register as well.
class EditorIntake final : public RegistrarOn<EditorRegistrar>
{
public:
	EditorIntake(
		PluginTargets& targets, LoadedPlugin& plugin, std::shared_ptr<PluginModule> module, CommandRegistry& commands)
		: RegistrarOn(PluginIntake(targets, plugin, module)),
		  m_Plugin(plugin),
		  m_Module(std::move(module)),
		  m_Commands(commands)
	{
	}

protected:
	Result<void> AddCommand(const CommandText& text, CommandKind kind, const Type& arguments,
		std::function<Result<Json>(EditAccess*, const void*)> run) override
	{
		return m_Commands.AddOf(m_Plugin.Id, text, kind, arguments,
			Runner{m_Module, m_Plugin.Guard, std::format("the command {}", text.Id), std::move(run)});
	}

private:
	struct Runner
	{
		std::shared_ptr<PluginModule> Module; // Has to be there until Run is gone, and the last member goes first.
		std::shared_ptr<PluginGuard> Guard;
		std::string Part;
		std::function<Result<Json>(EditAccess*, const void*)> Run;

		Result<Json> operator()(EditContext* edit, const void* arguments) const
		{
			std::optional<EditPort> port;
			if (edit)
				port.emplace(*edit);
			return Guard->Get<Json>(Part, [&] { return Run(port ? &*port : nullptr, arguments); });
		}
	};
	LoadedPlugin& m_Plugin;
	std::shared_ptr<PluginModule> m_Module;
	CommandRegistry& m_Commands;
};

class EditorHostPort final : public HostOn<EditorHost>
{
public:
	EditorHostPort(PluginTargets& targets, LoadedPlugin& plugin, std::filesystem::path cache, Session& session)
		: HostOn(targets, plugin, std::move(cache)),
		  m_Session(session)
	{
	}
	const WorldView& Scene() const override
	{
		// Another one when another scene was opened. Given on as a view, which changes nothing.
		m_Scene.emplace(const_cast<World&>(m_Session.Scene()));
		return *m_Scene;
	}
	Result<Json> Run(std::string_view command, const Json& arguments) override
	{
		return m_Session.RunForPlugin(command, arguments);
	}

private:
	Session& m_Session;
	mutable std::optional<WorldPort> m_Scene;
};

struct EditorPart final : PluginExtra
{
	std::unique_ptr<EditorHost> Host;
	std::unique_ptr<EditorPlugin> Object; // Goes before its host.
	bool IsStarted = false;
};

EditorPart* PartOf(LoadedPlugin& plugin)
{
	return static_cast<EditorPart*>(plugin.Extra.get());
}

} // namespace

EditorPlugins::EditorPlugins(Session& session, PluginTargets targets, PluginFolders folders)
	: PluginLoader(std::move(targets), std::move(folders)),
	  m_Session(session)
{
}

Result<void> EditorPlugins::LoadMore(LoadedPlugin& plugin, const PluginManifest& manifest)
{
	if (manifest.Editor.empty())
		return {};
	Result<std::shared_ptr<PluginModule>> module = PluginModule::Open(plugin.Folder, manifest.Editor, CopyFolder());
	if (!module)
		return module.GetError();
	plugin.Modules.push_back(*module);
	const auto create = (*module)->Find<EditorPlugin* (*)()>(s_EditorPluginCreateFunction);
	if (!create)
		return Error{"its module for the editor has no ENGINE_EDITOR_PLUGIN in it"};
	plugin.Extra = std::make_unique<EditorPart>();
	EditorPart& part = *PartOf(plugin);
	EditorIntake registrar(Targets(), plugin, *module, m_Session.Commands());
	Result<void> good = plugin.Guard->Run("the beginning of the editor's part",
		[&]() -> Result<void>
		{
			part.Object.reset(create());
			return part.Object->Register(registrar);
		});
	if (!good)
		return good;
	part.Host = std::make_unique<EditorHostPort>(Targets(), plugin, CacheOf(plugin), m_Session);
	good = plugin.Guard->Run("the start of the editor's part", [&] { return part.Object->Start(*part.Host); });
	part.IsStarted = good.IsOk();
	return good;
}

void EditorPlugins::StopMore(LoadedPlugin& plugin)
{
	EditorPart* part = PartOf(plugin);
	if (part && std::exchange(part->IsStarted, false))
		static_cast<void>(plugin.Guard->Run("the end of the editor's part",
			[&]() -> Result<void>
			{
				part->Object->Stop();
				return {};
			}));
}

void EditorPlugins::RemoveMore(LoadedPlugin& plugin)
{
	m_Session.Commands().RemoveOwner(plugin.Id);
}

void EditorPlugins::TellSettingsChanged(LoadedPlugin& plugin)
{
	EditorPart* part = PartOf(plugin);
	if (part && part->IsStarted)
		static_cast<void>(plugin.Guard->Run("the change of settings in the editor's part",
			[&]() -> Result<void>
			{
				part->Object->SettingsChanged();
				return {};
			}));
}

} // namespace Engine::Editor
