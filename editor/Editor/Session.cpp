#include "Editor/Session.h"
#include "Engine/Core/Hash.h"

#include "Editor/Commands/AnimationCommands.h"
#include "Editor/Commands/AnimationGraphCommands.h"
#include "Editor/Commands/Answers.h"
#include "Editor/Commands/AssetCommands.h"
#include "Editor/Commands/AtmosphereCommands.h"
#include "Editor/Commands/EditorCommands.h"
#include "Editor/Commands/EntityCommands.h"
#include "Editor/Commands/EntityQueries.h"
#include "Editor/Commands/FileCommands.h"
#include "Editor/Commands/InterfaceCommands.h"
#include "Editor/Commands/MeshCommands.h"
#include "Editor/Commands/ParticleCommands.h"
#include "Editor/Commands/PhysicsCommands.h"
#include "Editor/Commands/PlayCommands.h"
#include "Editor/Commands/PluginCommands.h"
#include "Editor/Commands/PrefabCommands.h"
#include "Editor/Commands/ProjectCommands.h"
#include "Editor/Commands/RenderCommands.h"
#include "Editor/Commands/ScriptCommands.h"
#include "Editor/Commands/SessionCommands.h"
#include "Editor/Commands/ShaderCommands.h"
#include "Editor/Commands/SoundCommands.h"
#include "Editor/Commands/SpriteCommands.h"
#include "Editor/Commands/ViewCommands.h"
#include "Editor/Desktop.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Text.h"
#include "Engine/Platform/Folders.h"
#include "Engine/Reflect/Value.h"
#include "Engine/World/Scene.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <random>
#include <unordered_set>

namespace Engine::Editor
{

Session::Session(ComponentRegistry& components, std::vector<System> systems, PluginFolders plugins)
	: m_Components(components),
	  m_Systems(std::move(systems)),
	  m_Trash(MoveToTrash)
{
	if (plugins.User.empty())
		plugins.User = UserFolder();
	const PluginTargets targets{m_Components, m_Systems, m_ScriptFunctions, m_Assets,
		[this](const std::function<void(World&)>& run) { run(*m_World); }};
	m_Plugins = std::make_unique<EditorPlugins>(*this, targets, std::move(plugins));
	AddEntityCommands(m_Commands, m_Animations);
	AddEntityQueries(m_Commands, *this);
	AddSessionCommands(m_Commands, *this);
	AddViewCommands(m_Commands, *this);
	AddProjectCommands(m_Commands, *this);
	AddAssetCommands(m_Commands, *this);
	AddPrefabCommands(m_Commands, *this);
	AddFileCommands(m_Commands, *this);
	AddAnimationCommands(m_Commands, *this);
	AddAnimationGraphCommands(m_Commands, *this);
	AddShaderCommands(m_Commands, *this);
	AddAtmosphereCommands(m_Commands, *this);
	AddSpriteCommands(m_Commands, *this);
	AddMeshCommands(m_Commands, *this);
	AddPhysicsCommands(m_Commands, *this);
	AddInterfaceCommands(m_Commands, *this);
	AddPlayCommands(m_Commands, *this);
	AddScriptCommands(m_Commands, *this);
	AddSoundCommands(m_Commands, *this);
	AddParticleCommands(m_Commands);
	AddRenderCommands(m_Commands, *this);
	AddPluginCommands(m_Commands, *this);
	AddEditorCommands(m_Commands, *this);
	Reset(std::make_unique<World>(m_Components));
}

Session::~Session()
{
	m_Game.reset(); // It may have components of plugins.
	m_World->ForgetLinks();
	m_Prefabs.Forget(); // So may these.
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
	if (!m_IsEditing)
		FollowPrefabs();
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
	if (!command.WorksWhilePlaying)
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
		AddStep(
			options.Label.empty() ? command.Label : options.Label, edit.TakeChanges(), options.MergeKey, m_Selected);
	return result;
}

void Session::AddStep(
	std::string label, ChangeList changes, const std::string& mergeKey, const std::vector<EntityId>& selected)
{
	changes.RemoveUnchanged();
	std::string about = changes.About(Edited());
	m_History.Add(std::move(label), std::move(changes), mergeKey, selected, std::move(about));
}

void Session::Reset(std::unique_ptr<World> world)
{
	m_World = std::move(world);
	m_ScenePath.clear();
	m_OpenGroups = 0;
	m_GroupChanges.Clear();
	m_Selected.clear();
	m_Hidden.clear();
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
	return ExchangePlugins();
}

std::vector<Error> Session::ExchangePlugins(const std::string& reloaded)
{
	// Only the place holders stay meanwhile. What is made of a prefab, and the prefab itself, may hold things that only
	// a plugin can take apart, or that another one brings in another form.
	std::vector<EntityId> copies;
	for (const Entity entity : m_World->InOrder())
		if (m_World->LinkOf(entity))
			copies.push_back(m_World->IdOf(entity));
	const auto makeAnew = [&](bool isWhole)
	{
		for (const EntityId id : copies)
		{
			const Entity copy = m_World->Find(id);
			PrefabLink link = DescribeCopy(*m_World, copy);
			const Result<std::shared_ptr<const PrefabContent>> content = m_Prefabs.Get(link.Prefab);
			// It was one a moment ago, so its ids are free. What cannot be read is told of the prefab.
			static_cast<void>(MakeCopy(*m_World, copy, std::move(link), isWhole && content ? *content : nullptr));
		}
	};
	makeAnew(false);
	m_Prefabs.Forget();
	if (!reloaded.empty())
		m_Plugins->Forget(reloaded);
	std::vector<Error> problems = m_Plugins->Sync(m_ProjectFolder, m_SyncedPlugins);
	m_Scripts.Forget(); // One may name a plugin that has come or gone.
	makeAnew(true);
	return problems;
}

void Session::FollowPrefabs()
{
	if (m_SeenAssets == m_Assets.Revision())
		return;
	m_SeenAssets = m_Assets.Revision();
	for (const Error& problem : RefreshCopies(*m_World, m_Prefabs))
		Log::Warning("Scene", "{}", problem.Describe());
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
	m_SyncedPlugins = m_Project->Plugins;
	return ExchangePlugins(id);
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
	m_Shaders.Poll();
	FollowSounds();
	// Scripts are written in other programs, and a game that runs shall take them over by itself.
	m_Assets.FollowChanges(Script::s_AssetKind, 8);
	m_Assets.FollowChanges(Prefab::s_AssetKind, 8);
	if (!m_IsEditing)
		FollowPrefabs();
	if (m_RunDepth == 0)
		static_cast<void>(SyncPlugins()); // What went wrong is in the log.
}

// --- projects ---

std::filesystem::path Session::ProjectPictures() const
{
	return m_PreferencesFile.empty() ? std::filesystem::path() : m_PreferencesFile.parent_path() / "Projects";
}

Result<void> Session::CreateProject(const std::filesystem::path& folder, const std::string& name, ProjectStart start)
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
	Result<std::string> scene = MakeProjectStart(whole, start, m_Components);
	if (!scene)
		return scene.GetError();
	settings.StartScene = scene.Take();
	if (const Result<void> good = SaveProjectFile(file, settings); !good)
		return good;
	const Result<std::vector<Error>> opened = OpenProject(whole);
	return opened ? Result<void>() : opened.GetError();
}

void Session::FollowLoading(std::function<void(const LoadProgress& progress)> follower)
{
	m_LoadFollower = follower ? std::move(follower) : [](const LoadProgress&) {};
	const auto count = [this](LoadStep step)
	{ return [this, step](size_t done, size_t all) { m_LoadFollower({.Step = step, .Done = done, .All = all}); }; };
	m_Plugins->FollowLoading(count(LoadStep::Plugins));
	m_Assets.FollowOpening(count(LoadStep::Assets));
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

	if (m_Project && m_BeforeClosing)
		m_BeforeClosing();
	m_Project = settings.Take();
	m_ProjectFolder = folder;
	m_SavedProject = ToJson(*m_Project);
	Reset(std::make_unique<World>(m_Components));
	// The plugins of the last one go before its folder does, and the new ones come before files are read that need
	// them.
	m_Assets.Close();
	m_Prefabs.Forget();
	m_Plugins->UnloadAll();
	m_SyncedPlugins.clear();
	m_LoadFollower({.Step = LoadStep::Plugins});
	std::vector<Error> all = SyncPlugins();
	m_LoadFollower({.Step = LoadStep::Assets});
	const std::vector<Error> files = m_Assets.Open(folder);
	for (const Error& problem : files)
		Log::Warning("Assets", "{}", problem.Describe());
	all.insert(all.end(), files.begin(), files.end());
	Log::Info("Project", "Opened {} ({})", m_Project->Name, PathToUtf8(folder));
	m_Preferences.Remember(folder, m_Project->Name);
	if (m_Project->StartScene.empty())
		return all;

	m_LoadFollower({.Step = LoadStep::Scene, .Detail = PathToUtf8(PathFromUtf8(m_Project->StartScene).stem())});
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

// --- files ---

Result<std::filesystem::path> Session::PlaceOfFile(const std::string& path) const
{
	if (!m_Project)
		return Error{std::string(NoProjectIsOpen)};
	Result<std::filesystem::path> whole = m_Assets.PlaceOf(path);
	if (whole && whole->lexically_relative(m_ProjectFolder) == s_ProjectFileName)
		return Error{"the project's own file stays as it is", path};
	return whole;
}

Result<void> Session::MoveFile(const std::string& from, const std::string& to)
{
	const Result<std::filesystem::path> old = PlaceOfFile(from), now = PlaceOfFile(to);
	if (!old || !now)
		return !old ? old.GetError() : now.GetError();
	std::error_code code;
	if (!std::filesystem::exists(*old, code))
		return Error{"is not there", from};
	if (const AssetEntry* asset = m_Assets.FindFile(NameFile(*old)))
	{
		if (const Result<void> good = m_Assets.Move(asset->Id, NameFile(*now)); !good)
			return good;
	}
	else
	{
		if (std::filesystem::exists(*now, code) && !std::filesystem::equivalent(*old, *now, code))
			return Error{"is there already", to};
		const bool isFolder = std::filesystem::is_directory(*old, code);
		if (isFolder && *old != *now && FindInside(*old, *now))
			return Error{"a folder cannot go into itself", from};
		if (!isFolder && old->extension() != now->extension())
			return Error{std::format("'{}' has to go on ending in {}", to, PathToUtf8(old->extension()))};
		std::filesystem::create_directories(now->parent_path(), code);
		std::filesystem::rename(*old, *now, code);
		if (code)
			return Error{std::format("cannot be moved to {}: {}", to, code.message()), from};
		m_Assets.Refresh();
	}
	// What the editor knows by its path goes along.
	const auto follow = [&](const std::filesystem::path& path) -> std::optional<std::filesystem::path>
	{
		if (path == *old)
			return *now;
		if (path.empty() || !FindInside(*old, path))
			return {};
		return *now / path.lexically_relative(*old);
	};
	if (const auto scene = follow(m_ScenePath))
		m_ScenePath = *scene;
	if (!m_Project->StartScene.empty())
		if (const auto start = follow(m_ProjectFolder / PathFromUtf8(m_Project->StartScene)))
			m_Project->StartScene = NameFile(*start);
	return {};
}

Result<void> Session::CopyFile(const std::string& from, const std::string& to)
{
	const Result<std::filesystem::path> old = PlaceOfFile(from), now = PlaceOfFile(to);
	if (!old || !now)
		return !old ? old.GetError() : now.GetError();
	std::error_code code;
	if (!std::filesystem::exists(*old, code))
		return Error{"is not there", from};
	if (std::filesystem::exists(*now, code))
		return Error{"is there already", to};
	if (std::filesystem::is_directory(*old, code) && FindInside(*old, *now))
		return Error{"a folder cannot go into itself", from};
	std::filesystem::create_directories(now->parent_path(), code);
	std::filesystem::copy(*old, *now, std::filesystem::copy_options::recursive, code);
	if (code)
		return Error{std::format("cannot be copied to {}: {}", to, code.message()), from};
	// With its label comes how it is imported. Refresh sees that both have one id and gives the copy its own.
	const std::filesystem::path label = AssetDatabase::LabelOf(*old);
	if (std::filesystem::exists(label, code))
		std::filesystem::copy_file(label, AssetDatabase::LabelOf(*now), code);
	m_Assets.Refresh();
	return {};
}

Result<void> Session::DeleteFiles(const std::vector<std::string>& paths)
{
	std::vector<std::filesystem::path> places;
	std::error_code code;
	for (const std::string& path : paths)
	{
		Result<std::filesystem::path> place = PlaceOfFile(path);
		if (!place)
			return place.GetError();
		if (!std::filesystem::exists(*place, code))
			return Error{"is not there", path};
		if (!m_ScenePath.empty() && (*place == m_ScenePath || FindInside(*place, m_ScenePath)))
			return Error{
				std::format("{} is the scene that is open. Open another one first", NameFile(m_ScenePath)), path};
		places.push_back(place.Take());
	}
	Result<void> result;
	for (const std::filesystem::path& place : places)
	{
		if (!std::filesystem::exists(place, code))
			continue; // It went with a folder that was named as well.
		m_Assets.CloseFiles();
		if (result = m_Trash(place); !result)
			break;
		if (const std::filesystem::path label = AssetDatabase::LabelOf(place); std::filesystem::exists(label, code))
			static_cast<void>(m_Trash(label));
	}
	m_Assets.Refresh();
	return result;
}

// --- scenes ---

static bool IsPrefab(const std::filesystem::path& path)
{
	return path.extension() == ".prefab";
}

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
	if (!IsPrefab(path))
	{
		Result<LoadedScene> scene = LoadSceneFile(path, m_Components, &m_Prefabs);
		return scene ? ShowScene(scene.Take(), path) : scene.GetError();
	}
	const AssetEntry* const entry = m_Assets.FindFile(NameFile(path));
	if (!entry)
		return Error{"there is no such prefab in the project", PathToUtf8(path)};
	const Result<std::shared_ptr<const Prefab>> prefab = m_Assets.Load<Prefab>(entry->Id);
	if (!prefab)
		return prefab.GetError();
	Result<LoadedScene> scene = LoadPrefab(m_Components, **prefab, PathToUtf8(path), &m_Prefabs);
	return scene ? ShowScene(scene.Take(), path) : scene.GetError();
}

Result<std::vector<Error>> Session::ShowScene(LoadedScene scene, const std::filesystem::path& path)
{
	Reset(std::move(scene.Content));
	m_ScenePath = path;
	FindMissingAssets(*m_World, m_Assets, PathToUtf8(path), scene.Problems);
	for (const Error& problem : scene.Problems)
		Log::Warning("Scene", "{}", problem.Describe());
	Log::Info("Scene", "Opened {} ({} entities)", PathToUtf8(path), m_World->Count());
	return std::move(scene.Problems);
}

AssetId Session::OpenPrefab() const
{
	const AssetEntry* const entry = IsPrefab(m_ScenePath) ? m_Assets.FindFile(NameFile(m_ScenePath)) : nullptr;
	return entry ? entry->Id : AssetId();
}

Result<void> Session::SavePrefabFile(const std::filesystem::path& path)
{
	const std::vector<Entity>& tops = m_World->ChildrenOf(Entity::None);
	if (tops.size() != 1)
		return Error{tops.empty() ? "a prefab has one entity above all others, and there is none"
								  : std::format("a prefab has one entity above all others, and here \"{}\" and \"{}\" "
												"stand side by side. Put one below the other, or both below a new one",
										m_World->NameOf(tops[0]), m_World->NameOf(tops[1])),
			PathToUtf8(path)};
	AnyValue content(TypeOf<Prefab>());
	*static_cast<Prefab*>(content.Data()) = SavePrefab(*m_World);
	const AssetEntry* const there = m_Assets.FindFile(NameFile(path));
	if (!there)
	{
		const Result<AssetId> made = m_Assets.Create(NameFile(path), content);
		return made ? Result<void>() : made.GetError();
	}
	if (Uses(*m_World, there->Id))
		return Error{std::format("the prefab {} would contain itself", there->Name), PathToUtf8(path)};
	return m_Assets.WriteValues(there->Id, content);
}

Result<void> Session::SaveScene(const std::filesystem::path& path)
{
	if (const Result<void> good = CheckNoGroupIsOpen("saving"); !good)
		return good;
	if (const Result<void> good = IsPrefab(path) ? SavePrefabFile(path) : SaveSceneFile(path, *m_World); !good)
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
	// Half of it would be worse: the scene or another file would then name one that is not there. A step that only
	// changes what is gone is passed over, and the log says so.
	const ChangeList& next = m_History.Steps()[m_History.Position()].Changes;
	if (next.IsPartlyGone(m_Assets))
		return Error{std::format("'{}' cannot be done again, because a file that belongs to it was deleted since. "
								 "Restore it from the Recycle Bin first",
			m_History.Steps()[m_History.Position()].Label)};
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
		AddStep(std::move(m_GroupLabel), std::exchange(m_GroupChanges, {}), {}, m_GroupSelected);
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

const std::unordered_set<EntityId>& Session::Unsaved() const
{
	const std::pair now(m_SavedState, m_History.State());
	if (now == m_UnsavedFor && m_OpenGroups == 0)
		return m_Unsaved;
	m_UnsavedFor = now;
	m_Unsaved.clear();
	size_t saved = 0;
	const std::vector<History::Step>& steps = m_History.Steps();
	for (size_t i = 0; i <= steps.size(); i++)
		if (m_History.StateAt(i) == m_SavedState)
			saved = i;
	const size_t position = m_History.Position();
	for (size_t i = std::min(saved, position); i < std::max(saved, position); i++)
		steps[i].Changes.AddTouched(m_Unsaved);
	m_GroupChanges.AddTouched(m_Unsaved);
	return m_Unsaved;
}

void Session::Hide(EntityId entity, bool isHidden)
{
	if (isHidden)
		m_Hidden.insert(entity);
	else
		m_Hidden.erase(entity);
}

bool Session::IsHidden(Entity entity) const
{
	const World& world = Shown();
	for (; !m_Hidden.empty() && entity != Entity::None; entity = world.ParentOf(entity))
		if (m_Hidden.contains(world.IdOf(entity)))
			return true;
	return false;
}

void Session::GatherShown(RenderScene& scene)
{
	GatherScene(Shown(), m_Animations, scene);
	const bool hasSun = std::ranges::count(scene.Lights, RenderLight::LightKind::Sun, &RenderLight::Kind) > 0;
	if (!m_Game && !hasSun && !scene.Air && IsPrefab(m_ScenePath))
	{
		const DirectionalLight light;
		scene.Lights.push_back({.Direction = FromEulerDegrees({-50, 30, 0}) * vec3(0, 0, -1),
			.Color = light.Color * light.Intensity,
			.CastsShadows = light.CastsShadows,
			.ShadowSoftness = light.ShadowSoftness,
			.ShadowDistance = light.ShadowDistance});
	}
	if (m_Hidden.empty() || m_Game)
		return;
	std::erase_if(scene.Things, [&](const RenderThing& thing) { return IsHidden(thing.Source); });
	std::erase_if(scene.Flats, [&](const RenderFlat& flat) { return IsHidden(flat.Source); });
	std::erase_if(scene.Particles, [&](const RenderParticles& source) { return IsHidden(source.Source); });
	std::erase_if(scene.Lights, [&](const RenderLight& light) { return IsHidden(light.Source); });
}

// --- playing ---

ScriptOptions Session::OptionsOfScripts(uint64_t seed)
{
	const std::string scene = m_ScenePath.empty() ? "" : NameFile(m_ScenePath);
	return {.Seed = seed ? seed : uint64_t(std::random_device()()) + 1,
		.Scene = scene,
		.OpenScene = [this, scene](const std::string& path) -> Result<std::unique_ptr<World>>
		{
			// What is played is the scene as it is in the editor, not as it was saved last.
			if (path == scene)
				return m_World->Copy();
			const Result<std::filesystem::path> file = FindFile(path);
			if (!file)
				return file.GetError();
			Result<LoadedScene> loaded = LoadSceneFile(*file, m_Components, &m_Prefabs);
			if (!loaded)
				return loaded.GetError();
			for (const Error& problem : loaded->Problems)
				Log::Warning("Scene", "{}", problem.Describe());
			return std::move(loaded->Content);
		},
		.Functions = m_ScriptFunctions};
}

Result<void> Session::StartGame(bool isPaused, uint64_t seed)
{
	if (m_Game)
		return Error{"the game is already being played. Play.Stop ends it"};
	if (const Result<void> good = CheckNoGroupIsOpen("playing"); !good)
		return good;
	const ProjectSettings settings = m_Project.value_or(ProjectSettings());
	const ScriptOptions options = OptionsOfScripts(seed);
	std::filesystem::path inputFile;
	if (!m_PreferencesFile.empty() && !m_ProjectFolder.empty())
		inputFile = m_PreferencesFile.parent_path() / "PlayInput" /
					std::format("{:016x}.json", HashText(PathToUtf8(m_ProjectFolder)));
	m_Game = std::make_unique<Simulation>(m_World->Copy(), m_Assets, settings, m_Systems, options, inputFile);
	m_IsPaused = isPaused;
	FollowSounds();
	// Who finds something odd can then see it again.
	Log::Info("Play", "Started{}, with the seed {}", isPaused ? ", paused" : "", options.Seed);
	return {};
}

Result<void> Session::StopGame()
{
	if (const Result<void> good = CheckPlaying(); !good)
		return good;
	Log::Info("Play", "Stopped after {} steps", m_Game->StepCount());
	m_Game.reset();
	FollowSounds();
	return {};
}

Result<void> Session::PauseGame(bool isPaused)
{
	const Result<void> good = CheckPlaying();
	if (good)
		m_IsPaused = isPaused;
	FollowSounds();
	return good;
}

Result<void> Session::StepGame(int frames)
{
	if (const Result<void> good = PauseGame(true); !good)
		return good;
	if (m_Game->WantsToQuit())
		return Error{"the game has ended itself: one of its scripts called Game.Quit. Play.Stop closes it"};
	m_IsStepping = true;
	for (int i = 0; i < frames && !m_Game->WantsToQuit(); i++)
		m_Game->Step();
	m_IsStepping = false;
	return {};
}

Result<void> Session::PlayAside(int steps, const std::function<void(Simulation& game)>& begin,
	const std::function<void(const Simulation& game)>& after)
{
	if (m_IsStepping)
		return Error{"a step of a game is being taken just now"};
	Simulation game(m_World->Copy(), m_Assets, m_Project.value_or(ProjectSettings()), m_Systems, OptionsOfScripts(1));
	begin(game);
	m_IsStepping = true;
	for (int step = 0; step < steps && !game.WantsToQuit(); ++step)
	{
		game.Step();
		after(game);
	}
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

Result<void> Session::ClickInGame(EntityId id)
{
	if (const Result<void> good = CheckPlaying(); !good)
		return good;
	const Entity entity = m_Game->Content().Find(id);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {} in the game", id.ToText())};
	return m_Game->Interface().Click(entity);
}

InterfaceLayout Session::InterfaceFor(vec2 pixels)
{
	return m_Game ? m_Game->Interface().LayOutFor(pixels) : LayOut(*m_World, m_Assets.Kept<TextBook>(), pixels);
}

Result<void> Session::SetGameParameter(EntityId id, const std::string& name, const Json& value)
{
	if (const Result<void> good = CheckPlaying(); !good)
		return good;
	const Entity entity = m_Game->Content().Find(id);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {} in the game", id.ToText())};
	Animator* animator = m_Game->Content().TryGet<Animator>(entity);
	if (!animator || !animator->Graph)
		return Error{std::format("\"{}\" has no Animator with a Graph", m_Game->Content().NameOf(entity))};
	const Result<std::shared_ptr<const AnimationGraph>> graph = m_Assets.Load<AnimationGraph>(animator->Graph);
	if (!graph)
		return graph.GetError();
	const GraphParameter* asked = (*graph)->FindParameter(name);
	if (!asked)
	{
		std::vector<std::string> known;
		for (const GraphParameter& parameter : (*graph)->Parameters)
			known.push_back(parameter.Name);
		return Error{std::format("its graph has no parameter '{}'.{}{}", name, Suggest(name, known),
			known.empty() ? "" : " It has " + JoinWords(known))};
	}
	if (asked->Kind == ParameterKind::Vec3)
	{
		const Result<vec3> three = FromJson<vec3>(value, "Value");
		if (!three)
			return Error{std::format("{} is a Vec3: Value has to be three numbers, as in [0, 1.6, 2], not {}",
				asked->Name, value.DescribeValue())};
		animator->Set(name, *three);
		return {};
	}
	if (asked->Kind == ParameterKind::Quat)
	{
		const Result<quat> turn = FromJson<quat>(value, "Value");
		if (!turn)
			return Error{
				std::format("{} is a Quat: Value has to be three numbers, the degrees around X, Y and Z, as in "
							"[0, 90, 0], or four, x, y, z and w, not {}",
					asked->Name, value.DescribeValue())};
		animator->Set(name, *turn);
		return {};
	}
	if (!value.IsBool() && !value.IsNumber())
		return Error{std::format("Value has to be a number, true or false, not {}", value.DescribeValue())};
	animator->Set(name, value.IsBool() ? float(value.AsBool()) : static_cast<float>(value.AsReal()));
	return {};
}

void Session::Advance(double seconds)
{
	if (!m_Game || m_IsPaused)
		return;
	m_IsStepping = true;
	m_Game->Advance(seconds);
	m_IsStepping = false;
	if (!m_Game->WantsToQuit())
		return;
	Log::Info("Play", "The game has ended itself");
	static_cast<void>(StopGame());
}

Result<GraphicsDevice*> Session::Card()
{
	if (m_Card)
		return m_Card.get();
#ifdef NDEBUG
	constexpr bool isChecked = false;
#else
	constexpr bool isChecked = true;
#endif
	Result<std::unique_ptr<GraphicsDevice>> card =
		GraphicsDevice::Create({.Adapter = "", .Validation = isChecked, .SurfaceExtensions = m_SurfaceExtensions});
	if (!card)
		return card.GetError();
	m_Card = card.Take();
	return m_Card.get();
}

Result<SceneRenderer*> Session::Renderer()
{
	if (m_Renderer)
		return m_Renderer.get();
	const Result<GraphicsDevice*> card = Card();
	if (!card)
		return card.GetError();
	Result<std::unique_ptr<SceneRenderer>> renderer = SceneRenderer::Create(**card, m_Assets);
	if (!renderer)
		return renderer.GetError();
	m_Renderer = renderer.Take();
	m_Renderer->TakeShadersFrom(m_Shaders);
	return m_Renderer.get();
}

// --- the user's settings ---

void Session::LoadPreferencesFrom(const std::filesystem::path& path)
{
	m_PreferencesFile = path;
	m_Preferences = LoadPreferences(path);
	m_SavedPreferences = ToJson(m_Preferences);
}

Result<void> Session::SavePreferences()
{
	Json now = ToJson(m_Preferences);
	if (m_PreferencesFile.empty() || now == m_SavedPreferences)
		return {};
	if (const Result<void> good = Editor::SavePreferences(m_PreferencesFile, m_Preferences); !good)
		return good;
	m_SavedPreferences = std::move(now);
	return {};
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
