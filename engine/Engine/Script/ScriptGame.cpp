#include "Engine/Script/ScriptGame.h"

#include "Engine/Animation/Animator.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Text.h"
#include "Engine/Interface/InterfacePlay.h"
#include "Engine/Script/ScriptEvents.h"
#include "Engine/World/Scene.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine
{

ScriptGame::ScriptGame(const ScriptParts& parts, double secondsPerStep, uint64_t step, ScriptOptions options)
	: m_Parts(parts),
	  m_SecondsPerStep(secondsPerStep),
	  m_Options(std::move(options)),
	  m_Step(step),
	  m_Random(m_Options.Seed),
	  m_State(std::make_unique<ScriptState>(parts.Assets, this, m_Options.Seed, m_Options.Functions))
{
	if (!m_Options.OpenScene)
		m_Options.OpenScene = [this](const std::string& path) -> Result<std::unique_ptr<World>>
		{
			const Result<std::filesystem::path> file = FindInside(Assets().Folder(), PathFromUtf8(path));
			if (!file)
				return file.GetError();
			Result<LoadedScene> scene = LoadSceneFile(*file, Content().Registry(), &m_Parts.Prefabs);
			if (!scene)
				return scene.GetError();
			for (const Error& problem : scene->Problems)
				Log::Warning("Scene", "{}", problem.Describe());
			return std::move(scene->Content);
		};
	OpenComponentApi(m_State->Lua(), Content().Registry());
	m_SeenAssets = Assets().Revision();
}

ScriptGame::~ScriptGame()
{
	// Whatever holds something of Lua's has to go before Lua does.
	m_Timers.clear();
	m_Waiting = {};
	m_New.clear();
	m_ByEntity.clear();
	m_Instances.clear();
	m_Classes.clear();
}

ScriptCounts ScriptGame::Counts() const
{
	ScriptCounts counts{.Bytes = m_State->Memory().Used()};
	for (const auto& instance : m_Instances)
		if (!instance->IsGone)
			(instance->IsStopped || m_IsBroken ? counts.Stopped : counts.Running)++;
	return counts;
}

// --- what happens in a step ------------------------------------------------------------------------------------------

bool ScriptGame::Try(const std::function<void()>& work)
{
	if (m_IsBroken)
		return false;
	try
	{
		work();
	}
	catch (const ScriptBroken& broken)
	{
		m_IsBroken = true;
		Tell({.What = {{"no script runs any more, because Lua gave up: " + broken.Message}, {}}, .Step = m_Step});
	}
	return !m_IsBroken;
}

void ScriptGame::StepBefore(uint64_t step)
{
	m_Step = step;
	(void)Try([this] { RunBefore(); });
}

void ScriptGame::StepAfter(uint64_t step)
{
	m_Step = step;
	(void)Try([this] { RunAfter(); });
}

bool ScriptGame::GoesOn(const Instance& instance) const
{
	return !m_Parts.Interface.IsPaused() || m_Parts.Interface.IsOnMenu(instance.Owner);
}

void ScriptGame::RunBefore()
{
	if (m_Parts.Interface.IsPaused())
		BringNearer();
	ReloadChanged();
	Sync();
	lua_State* L = m_State->Lua();
	const size_t count = m_Instances.size(); // Those that are made meanwhile begin with the next step.
	for (size_t i = 0; i < count; i++)
		if (GoesOn(*m_Instances[i]))
			CallBack(*m_Instances[i], ScriptCallback::FixedUpdate,
				[&]
				{
					lua_pushnumber(L, m_SecondsPerStep);
					return 1;
				});
	DestroyGoing();
	Sync();
}

void ScriptGame::RunAfter()
{
	Sync();                            // Plugins may have made something.
	if (!m_Parts.Interface.IsPaused()) // Else they are still those of the last step before it.
	{
		SendBreaks();
		SendTouches();
		SendEvents();
	}
	SendClicks();
	RunTimers();
	lua_State* L = m_State->Lua();
	const size_t count = m_Instances.size();
	for (size_t i = 0; i < count; i++)
		if (GoesOn(*m_Instances[i]))
			CallBack(*m_Instances[i], ScriptCallback::Update,
				[&]
				{
					lua_pushnumber(L, m_SecondsPerStep);
					return 1;
				});
	DestroyGoing();
	Sync();
	if (m_Next.Content)
		ChangeScene();
	Tidy();
}

template <class Push>
void ScriptGame::CallBack(Instance& instance, ScriptCallback callback, Push&& push)
{
	const LuaReference& function = instance.Of->Functions[static_cast<size_t>(callback)];
	if (!function || !instance.IsCreated || instance.IsStopped || instance.IsGone)
		return;
	if (!m_Going.empty() && callback != ScriptCallback::Destroy && m_Going.contains(instance.Owner))
		return;
	lua_State* L = m_State->Current();
	lua_checkstack(L, 20);
	function.Push(L);
	instance.Self.Push(L);
	const int count = push();
	CallsOf(callback)++;
	m_Running++;
	const bool isGood = m_State->Call(count + 1, 0);
	m_Running--;
	if (isGood)
		return;
	ScriptError error = m_State->TakeError();
	if (!error.Trace.empty() && error.Trace.size() < ScriptState::MostPlaces)
		error.Trace.back().Function = NameOf(callback); // Lua does not know what the engine calls it.
	Stop(instance, std::move(error), NameOf(callback));
}

void ScriptGame::CallBack(Instance& instance, ScriptCallback callback)
{
	CallBack(instance, callback, [] { return 0; });
}

void ScriptGame::Stop(Instance& instance, ScriptError error, const std::string& function)
{
	instance.IsStopped = true;
	const bool isThere = Content().IsAlive(instance.Owner);
	Tell({.What = std::move(error),
		.Script = instance.Of->File,
		.Path = instance.Of->Path,
		.Entity = isThere ? Content().IdOf(instance.Owner) : EntityId(),
		.EntityName = isThere ? Content().NameOf(instance.Owner) : "",
		.Function = function,
		.Step = m_Step});
}

void ScriptGame::Tell(ScriptProblem problem)
{
	// A thousand with the same mistake are one problem.
	for (ScriptProblem& known : m_Problems)
		if (known.Script == problem.Script && known.Function == problem.Function &&
			known.What.What.Line == problem.What.What.Line && known.What.What.File == problem.What.What.File &&
			known.What.What.Message == problem.What.What.Message)
		{
			known.Times++;
			return;
		}
	if (m_Problems.size() >= MostProblems)
		return; // Whoever has read so many knows enough.
	std::string text = problem.What.Describe();
	if (problem.Entity)
		text += std::format(
			"\n    {} of {}, on \"{}\". This script is stopped", problem.Function, problem.Path, problem.EntityName);
	Log::Write(LogLevel::Error, "Script", text);
	m_Problems.push_back(std::move(problem));
}

// --- what other parts of the engine have to tell ---------------------------------------------------------------------

void ScriptGame::SendTouches()
{
	for (const Touch& touch : Physics().Touches())
	{
		if (touch.Phase == TouchPhase::Stays)
			continue;
		const ScriptCallback callback =
			touch.Phase == TouchPhase::Begins ? ScriptCallback::OnTouch : ScriptCallback::OnTouchEnd;
		const auto send = [&](Entity to)
		{
			const auto found = m_ByEntity.find(to);
			if (found == m_ByEntity.end() || !Content().IsAlive(to))
				return;
			const std::vector<Instance*> all = found->second; // They may add others.
			for (Instance* instance : all)
				CallBack(*instance, callback,
					[&]
					{
						const ScriptTouch told = Tellable(Content(), touch);
						PushValue(m_State->Current(), TypeOf<ScriptTouch>(), &told);
						return 1;
					});
		};
		send(touch.Thing);
		if (touch.Part != touch.Thing)
			send(touch.Part);
	}
}

void ScriptGame::SendBreaks()
{
	for (const JointBreak& broken : Physics().Breaks())
	{
		const auto found = m_ByEntity.find(broken.Joint);
		if (found == m_ByEntity.end() || !Content().IsAlive(broken.Joint))
			continue;
		const std::vector<Instance*> all = found->second;
		for (Instance* instance : all)
			CallBack(*instance, ScriptCallback::OnJointBreak,
				[&]
				{
					const ScriptBreak told{broken.Position, broken.Force, broken.Torque};
					PushValue(m_State->Current(), TypeOf<ScriptBreak>(), &told);
					return 1;
				});
	}
}

void ScriptGame::SendEvents()
{
	const auto listens = [](const auto& script)
	{ return static_cast<bool>(script->Functions[static_cast<size_t>(ScriptCallback::OnEvent)]); };
	if (std::ranges::none_of(m_Classes, listens))
		return;
	std::vector<std::pair<Entity, ScriptEvent>> events; // First all of them: scripts may change the characters.
	Content().Each<Animator>(
		[&](Entity entity, const Animator& animator)
		{
			for (const MotionEvent& event : animator.Events)
				if (event.Step == m_Step)
					events.push_back({entity, {event.Name, event.Motion}});
		});
	for (const auto& [entity, event] : events)
	{
		// A model is often below the entity whose script steers it.
		Entity at = entity;
		while (at != Entity::None && Content().IsAlive(at) && !m_ByEntity.contains(at))
			at = Content().ParentOf(at);
		const auto found = m_ByEntity.find(at);
		if (found == m_ByEntity.end())
			continue;
		const std::vector<Instance*> all = found->second;
		for (Instance* instance : all)
			CallBack(*instance, ScriptCallback::OnEvent,
				[&]
				{
					PushValue(m_State->Current(), TypeOf<ScriptEvent>(), &event);
					return 1;
				});
	}
}

// To the button itself and then to all above it, so that one script at the top can do what a whole menu does.
void ScriptGame::SendClicks()
{
	const std::span<const Entity> clicked = m_Parts.Interface.Clicks();
	const std::vector<Entity> clicks(clicked.begin(), clicked.end());
	for (const Entity button : clicks)
	{
		std::vector<Entity> above;
		for (Entity at = button; at != Entity::None && Content().IsAlive(at); at = Content().ParentOf(at))
			above.push_back(at);
		for (const Entity at : above)
		{
			const auto found = m_ByEntity.find(at);
			if (found == m_ByEntity.end() || !Content().IsAlive(at) || !Content().IsAlive(button))
				continue;
			const std::vector<Instance*> all = found->second;
			for (Instance* instance : all)
				CallBack(*instance, ScriptCallback::OnClick,
					[&]
					{
						const EntityId id = Content().IdOf(button);
						PushValue(m_State->Current(), TypeOf<EntityId>(), &id);
						return 1;
					});
		}
	}
}

// --- which scripts there are -----------------------------------------------------------------------------------------

ScriptGame::Class& ScriptGame::ClassOf(AssetId script)
{
	for (const auto& known : m_Classes)
		if (known->File == script)
			return *known;
	Class& made = *m_Classes.emplace_back(std::make_unique<Class>());
	made.File = script;
	(void)Fill(made);
	return made;
}

bool ScriptGame::Fill(Class& script)
{
	lua_State* L = m_State->Current();
	const auto fail = [&](ScriptError error)
	{
		Tell({.What = std::move(error), .Script = script.File, .Path = script.Path, .Step = m_Step});
		return false;
	};
	const AssetEntry* entry = Assets().Find(script.File);
	if (!entry || entry->Kind != Script::s_AssetKind)
		return fail({{std::format("there is no script with the id {}: an entity uses it", script.File.ToText())}, {}});
	script.Version = entry->Version;
	script.Path = entry->Path;
	script.Name = PathToUtf8(PathFromUtf8(entry->Path).stem());
	lua_checkstack(L, 20);
	const int before = lua_gettop(L);
	if (!m_State->PushModule(*entry))
		return fail(m_State->TakeError());
	// At once, also if something is wrong with it: one that is good goes on, and the file behind it may be a new one.
	lua_pushvalue(L, -1);
	if (!m_State->Read(AttachScriptBase))
	{
		lua_settop(L, before);
		return fail(m_State->TakeError());
	}
	Result<ScriptOutline> outline = ReadOutline(*m_State, -1, script.Path);
	if (!outline)
	{
		lua_settop(L, before);
		return fail({outline.GetError(), {}});
	}
	std::array<LuaReference, s_CallbackCount> functions;
	lua_pushvalue(L, -1);
	const bool isRead = m_State->Read(
		[&](lua_State* inside)
		{
			for (size_t i = 0; i < s_CallbackCount; i++)
			{
				if (lua_getfield(inside, 1, NameOf(static_cast<ScriptCallback>(i))) == LUA_TFUNCTION)
					functions[i] = LuaReference(inside, -1);
				lua_pop(inside, 1);
			}
		});
	if (!isRead)
	{
		lua_settop(L, before);
		return fail(m_State->TakeError());
	}
	script.Table = LuaReference(L, -1);
	script.Values = std::move(outline->Values);
	script.Functions = std::move(functions);
	lua_createtable(L, 0, 3);
	lua_pushvalue(L, -2);
	lua_setfield(L, -2, "__index");
	lua_pushstring(L, script.Name.c_str());
	lua_setfield(L, -2, "__name");
	lua_pushstring(L, script.Name.c_str()); // What getmetatable gives: with the table itself they could add to it.
	lua_setfield(L, -2, "__metatable");
	script.Metatable = LuaReference(L, -1);
	lua_settop(L, before);
	script.IsGood = true;
	return true;
}

void ScriptGame::Sync()
{
	if (Content().Revision() == m_SeenWorld && !m_IsOld && m_New.empty())
		return;
	const auto changed = Content().ChangedSince(m_SeenWorld);
	if (m_IsOld || !changed)
	{
		m_IsOld = false;
		std::vector<Entity> gone;
		for (const auto& [entity, instances] : m_ByEntity)
			if (!Content().IsAlive(entity) || !Content().Has<Scripts>(entity))
				gone.push_back(entity);
		std::ranges::sort(gone);
		for (const Entity entity : gone)
			SyncEntity(entity);
		for (const Entity entity : Content().InOrder())
			if (Content().IsAlive(entity) && Content().Has<Scripts>(entity))
				SyncEntity(entity);
	}
	else
	{
		const std::vector<Entity> all(changed->begin(), changed->end());
		for (const Entity entity : all)
			SyncEntity(entity);
	}
	m_SeenWorld = Content().Revision();
	CreateAll();
}

void ScriptGame::Begin(Entity entity)
{
	for (const Entity each : Content().InOrder(entity))
		SyncEntity(each);
	CreateAll();
}

std::unique_ptr<ScriptGame::Instance> ScriptGame::MakeInstance(
	Class& script, Entity owner, const ScriptUse& use, size_t ordinal)
{
	auto instance = std::make_unique<Instance>();
	instance->Owner = owner;
	instance->Of = &script;
	instance->Ordinal = ordinal;
	lua_State* L = m_State->Current();
	lua_checkstack(L, 20);
	lua_createtable(L, 0, static_cast<int>(script.Values.size()) + 4);
	PushEntity(L, owner);
	lua_setfield(L, -2, "Entity");
	for (const ScriptValueInfo& info : script.Values)
	{
		PushScriptValue(L, info, ReadScriptValue(info, use.Find(info.Name)));
		lua_setfield(L, -2, info.Name.c_str());
	}
	script.Metatable.Push(L);
	lua_setmetatable(L, -2);
	instance->Address = lua_topointer(L, -1);
	instance->Self = LuaReference(L, -1);
	lua_pop(L, 1);
	return instance;
}

void ScriptGame::SyncEntity(Entity entity)
{
	const bool isAlive = Content().IsAlive(entity);
	const Scripts* scripts = isAlive ? Content().TryGet<Scripts>(entity) : nullptr;
	const auto known = m_ByEntity.find(entity);
	if (!scripts && known == m_ByEntity.end())
		return;
	// The memory of the scripts may end anywhere in here, and then this is left at once. So everything that is new is
	// made first, and only then does anybody know of it. The next step looks again.
	const bool wasOld = std::exchange(m_IsOld, true);
	std::vector<Instance*> before, now;
	std::vector<std::unique_ptr<Instance>> fresh;
	if (known != m_ByEntity.end())
		before = known->second;
	if (scripts && !IsGoing(entity))
	{
		const std::vector<ScriptUse> list = scripts->List;
		for (size_t i = 0; i < list.size(); i++)
		{
			const ScriptUse& use = list[i];
			if (!use.IsOn || !use.Script)
				continue;
			const size_t ordinal = std::count_if(list.begin(), list.begin() + static_cast<ptrdiff_t>(i),
				[&](const ScriptUse& other) { return other.IsOn && other.Script == use.Script; });
			const auto same = std::ranges::find_if(
				before, [&](const Instance* each) { return each->Of->File == use.Script && each->Ordinal == ordinal; });
			if (same != before.end())
			{
				now.push_back(*same);
				before.erase(same);
				continue;
			}
			Class& script = ClassOf(use.Script);
			if (!script.IsGood)
				continue;
			now.push_back(fresh.emplace_back(MakeInstance(script, entity, use, ordinal)).get());
		}
	}
	m_IsOld = wasOld;
	for (std::unique_ptr<Instance>& instance : fresh)
	{
		m_ByAddress[instance->Address] = instance.get();
		m_New.push_back(instance.get());
		m_Instances.push_back(std::move(instance));
	}
	if (now.empty())
		m_ByEntity.erase(entity);
	else
		m_ByEntity[entity] = std::move(now);
	for (Instance* instance : before)
		Remove(*instance, isAlive);
}

void ScriptGame::CreateAll()
{
	// Their own Create may make others, which have theirs at once.
	const std::vector<Instance*> made = std::exchange(m_New, {});
	for (Instance* instance : made)
	{
		if (instance->IsGone || IsGoing(instance->Owner)) // Destroyed before it had its turn.
			continue;
		instance->IsCreated = true;
		CallBack(*instance, ScriptCallback::Create);
		instance->IsCreated = !instance->IsStopped; // Else it is done again once the script is mended.
	}
}

void ScriptGame::Remove(Instance& instance, bool isAlive)
{
	if (instance.IsGone)
		return;
	if (isAlive)
		CallBack(instance, ScriptCallback::Destroy);
	instance.IsGone = true;
	m_ByAddress.erase(instance.Address);
	m_HasGone = true;
}

void ScriptGame::Tidy()
{
	if (!m_HasGone || m_Running > 0)
		return;
	m_HasGone = false;
	std::erase_if(m_Timers,
		[&](const auto& timer)
		{
			if (!timer.second.Owner->IsGone)
				return false;
			m_TimerSteps.erase(timer.first.second);
			return true;
		});
	std::erase_if(m_New, [](const Instance* instance) { return instance->IsGone; });
	std::erase_if(m_Instances, [](const auto& instance) { return instance->IsGone; });
}

ScriptGame::Instance* ScriptGame::InstanceAt(lua_State* L, int index)
{
	const auto found = m_ByAddress.find(lua_topointer(L, index));
	return found == m_ByAddress.end() ? nullptr : found->second;
}

ScriptGame::Instance& ScriptGame::ExpectInstance(lua_State* L, int index)
{
	Instance* instance = lua_istable(L, index) ? InstanceAt(L, index) : nullptr;
	if (!instance)
		FailScript("has to be called on the script itself: self:After(1, ...)");
	return *instance;
}

void ScriptGame::Destroy(Entity entity)
{
	if (IsGoing(entity))
		return;
	m_Destroyed.push_back(entity);
	for (const Entity each : Content().InOrder(entity))
		m_Going.insert(each);
}

void ScriptGame::DestroyGoing()
{
	// Whoever goes may have others go as well, also some that it just made. That might never end, so after a few times
	// the rest has to wait.
	constexpr int most = 16;
	size_t next = 0;
	for (int i = 0; i < most && next < m_Destroyed.size(); i++)
		for (const size_t end = m_Destroyed.size(); next < end; next++)
			DestroyNow(m_Destroyed[next]);
	m_Destroyed.erase(m_Destroyed.begin(), m_Destroyed.begin() + static_cast<ptrdiff_t>(next));
	m_Going.clear();
	for (const Entity entity : m_Destroyed)
		if (Content().IsAlive(entity))
			for (const Entity each : Content().InOrder(entity))
				m_Going.insert(each);
}

void ScriptGame::DestroyNow(Entity entity)
{
	if (!Content().IsAlive(entity))
		return;
	for (const Entity each : Content().InOrder(entity))
		if (const auto found = m_ByEntity.find(each); found != m_ByEntity.end())
		{
			const std::vector<Instance*> all = std::move(found->second);
			m_ByEntity.erase(found);
			for (Instance* instance : all)
				Remove(*instance, true);
		}
	Content().Destroy(entity);
}

void ScriptGame::ExpectRoom(size_t entities) const
{
	if (const size_t count = Content().Count(); count + entities > MostEntities)
		FailScript(
			std::format("there are {} entities already, and scripts can make no more than {}. Destroy those that "
						"are not needed any more",
				count, MostEntities));
}

Entity ScriptGame::Copy(Entity entity, Entity parent)
{
	ExpectRoom(Content().InOrder(entity).size());
	const Entity copy = Content().CopyFrom(Content(), entity, parent, [this](EntityId) { return NewId(); });
	Begin(copy);
	return copy;
}

Entity ScriptGame::Spawn(AssetId prefab, Entity parent, const std::function<void(Entity made)>& place)
{
	const Result<std::shared_ptr<const PrefabContent>> content = m_Parts.Prefabs.Get(prefab);
	if (!content)
		FailScript(content.GetError().Describe());
	ExpectRoom((*content)->Entities->Count());
	if (m_Spawned.insert(prefab).second)
		for (const Error& problem : (*content)->Problems)
			Log::Warning("Script", "{}", problem.Describe());
	const Entity made =
		Content().CopyFrom(*(*content)->Entities, (*content)->Root, parent, [this](EntityId) { return NewId(); });
	place(made);
	Begin(made);
	return made;
}

// --- files that change while the game is played ----------------------------------------------------------------------

// The content of the table on top goes into the one below it, so that everybody who holds that one has the new.
static void ReplaceTable(lua_State* L)
{
	const int now = lua_gettop(L), old = now - 1;
	lua_pushnil(L);
	while (lua_next(L, old))
	{
		lua_pop(L, 1);
		lua_pushvalue(L, -1);
		lua_pushnil(L);
		lua_rawset(L, old);
	}
	lua_pushnil(L);
	while (lua_next(L, now))
	{
		lua_pushvalue(L, -2);
		lua_insert(L, -2);
		lua_rawset(L, old);
	}
	if (!lua_getmetatable(L, now))
		lua_pushnil(L);
	else
	{
		// It may have been put there after setmetatable refused it, and would count from now on.
		lua_pushliteral(L, "__gc");
		lua_pushnil(L);
		lua_rawset(L, -3);
	}
	lua_setmetatable(L, old);
	lua_pop(L, 1);
}

void ScriptGame::ReloadChanged()
{
	if (Assets().Revision() == m_SeenAssets)
		return;
	m_SeenAssets = Assets().Revision();
	lua_State* L = m_State->Lua();
	std::vector<uint64_t> times; // Of each problem that is known by now.
	for (const ScriptProblem& problem : m_Problems)
		times.push_back(problem.Times);
	std::unordered_set<AssetId> changed;
	for (size_t i = 0; i < m_State->Modules().size(); i++) // Reading one may add others.
	{
		const AssetId file = m_State->Modules()[i].File;
		const AssetEntry* entry = Assets().Find(file);
		if (!entry || entry->Version == m_State->Modules()[i].Version)
			continue;
		const std::string path = entry->Path;
		m_State->Modules()[i].Version = entry->Version;
		m_State->Modules()[i].Path = path;
		const auto refuse = [&](ScriptError error) // The good one goes on.
		{ Tell({.What = std::move(error), .Script = file, .Path = path, .Step = m_Step}); };
		if (!m_State->RunFile(*entry))
		{
			refuse(m_State->TakeError());
			continue;
		}
		if (std::ranges::any_of(m_Classes, [&](const auto& script) { return script->File == file && script->IsGood; }))
			if (const Result<ScriptOutline> outline = ReadOutline(*m_State, -1, path); !outline)
			{
				lua_pop(L, 1);
				refuse({outline.GetError(), {}});
				continue;
			}
		m_State->Modules()[i].Value.Push(L);
		lua_insert(L, -2);
		if (lua_rawequal(L, -1, -2))
			lua_pop(L, 2); // It put what is new into the table from before by itself.
		else if (lua_istable(L, -1) && lua_istable(L, -2))
		{
			if (!m_State->Read(ReplaceTable, 2))
				refuse(m_State->TakeError());
		}
		else
		{
			m_State->Modules()[i].Value = LuaReference(L, -1);
			lua_pop(L, 2);
		}
		changed.insert(file);
		Log::Info("Script", "Took over {}", path);
	}
	std::unordered_set<AssetId> mended = changed;
	for (size_t i = 0; i < m_Classes.size(); i++)
	{
		Class& script = *m_Classes[i];
		const AssetEntry* entry = Assets().Find(script.File);
		if (script.IsGood && !changed.empty())
			(void)Fill(script);
		else if (!script.IsGood && entry && (entry->Version != script.Version || !changed.empty()))
			if (Fill(script))
				mended.insert(script.File);
	}
	if (mended.empty())
		return;
	// The mistake may have been in another file than the one it showed in, so all that was stopped goes on. What is
	// still wrong will be told again, except for what does not begin anew: files, and functions that waited.
	const auto isOver = [&](const ScriptProblem& problem)
	{
		if (mended.contains(problem.Script))
			return true;
		const size_t index = static_cast<size_t>(&problem - m_Problems.data());
		const bool isNew = index >= times.size() || problem.Times > times[index];
		return !isNew && problem.Entity && problem.Function != "Run" && problem.Function != "After";
	};
	std::vector<ScriptProblem> left;
	for (const ScriptProblem& problem : m_Problems)
		if (!isOver(problem))
		{
			left.push_back(problem);
			if (!problem.Entity)
				left.back().Times = 1; // It was only told again.
		}
	m_Problems = std::move(left);
	m_IsOld = true;
	const size_t count = m_Instances.size();
	for (size_t i = 0; i < count; i++)
	{
		Instance& instance = *m_Instances[i];
		if (instance.IsGone)
			continue;
		instance.Self.Push(L);
		instance.Of->Metatable.Push(L);
		lua_setmetatable(L, -2);
		for (const ScriptValueInfo& info : instance.Of->Values)
		{
			lua_pushstring(L, info.Name.c_str());
			const bool isNew = lua_rawget(L, -2) == LUA_TNIL;
			lua_pop(L, 1);
			if (!isNew)
				continue;
			lua_pushstring(L, info.Name.c_str());
			PushScriptValue(L, info, info.Start);
			lua_rawset(L, -3);
		}
		lua_pop(L, 1);
		if (std::exchange(instance.IsStopped, false) && !instance.IsCreated)
			m_New.push_back(&instance);
		else if (changed.contains(instance.Of->File))
			CallBack(instance, ScriptCallback::OnReload);
	}
	CreateAll();
}

// --- time ------------------------------------------------------------------------------------------------------------

uint64_t ScriptGame::DueAt(double seconds) const
{
	// A little less than whole steps, so that 0.1 s are 6 steps although neither number is exact.
	return std::max(static_cast<uint64_t>(std::ceil(seconds / m_SecondsPerStep - 1e-6)), m_Step + 1);
}

void ScriptGame::Schedule(uint64_t number, Timer timer)
{
	const uint64_t step = DueAt(timer.At);
	m_TimerSteps[number] = step;
	m_Timers.emplace(TimerKey{step, number}, std::move(timer));
}

LuaTimer ScriptGame::AddTimer(lua_State* L, int self, double seconds, int function, bool repeats)
{
	constexpr size_t most = 1'000'000;
	if (m_Timers.size() >= most)
		FailScript(std::format("{} functions are waiting for their time already", most));
	Timer timer;
	timer.Owner = &ExpectInstance(L, self);
	timer.Function = LuaReference(L, function);
	timer.At = static_cast<double>(m_Step) * m_SecondsPerStep + std::clamp(seconds, 0.0, 1e9);
	timer.Every = repeats ? std::clamp(seconds, m_SecondsPerStep, 1e9) : 0;
	LuaTimer out;
	out.Number = ++m_LastTimer;
	Schedule(out.Number, std::move(timer));
	return out;
}

void ScriptGame::StopTimer(LuaTimer timer)
{
	const auto found = m_TimerSteps.find(timer.Number);
	if (found == m_TimerSteps.end())
		return;
	m_Timers.erase({found->second, timer.Number});
	m_TimerSteps.erase(found);
}

// While the game's own time stands still that of an open menu does not: what waits there is due a step earlier.
void ScriptGame::BringNearer()
{
	for (auto at = m_Timers.begin(); at != m_Timers.end();)
	{
		const auto timer = at++;
		if (!GoesOn(*timer->second.Owner))
			continue;
		auto node = m_Timers.extract(timer);
		m_TimerSteps[node.key().second] = --node.key().first;
		node.mapped().At -= m_SecondsPerStep;
		m_Timers.insert(std::move(node));
	}
}

void ScriptGame::RunTimers()
{
	lua_State* L = m_State->Lua();
	while (!m_Timers.empty() && m_Timers.begin()->first.first <= m_Step)
	{
		auto node = m_Timers.extract(m_Timers.begin());
		const uint64_t number = node.key().second;
		Timer timer = std::move(node.mapped());
		m_TimerSteps.erase(number);
		Instance& owner = *timer.Owner;
		if (owner.IsGone || IsGoing(owner.Owner))
			continue;
		if (owner.IsStopped) // It may go on once it is mended.
		{
			timer.At += m_SecondsPerStep;
			Schedule(number, std::move(timer));
			continue;
		}
		lua_checkstack(L, 20);
		if (timer.Thread)
		{
			if (timer.Function)
			{
				timer.Function.Push(L);
				owner.Self.Push(L);
				m_Running++;
				const bool isGood = m_State->Call(1, 1);
				m_Running--;
				if (!isGood)
				{
					Stop(owner, m_State->TakeError(), "Run");
					continue;
				}
				const bool isTrue = lua_toboolean(L, -1) != 0;
				lua_pop(L, 1);
				if (!isTrue)
				{
					timer.At += m_SecondsPerStep;
					Schedule(number, std::move(timer));
					continue;
				}
			}
			Continue(owner, std::move(timer.Thread));
			continue;
		}
		timer.Function.Push(L);
		if (timer.Every > 0)
		{
			timer.At += timer.Every;
			Schedule(number, std::move(timer));
		}
		owner.Self.Push(L);
		m_Running++;
		const bool isGood = m_State->Call(1, 0);
		m_Running--;
		if (!isGood)
			Stop(owner, m_State->TakeError(), timer.Every > 0 ? "Every" : "After");
	}
}

void ScriptGame::RunThread(lua_State* L, int self, int function)
{
	Instance& owner = ExpectInstance(L, self);
	lua_State* thread = lua_newthread(L);
	LuaReference kept(L, -1);
	lua_pop(L, 1);
	lua_pushvalue(L, function);
	lua_xmove(L, thread, 1);
	Continue(owner, std::move(kept));
}

void ScriptGame::Wait(lua_State* L, double seconds, int until)
{
	if (L != m_Thread)
		FailScript("works only in a function that was begun with self:Run(function() ... end)");
	if (!lua_isyieldable(L))
		FailScript("cannot wait inside a function that one of Lua's own is calling, as table.sort and string.gsub do");
	m_Waiting = {};
	m_Waiting.At = static_cast<double>(m_Step) * m_SecondsPerStep + std::clamp(seconds, 0.0, 1e9);
	if (until > 0)
		m_Waiting.Function = LuaReference(L, until);
}

void ScriptGame::Continue(Instance& instance, LuaReference kept)
{
	lua_State* L = m_State->Current();
	kept.Push(L);
	lua_State* thread = lua_tothread(L, -1);
	lua_pop(L, 1);
	Instance* ownerBefore = std::exchange(m_ThreadOwner, &instance);
	lua_State* threadBefore = std::exchange(m_Thread, thread);
	int count = 0;
	// The first time the function lies there and gets the script; later nothing does.
	const bool isNew = lua_status(thread) == LUA_OK;
	if (isNew)
		instance.Self.Push(thread);
	m_Waiting = {};
	m_Running++;
	const bool isGood = m_State->Resume(thread, isNew ? 1 : 0, count);
	m_Running--;
	m_ThreadOwner = ownerBefore;
	m_Thread = threadBefore;
	if (!isGood)
	{
		Stop(instance, m_State->TakeError(), "Run");
		return;
	}
	lua_pop(thread, count);
	if (lua_status(thread) != LUA_YIELD || instance.IsGone)
		return;
	Timer waiting = std::move(m_Waiting); // Nothing in it: a plain coroutine.yield(), which waits for the next step.
	m_Waiting = {};
	waiting.Owner = &instance;
	waiting.Thread = std::move(kept);
	Schedule(++m_LastTimer, std::move(waiting));
}

// --- for the functions that scripts call -----------------------------------------------------------------------------

ScriptGame::Place ScriptGame::Locate(const LuaPart& part) const
{
	if (!Content().IsAlive(part.At))
		FailScript("the entity is not there any more. entity:IsAlive() tells");
	Place place{&part.Component->Description, Content().TryGet(part.At, *part.Component)};
	if (!place.Value)
		FailScript(std::format("\"{}\" has no {} any more", Content().NameOf(part.At), part.Component->Name));
	for (uint32_t i = 0; i < part.StepCount; i++)
	{
		const uint32_t step = part.Steps[i];
		if (place.ValueType->Kind == TypeKind::List)
		{
			const size_t count = place.ValueType->ListCount(place.Value);
			if (step >= count)
				FailScript(std::format("the list has {} elements now, so number {} is gone", count, step + 1));
			place.Value = place.ValueType->ListAt(place.Value, step);
			place.ValueType = place.ValueType->Element;
			continue;
		}
		const Field& field = place.ValueType->Fields[step];
		place = {field.ValueType, static_cast<std::byte*>(place.Value) + field.Offset, &field};
	}
	return place;
}

Json ScriptGame::ToJson(const LuaPart& part) const
{
	const Place place = Locate(part);
	return Engine::ToJson(*place.ValueType, place.Value);
}

void ScriptGame::PushPart(lua_State* L, Entity entity, const ComponentType& type) const
{
	LuaPart& part = NewObject<LuaPart>(L, ObjectKind::Part);
	part.At = entity;
	part.Component = &type;
}

void ScriptGame::Changed(const LuaPart& part)
{
	if (part.Component->Description.Key == TypeKey<Scripts>)
		m_IsOld = true;
}

void ScriptGame::PushScript(lua_State* L, Entity entity, std::string_view name)
{
	if (const auto found = m_ByEntity.find(entity); found != m_ByEntity.end())
		for (const Instance* instance : found->second)
			if (name.empty() || instance->Of->Name == name || instance->Of->Path == name)
			{
				instance->Self.Push(L);
				return;
			}
	lua_pushnil(L);
}

void ScriptGame::PushScripts(lua_State* L, Entity entity)
{
	lua_newtable(L);
	if (const auto found = m_ByEntity.find(entity); found != m_ByEntity.end())
		for (size_t i = 0; i < found->second.size(); i++)
		{
			found->second[i]->Self.Push(L);
			lua_rawseti(L, -2, static_cast<lua_Integer>(i) + 1);
		}
}

void ScriptGame::AddScript(lua_State* L, Entity entity, AssetId file, int values)
{
	const AssetEntry* entry = Assets().Find(file);
	if (!entry || entry->Kind != Script::s_AssetKind)
		FailScript(std::format("{} is no script", entry ? entry->Path : file.ToText()));
	Class& script = ClassOf(file);
	if (!script.IsGood)
		FailScript(std::format("{} has a mistake, which the log tells", entry->Path));
	ScriptUse use{.Script = file};
	if (values > 0)
	{
		std::vector<std::string> known, given;
		for (const ScriptValueInfo& info : script.Values)
			known.push_back(info.Name);
		lua_pushnil(L);
		while (lua_next(L, values))
		{
			given.push_back(lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : DescribeAt(L, -2));
			lua_pop(L, 1);
		}
		std::ranges::sort(given);
		for (const std::string& name : given)
		{
			const auto info = std::ranges::find(script.Values, name, &ScriptValueInfo::Name);
			if (info == script.Values.end())
				FailScript(std::format("{} has no value '{}'.{}{}", script.Name, name, Suggest(name, known),
					known.empty() ? "" : " It has " + JoinWords(known)));
			const Field field = MakeField(*info);
			lua_getfield(L, values, name.c_str());
			Result<ScriptValue> value =
				MakeScriptValue(*info, Engine::ToJson(L, -1, field.ValueType, &field, {script.Name, name}));
			lua_pop(L, 1);
			if (!value)
				FailScript(value.GetError().Message);
			use.Values.push_back(value.Take());
		}
	}
	Scripts* scripts = Content().TryGet<Scripts>(entity);
	if (!scripts)
		scripts = &Content().Add<Scripts>(entity);
	scripts->List.push_back(std::move(use));
	Begin(entity);
	const auto found = m_ByEntity.find(entity);
	if (found == m_ByEntity.end())
		lua_pushnil(L);
	else
		found->second.back()->Self.Push(L);
}

void ScriptGame::RemoveScript(Entity entity, std::string_view name)
{
	const auto found = m_ByEntity.find(entity);
	Scripts* scripts = Content().TryGet<Scripts>(entity);
	if (found == m_ByEntity.end() || !scripts)
		return;
	for (const Instance* instance : found->second)
		if (instance->Of->Name == name || instance->Of->Path == name)
		{
			size_t ordinal = 0;
			for (auto use = scripts->List.begin(); use != scripts->List.end(); ++use)
				if (use->IsOn && use->Script == instance->Of->File && ordinal++ == instance->Ordinal)
				{
					scripts->List.erase(use);
					m_IsOld = true; // Not at once: it may be the one that is asking.
					return;
				}
		}
}

EntityId ScriptGame::NewId()
{
	EntityId id;
	do
	{
		// SplitMix64: every seed is as good as any other.
		uint64_t bits = m_Random += 0x9E3779B97F4A7C15;
		bits = (bits ^ (bits >> 30)) * 0xBF58476D1CE4E5B9;
		bits = (bits ^ (bits >> 27)) * 0x94D049BB133111EB;
		id.Value = bits ^ (bits >> 31);
	} while (!id || Content().Find(id) != Entity::None);
	return id;
}

void ScriptGame::LoadScene(const std::string& path)
{
	// Read at once, so that what is wrong with it is told where it was asked for.
	const std::string& wanted = path.empty() ? m_Options.Scene : path;
	Result<std::unique_ptr<World>> scene = m_Options.OpenScene(wanted);
	if (!scene)
		FailScript(scene.GetError().Describe());
	m_Next = {scene.Take(), wanted};
}

void ScriptGame::ChangeScene()
{
	const NextScene next = std::exchange(m_Next, {});
	for (const Entity root : std::vector(Content().ChildrenOf(Entity::None)))
		Destroy(root);
	DestroyGoing();
	// Those who went may have made something, or asked for yet another scene. Neither counts any more.
	m_Next = {};
	m_Destroyed.clear();
	m_Going.clear();
	for (const auto& [entity, instances] : m_ByEntity)
		for (Instance* instance : instances)
			Remove(*instance, false);
	m_ByEntity.clear();
	Content().TakeOver(*next.Content);
	Content().ForgetLinks();
	m_Options.Scene = next.Path;
	m_IsOld = true;
	Log::Info("Script", "Began {}", next.Path.empty() ? "the scene anew" : next.Path);
}

ScriptWorld::Answer ScriptGame::Evaluate(const std::string& text, EntityId id)
{
	ScriptWorld::Answer answer;
	if (!Try([&] { answer = Answer(text, id); }))
		answer = {{}, {{{"no script runs any more, because Lua gave up. The game has to be begun anew"}, {}}}};
	return answer;
}

ScriptWorld::Answer ScriptGame::Answer(const std::string& text, EntityId id)
{
	static const std::string s_File = "run.lua";
	ReloadChanged();
	Sync();
	lua_State* L = m_State->Lua();
	const int before = lua_gettop(L);
	const Entity entity = Content().Find(id);
	if (id && entity == Entity::None)
		return {{}, {{{std::format("there is no entity with the id {} in the game", id.ToText())}, {}}}};
	// All in one line, so that the numbers of the lines are right.
	const std::string start = "local entity, self = ...; ";
	if (!m_State->Load(start + "return " + text, s_File) && !m_State->Load(start + text, s_File))
		return {{}, {m_State->TakeError()}};
	PushEntity(L, entity);
	PushScript(L, entity, {});
	ScriptWorld::Answer answer;
	if (!m_State->Call(2, 1))
		answer.Problem.push_back(m_State->TakeError());
	else
		try
		{
			answer.Value = Engine::ToJson(L, -1, nullptr, nullptr, {"the answer"});
		}
		catch (const ScriptFailure& failure)
		{
			answer.Problem.push_back({{failure.Message}, {}});
		}
	lua_settop(L, before);
	DestroyGoing();
	Sync();
	return answer;
}

} // namespace Engine
