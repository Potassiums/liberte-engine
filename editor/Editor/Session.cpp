#include "Editor/Session.h"

#include "Editor/Commands/AnimationCommands.h"
#include "Editor/Commands/Answers.h"
#include "Editor/Commands/AssetCommands.h"
#include "Editor/Commands/AtmosphereCommands.h"
#include "Editor/Commands/EditorCommands.h"
#include "Editor/Commands/EntityCommands.h"
#include "Editor/Commands/EntityQueries.h"
#include "Editor/Commands/PhysicsCommands.h"
#include "Editor/Commands/PlayCommands.h"
#include "Editor/Commands/PluginCommands.h"
#include "Editor/Commands/ProjectCommands.h"
#include "Editor/Commands/RenderCommands.h"
#include "Editor/Commands/SessionCommands.h"
#include "Editor/Commands/SpriteCommands.h"
#include "Editor/Commands/ViewCommands.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Platform/Folders.h"
#include "Engine/Reflect/Value.h"
#include "Engine/World/Scene.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_set>

namespace Engine::Editor
{

Session::Session(ComponentRegistry& components, std::vector<System> systems, PluginFolders plugins)
	: m_Components(components),
	  m_Systems(std::move(systems))
{
	if (plugins.User.empty())
		plugins.User = UserFolder();
	const PluginTargets targets{
		m_Components, m_Systems, m_Assets, [this](const std::function<void(World&)>& run) { run(*m_World); }};
	m_Plugins = std::make_unique<EditorPlugins>(*this, targets, std::move(plugins));
	AddEntityCommands(m_Commands, m_Animations);
	AddEntityQueries(m_Commands, *this);
	AddSessionCommands(m_Commands, *this);
	AddViewCommands(m_Commands, *this);
	AddProjectCommands(m_Commands, *this);
	AddAssetCommands(m_Commands, *this);
	AddAnimationCommands(m_Commands, *this);
	AddAtmosphereCommands(m_Commands, *this);
	AddSpriteCommands(m_Commands, *this);
	AddPhysicsCommands(m_Commands, *this);
	AddPlayCommands(m_Commands, *this);
	AddRenderCommands(m_Commands, *this);
	AddPluginCommands(m_Commands, *this);
	AddEditorCommands(m_Commands, *this);
	Reset(std::make_unique<World>(m_Components));
}

Session::~Session()
{
	m_Game.reset(); // It may have components of plugins.
	m_Plugins.reset();
}

bool Session::IsModified() const
{
	return m_History.State() != m_SavedState || m_GroupChanges.TouchesScene();
}

bool Session::IsProjectModified() const
{
	return m_Project && ToJson(*m_Project) != m_SavedProject;
}

Result<AnyValue> Session::ReadArguments(const Command& command, const Json& arguments)
{
	AnyValue values(*command.Arguments);
	if (const Result<void> good = FromJson(*command.Arguments, values.Data(), arguments, command.Id); !good)
		return good.GetError();
	return values;
}

Result<Json> Session::Run(std::string_view command, const Json& arguments, const RunOptions& options)
{
	const Command* found = m_Commands.Find(command);
	if (!found)
		return Error{m_Commands.DescribeUnknown(command)};
	const Result<AnyValue> values = ReadArguments(*found, arguments);
	if (!values)
		return values.GetError();
	return Run(*found, *values, options);
}

// Nothing here throws on purpose, but a command that does must not take the user's unsaved work with it.
static Result<Json> RunGuarded(const Command& command, EditContext* edit, const void* arguments)
{
	try
	{
		return command.Run(edit, arguments);
	}
	catch (const std::exception& exception)
	{
		const Error error{std::format("{} failed by a mistake in its code: {}", command.Id, exception.what())};
		Log::Error("Command", "{}", error.Message);
		return error;
	}
}

Result<Json> Session::Run(const Command& command, const AnyValue& arguments, const RunOptions& options)
{
	m_RunDepth++;
	const bool isOfPlugin = !command.Owner.empty();
	Result<Json> result = command.Kind == CommandKind::Edit ? RunEdit(command, arguments, options)
															: RunGuarded(command, nullptr, arguments.Data());
	// After a plugin's command whoever ran it still holds the arguments, which need its code: Poll comes later.
	if (--m_RunDepth == 0 && !isOfPlugin)
		if (const std::vector<Error> problems = SyncPlugins(); result && result->IsObject() && !problems.empty())
			result->Set("Problems", ToAnswer(problems));
	return result;
}

Result<Json> Session::RunForPlugin(std::string_view command, const Json& arguments)
{
	if (m_IsStepping)
		return Error{
			std::format("{} was asked for in the middle of a game's step, where no commands can be run", command)};
	m_PluginDepth++;
	Result<Json> result = Run(command, arguments);
	m_PluginDepth--;
	return result;
}

Result<Json> Session::RunEdit(const Command& command, const AnyValue& arguments, const RunOptions& options)
{
	if (const Result<void> good = CheckNotPlaying(command.Id); !good)
		return good.GetError();
	if (m_IsEditing)
		return Error{std::format("{} was asked for in the middle of another edit. One that is running makes all its "
								 "changes through what it was given",
			command.Id)};

	EditContext edit(Edited());
	m_IsEditing = true;
	Result<Json> result = RunGuarded(command, &edit, arguments.Data());
	m_IsEditing = false;
	if (!result)
	{
		edit.Rollback();
		return result;
	}
	if (m_OpenGroups > 0)
		m_GroupChanges.Append(edit.TakeChanges());
	else
		m_History.Add(command.Label, edit.TakeChanges(), options.MergeKey, m_Selected);
	return result;
}

void Session::Reset(std::unique_ptr<World> world)
{
	m_World = std::move(world);
	m_ScenePath.clear();
	m_OpenGroups = 0;
	m_GroupChanges.Clear();
	m_Selected.clear();
	m_History.Clear();
	m_SavedState = m_History.State();
	ResetView();
}

void Session::ResetView()
{
	m_View = {};
	const Entity found = FindCamera(*m_World);
	if (found == Entity::None)
		return;
	const RenderCamera camera = CameraOf(*m_World, found, m_Animations);
	const vec3 ahead = camera.Rotation * vec3(0, 0, -1);
	if (camera.Lens.Kind != Projection::Orthographic || ahead.z > -0.999f)
		return;
	m_View.IsOrthographic = true;
	const float distance = camera.Lens.Height * 0.5f / std::tan(glm::radians(m_View.FieldOfView) * 0.5f);
	const vec3 center(camera.Position.x, camera.Position.y, 0);
	m_View.LookAt(center + vec3(0, 0, distance), center);
}

// --- plugins ---

std::vector<Error> Session::SyncPlugins()
{
	static const std::vector<PluginUse> s_None;
	const std::vector<PluginUse>& wanted = m_Project ? m_Project->Plugins : s_None;
	if (m_Game || m_PluginDepth > 0 || wanted == m_SyncedPlugins)
		return {};
	m_SyncedPlugins = wanted;
	return m_Plugins->Sync(m_ProjectFolder, m_SyncedPlugins);
}

Result<std::vector<Error>> Session::ReloadPlugin(const std::string& id)
{
	if (const Result<void> good = CheckNotPlaying("reloading a plugin"); !good)
		return good.GetError();
	if (const Result<void> good = CheckNoPluginIsRunning("Plugin.Reload"); !good)
		return good.GetError();
	if (!m_Project)
		return Error{std::string(NoProjectIsOpen)};
	if (std::ranges::find(m_Project->Plugins, id, &PluginUse::Id) == m_Project->Plugins.end())
		return Error{std::format("the project does not use a plugin '{}'. Plugin.Use adds one", id)};
	m_Plugins->Forget(id);
	m_SyncedPlugins = m_Project->Plugins;
	return m_Plugins->Sync(m_ProjectFolder, m_SyncedPlugins);
}

Result<void> Session::CheckNoPluginIsRunning(std::string_view before) const
{
	if (m_PluginDepth > 0)
		return Error{std::format(
			"{} may take plugins out, so none of them can ask for it while its own code is running", before)};
	return {};
}

void Session::Poll()
{
	m_Plugins->Poll();
	if (m_RunDepth == 0)
		static_cast<void>(SyncPlugins()); // What went wrong is in the log.
}

// --- projects ---

Result<void> Session::CreateProject(const std::filesystem::path& folder, const std::string& name, SceneStart start)
{
	if (const Result<void> good = CheckNotPlaying("creating a project"); !good)
		return good;
	std::error_code code;
	const std::filesystem::path whole = std::filesystem::weakly_canonical(folder, code);
	if (folder.empty() || code)
		return Error{std::format("'{}' cannot be the name of a folder", PathToUtf8(folder))};
	const std::filesystem::path file = whole / s_ProjectFileName;
	if (std::filesystem::exists(file, code))
		return Error{"there is a project already. Project.Open opens it", PathToUtf8(file)};
	ProjectSettings settings{.Name = name.empty() ? PathToUtf8(whole.filename()) : name};
	if (start != SceneStart::Empty)
	{
		// The folder may have been there before, with a scene in it.
		constexpr const char* Path = "Scenes/Main.scene";
		const std::filesystem::path scene = whole / Path;
		if (std::filesystem::exists(scene, code))
			return Error{"is there already, so the project cannot begin with a new one", PathToUtf8(scene)};
		World world(m_Components);
		Begin(world, start);
		if (const Result<void> good = SaveSceneFile(scene, world); !good)
			return good;
		settings.StartScene = Path;
	}
	if (const Result<void> good = SaveProjectFile(file, settings); !good)
		return good;
	const Result<std::vector<Error>> opened = OpenProject(whole);
	return opened ? Result<void>() : opened.GetError();
}

Result<std::vector<Error>> Session::OpenProject(const std::filesystem::path& path)
{
	if (const Result<void> good = CheckNotPlaying("opening a project"); !good)
		return good.GetError();
	if (const Result<void> good = CheckNoPluginIsRunning("Project.Open"); !good)
		return good.GetError();
	std::error_code code;
	const std::filesystem::path whole = std::filesystem::weakly_canonical(path, code);
	const std::filesystem::path folder = whole.filename() == s_ProjectFileName ? whole.parent_path() : whole;
	const std::filesystem::path file = folder / s_ProjectFileName;
	if (path.empty() || code || !std::filesystem::is_regular_file(file, code))
		return Error{
			std::format("there is no project: a project's folder contains a {}", s_ProjectFileName), PathToUtf8(path)};
	Result<ProjectSettings> settings = LoadProjectFile(file);
	if (!settings)
		return settings.GetError();

	m_Project = settings.Take();
	m_ProjectFolder = folder;
	m_SavedProject = ToJson(*m_Project);
	Reset(std::make_unique<World>(m_Components));
	// The plugins of the last one go before its folder does, and the new ones come before files are read that need
	// them.
	m_Assets.Close();
	m_Plugins->UnloadAll();
	m_SyncedPlugins.clear();
	std::vector<Error> all = SyncPlugins();
	const std::vector<Error> files = m_Assets.Open(folder);
	for (const Error& problem : files)
		Log::Warning("Assets", "{}", problem.Describe());
	all.insert(all.end(), files.begin(), files.end());
	Log::Info("Project", "Opened {} ({})", m_Project->Name, PathToUtf8(folder));
	if (m_Project->StartScene.empty())
		return all;

	// A start scene that cannot be opened is no reason to keep somebody out of the project.
	const Result<std::filesystem::path> scene = FindFile(m_Project->StartScene);
	Result<std::vector<Error>> problems = scene ? OpenScene(*scene) : Result<std::vector<Error>>(scene.GetError());
	if (problems)
		all.insert(all.end(), problems->begin(), problems->end());
	else
	{
		Log::Error("Project", "The start scene cannot be opened. {}", problems.GetError().Describe());
		all.push_back(problems.GetError());
	}
	return all;
}

Result<void> Session::SaveProject()
{
	if (!m_Project)
		return Error{std::string(NoProjectIsOpen)};
	// What is saved from now on may be more than an older version of a plugin understands.
	for (PluginUse& use : m_Project->Plugins)
		if (const LoadedPlugin* loaded = m_Plugins->Find(use.Id);
			loaded && CompareVersions(loaded->Version, use.Version) > 0)
			use.Version = loaded->Version;
	const std::filesystem::path file = m_ProjectFolder / s_ProjectFileName;
	if (const Result<void> good = SaveProjectFile(file, *m_Project); !good)
		return good;
	m_SavedProject = ToJson(*m_Project);
	m_History.EndMerging();
	Log::Info("Project", "Saved {}", PathToUtf8(file));
	return {};
}

Result<std::filesystem::path> Session::FindFile(const std::string& path) const
{
	if (m_Project)
		return FindInside(m_ProjectFolder, PathFromUtf8(path));
	std::error_code code;
	std::filesystem::path whole = std::filesystem::weakly_canonical(PathFromUtf8(path), code);
	if (path.empty() || code)
		return Error{std::format("'{}' cannot be the name of a file", path)};
	return whole;
}

std::string Session::NameFile(const std::filesystem::path& path) const
{
	return PathToUtf8(m_Project ? path.lexically_relative(m_ProjectFolder) : path);
}

// --- scenes ---

Result<void> Session::NewScene(SceneStart start)
{
	if (const Result<void> good = CheckNotPlaying("beginning a new scene"); !good)
		return good;
	auto world = std::make_unique<World>(m_Components);
	Begin(*world, start);
	Reset(std::move(world));
	return {};
}

// What the scene uses but is not there, each once.
static void FindMissingAssets(
	const World& world, const AssetDatabase& assets, const std::string& file, std::vector<Error>& problems)
{
	std::unordered_set<AssetId> told;
	for (const Entity entity : world.InOrder())
		for (const ComponentType* type : world.Registry().All())
			if (const void* component = world.TryGet(entity, *type))
				static_cast<void>(CheckAssets(
					type->Description, component,
					[&](AssetId id, const std::string& kind) -> Result<void>
					{
						if (const Result<const AssetEntry*> found = assets.Expect(id, kind);
							!found && told.insert(id).second)
							problems.push_back({std::format("\"{}\" and maybe others: {}: {}", world.NameOf(entity),
													type->Name, found.GetError().Message),
								file});
						return {};
					},
					type->Name));
}

Result<std::vector<Error>> Session::OpenScene(const std::filesystem::path& path)
{
	if (const Result<void> good = CheckNotPlaying("opening a scene"); !good)
		return good.GetError();
	Result<LoadedScene> scene = LoadSceneFile(path, m_Components);
	if (!scene)
		return scene.GetError();
	Reset(std::move(scene->Content));
	m_ScenePath = path;
	FindMissingAssets(*m_World, m_Assets, PathToUtf8(path), scene->Problems);
	for (const Error& problem : scene->Problems)
		Log::Warning("Scene", "{}", problem.Describe());
	Log::Info("Scene", "Opened {} ({} entities)", PathToUtf8(path), m_World->Count());
	return std::move(scene->Problems);
}

Result<void> Session::SaveScene(const std::filesystem::path& path)
{
	if (const Result<void> good = CheckNoGroupIsOpen("saving"); !good)
		return good;
	if (const Result<void> good = SaveSceneFile(path, *m_World); !good)
		return good;
	m_ScenePath = path;
	m_History.EndMerging();
	m_SavedState = m_History.State();
	Log::Info("Scene", "Saved {}", PathToUtf8(path));
	return {};
}

// --- history ---

Result<std::string> Session::Undo()
{
	if (const Result<void> good = CheckNotPlaying("undoing"); !good)
		return good.GetError();
	if (const Result<void> good = CheckNoGroupIsOpen("undoing"); !good)
		return good.GetError();
	if (!m_History.CanUndo())
		return Error{"there is nothing to undo"};
	m_History.Undo(Edited(), m_Selected);
	return m_History.Steps()[m_History.Position()].Label;
}

Result<std::string> Session::Redo()
{
	if (const Result<void> good = CheckNotPlaying("redoing"); !good)
		return good.GetError();
	if (const Result<void> good = CheckNoGroupIsOpen("redoing"); !good)
		return good.GetError();
	if (!m_History.CanRedo())
		return Error{"there is nothing to redo"};
	m_History.Redo(Edited(), m_Selected);
	return m_History.Steps()[m_History.Position() - 1].Label;
}

void Session::BeginGroup(std::string label)
{
	if (m_OpenGroups++ > 0)
		return;
	m_GroupLabel = std::move(label);
	m_GroupSelected = m_Selected;
}

Result<void> Session::EndGroup()
{
	if (m_OpenGroups == 0)
		return Error{"no group is open. Edit.BeginGroup opens one"};
	if (--m_OpenGroups == 0)
		m_History.Add(std::move(m_GroupLabel), std::exchange(m_GroupChanges, {}), {}, m_GroupSelected);
	return {};
}

Result<void> Session::CancelGroup()
{
	if (m_OpenGroups == 0)
		return Error{"no group is open. Edit.BeginGroup opens one"};
	m_OpenGroups = 0;
	std::exchange(m_GroupChanges, {}).Undo(Edited());
	m_Selected = m_GroupSelected;
	return {};
}

Result<void> Session::CheckNoGroupIsOpen(std::string_view before) const
{
	if (m_OpenGroups > 0)
		return Error{
			std::format("the group \"{}\" is still open. Close it with Edit.EndGroup or Edit.CancelGroup before {}",
				m_GroupLabel, before)};
	return {};
}

// --- what the user looks at ---

std::vector<EntityId> Session::Selected() const
{
	std::vector<EntityId> found;
	for (const EntityId id : m_Selected)
		if (Shown().Find(id) != Entity::None)
			found.push_back(id);
	return found;
}

// --- playing ---

Result<void> Session::StartGame(bool isPaused)
{
	if (m_Game)
		return Error{"the game is already being played. Play.Stop ends it"};
	if (const Result<void> good = CheckNoGroupIsOpen("playing"); !good)
		return good;
	const ProjectSettings settings = m_Project.value_or(ProjectSettings());
	m_Game = std::make_unique<Simulation>(m_World->Copy(), m_Assets, settings, m_Systems);
	m_IsPaused = isPaused;
	Log::Info("Play", "Started{}", isPaused ? ", paused" : "");
	return {};
}

Result<void> Session::StopGame()
{
	if (const Result<void> good = CheckPlaying(); !good)
		return good;
	Log::Info("Play", "Stopped after {} steps", m_Game->StepCount());
	m_Game.reset();
	return {};
}

Result<void> Session::PauseGame(bool isPaused)
{
	const Result<void> good = CheckPlaying();
	if (good)
		m_IsPaused = isPaused;
	return good;
}

Result<void> Session::StepGame(int frames)
{
	if (const Result<void> good = PauseGame(true); !good)
		return good;
	m_IsStepping = true;
	for (int i = 0; i < frames; i++)
		m_Game->Step();
	m_IsStepping = false;
	return {};
}

Result<void> Session::SendInput(const std::vector<InputEvent>& events)
{
	if (const Result<void> good = CheckPlaying(); !good)
		return good;
	for (const InputEvent& event : events)
		m_Game->Push(event);
	return {};
}

Result<void> Session::MovePointer(vec2 to)
{
	if (const Result<void> good = CheckPlaying(); !good)
		return good;
	std::vector<InputEvent> events;
	AppendPointerEvents(m_Game->Input().Pointer(), to, events);
	return SendInput(events);
}

void Session::Advance(double seconds)
{
	if (!m_Game || m_IsPaused)
		return;
	m_IsStepping = true;
	m_Game->Advance(seconds);
	m_IsStepping = false;
}

Result<SceneRenderer*> Session::Renderer()
{
	if (m_Renderer)
		return m_Renderer.get();
#ifdef NDEBUG
	constexpr bool isChecked = false;
#else
	constexpr bool isChecked = true;
#endif
	Result<std::unique_ptr<GraphicsDevice>> card =
		GraphicsDevice::Create({.Adapter = "", .Validation = isChecked, .SurfaceExtensions = {}});
	if (!card)
		return card.GetError();
	Result<std::unique_ptr<SceneRenderer>> renderer = SceneRenderer::Create(**card, m_Assets);
	if (!renderer)
		return renderer.GetError();
	m_Card = card.Take();
	m_Renderer = renderer.Take();
	return m_Renderer.get();
}

Result<void> Session::CheckNotPlaying(std::string_view before) const
{
	if (m_Game)
		return Error{std::format(
			"the game is being played, and what is changed now would be gone with it. Play.Stop has to come before {}",
			before)};
	return {};
}

Result<void> Session::CheckPlaying() const
{
	if (!m_Game)
		return Error{"no game is being played. Play.Start starts it"};
	return {};
}

} // namespace Engine::Editor
