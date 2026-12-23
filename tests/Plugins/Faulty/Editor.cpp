#include "Editor/PluginApi/EditorPlugin.h"
#include "Engine/PluginApi/PluginExport.h"
#include "Fault.h"

namespace Faulty
{

using namespace Engine;
using namespace Engine::Editor;

class FaultyEditor final : public EditorPlugin
{
public:
	FaultyEditor() { ThrowIn("EditorConstructor"); }
	Result<void> Register(EditorRegistrar& registrar) override
	{
		Result<void> good =
			registrar.AddEdit<NoArguments>({"Edit", "Fail halfway", "Makes an entity, and may fail then."},
				[](EditAccess& edit, const NoArguments&) -> Result<Json>
				{
					const Result<Entity> entity = edit.Create("Half");
					ThrowIn("Edit");
					edit.Delete(*entity);
					if (IsChosen("DeadEntity"))
						edit.Delete(*entity);
					return Json::MakeObject();
				});
		if (!good)
			return good;
		good = registrar.AddEdit<NoArguments>(
			{"RunInside", "Edit in an edit", "Runs another edit in the middle of this one."},
			[this](EditAccess&, const NoArguments&) { return m_Host->Run("Entity.Create", Json::MakeObject()); });
		if (!good)
			return good;
		good = registrar.AddAction<NoArguments>({"Leave", "Leave", "Has the project do without this plugin."},
			[this](const NoArguments&)
			{ return m_Host->Run("Plugin.Use", Json::MakeObject({{"Plugin", "example.faulty"}, {"IsUsed", false}})); });
		if (!good)
			return good;
		good = registrar.AddSystem({"Stop", [this](PluginStep&)
			{
				if (!IsChosen("StopInStep"))
					return;
				if (const Result<Json> stopped = m_Host->Run("Play.Stop", Json::MakeObject()); !stopped)
					throw std::runtime_error(stopped.GetError().Message);
			}});
		if (!good)
			return good;
		ThrowIn("EditorRegister");
		return registrar.AddAction<NoArguments>({"Task", "Fail elsewhere", "Begins a task that may fail."},
			[this](const NoArguments&) -> Result<Json>
			{
				m_Host->RunTask("Fail", [](std::stop_token) { ThrowIn("Task"); }, [] { ThrowIn("Done"); });
				return Json::MakeObject();
			});
	}
	Result<void> Start(EditorHost& host) override
	{
		m_Host = &host;
		ThrowIn("EditorStart");
		return {};
	}
	void SettingsChanged() override { ThrowIn("EditorSettingsChanged"); }
	void Stop() override { ThrowIn("EditorStop"); }

private:
	EditorHost* m_Host = nullptr;
};

} // namespace Faulty

ENGINE_EDITOR_PLUGIN(Faulty::FaultyEditor)
