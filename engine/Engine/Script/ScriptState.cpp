#include "Engine/Script/ScriptState.h"

#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Text.h"
#include "Engine/Script/Script.h"
#include "Engine/Script/ScriptApi.h"

#include <algorithm>
#include <format>
#include <new>

namespace Engine
{

// Seldom enough to cost nothing, and often enough: one step may be the call of a function that takes long. It is also
// as much as each coroutine may do without being counted.
static constexpr int s_CountEvery = 1000;

// The state whose call is running, for those of Lua's functions that cannot say which it is.
static thread_local ScriptState* s_Counting = nullptr;

void FailScript(std::string message)
{
	throw ScriptFailure{std::move(message)};
}

std::string ShownText(std::string_view text)
{
	constexpr size_t most = 16'384;
	return text.size() <= most ? RepairUtf8(text) : RepairUtf8(text.substr(0, most)) + " ...";
}

LuaReference::LuaReference(lua_State* L, int index)
	: m_Main(ScriptState::Of(L).Lua())
{
	lua_pushvalue(L, index);
	m_Number = luaL_ref(L, LUA_REGISTRYINDEX);
}

void LuaReference::Reset()
{
	if (m_Main)
		luaL_unref(m_Main, LUA_REGISTRYINDEX, m_Number);
	m_Main = nullptr;
	m_Number = LUA_NOREF;
}

void* ScriptState::Allocate(void* state, void* block, size_t oldSize, size_t newSize)
{
	ScriptState& self = *static_cast<ScriptState*>(state);
	// A step may be a text of 100 MB that is put together. So large ones count for as many as they are long.
	if (newSize > 4096 && newSize > oldSize && self.m_Depth > 0 && self.Count(static_cast<int64_t>(newSize / 64)))
		return nullptr;
	// For a new block the size before says what it is for.
	return self.m_Memory.Change(block, block ? oldSize : 0, newSize);
}

ScriptState::ScriptState(
	AssetDatabase& assets, ScriptGame* game, uint64_t seed, const std::vector<ScriptFunction>& functions)
	: m_Assets(assets),
	  m_Game(game),
	  m_Lua(lua_newstate(Allocate, this)),
	  m_Current(m_Lua)
{
	if (!m_Lua)
		throw std::bad_alloc(); // The system has no room for addresses: nothing goes on from here.
	*static_cast<ScriptState**>(lua_getextraspace(m_Lua)) = this;
	lua_atpanic(m_Lua, Break);
	lua_sethook(m_Lua, CountSteps, LUA_MASKCOUNT, s_CountEvery);
	OpenLibraries(seed, functions);
}

ScriptState::~ScriptState()
{
	m_Modules.clear();
	m_Environment.Reset();
	lua_close(m_Lua);
}

ScriptGame& ScriptState::Game() const
{
	if (!m_Game || m_Loading > 0)
		FailScript(
			"works only while a game is played: call it in Create, Update or another function of the script, not "
			"where the file begins");
	return *m_Game;
}

// ---------------------------------------------------------------------------------------------------------------------

// The functions of C++ in the table on top of the stack become objects of Lua's. As mere addresses they would lie
// elsewhere after every start of the computer, and a table that has them as its keys would be gone through differently.
static void MakeClosures(lua_State* L)
{
	std::vector<std::string> names;
	lua_pushnil(L);
	while (lua_next(L, -2))
	{
		if (lua_iscfunction(L, -1) && lua_type(L, -2) == LUA_TSTRING)
		{
			if (lua_getupvalue(L, -1, 1))
				lua_pop(L, 1);
			else
				names.emplace_back(lua_tostring(L, -2));
		}
		lua_pop(L, 1);
	}
	for (const std::string& name : names)
	{
		lua_getfield(L, -1, name.c_str());
		PushFunction(L, lua_tocfunction(L, -1));
		lua_setfield(L, -3, name.c_str());
		lua_pop(L, 1);
	}
}

static int RefuseUnknown(lua_State* L)
{
	const std::string name = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "?";
	std::vector<std::string> known;
	lua_pushnil(L);
	while (lua_next(L, 1))
	{
		if (lua_type(L, -2) == LUA_TSTRING)
			known.emplace_back(lua_tostring(L, -2));
		lua_pop(L, 1);
	}
	std::ranges::sort(known);
	const std::string text = std::format("there is nothing called '{}'.{}", name, Suggest(name, known));
	return luaL_error(L, "%s", text.c_str());
}

static int RefuseGlobal(lua_State* L)
{
	const std::string name = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "?";
	const bool isFunction = lua_type(L, 3) == LUA_TFUNCTION;
	const std::string text =
		isFunction
			? std::format("'{0}' would be there for all scripts. Write 'local function {0}'", name)
			: std::format(
				  "'{0}' would be there for all scripts. Write 'local {0}' where it is first used, self.{0} if the "
				  "script has to remember it, or Shared.{0} if others shall see it",
				  name);
	return luaL_error(L, "%s", text.c_str());
}

static int CallRequire(lua_State* L)
{
	if (lua_type(L, 1) != LUA_TSTRING)
		return luaL_error(L, "require wants the path of a script: require \"Scripts/Tools\"");
	const std::string name = lua_tostring(L, 1);
	std::string problem;
	try
	{
		const ScriptState::Calling calling(L);
		ScriptState::Of(L).Require(name);
	}
	catch (const ScriptFailure& failure)
	{
		problem = failure.Message;
	}
	return problem.empty() ? 1 : luaL_error(L, "%s", problem.c_str());
}

// As Lua's own, which is the upvalue, but for one thing: nothing stops what runs while memory is being cleaned up, not
// even the limit of steps.
static int SetMetatable(lua_State* L)
{
	luaL_checktype(L, 1, LUA_TTABLE);
	luaL_argexpected(L, lua_istable(L, 2) || lua_isnil(L, 2), 2, "nil or table");
	if (lua_istable(L, 2))
	{
		lua_pushliteral(L, "__gc");
		if (lua_rawget(L, 2) != LUA_TNIL)
			return luaL_error(L, "'__gc' is not there for scripts. Destroy is called when an entity goes");
		lua_pop(L, 1);
	}
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_insert(L, 1);
	lua_call(L, lua_gettop(L) - 1, 1);
	return 1;
}

// Lua's own goes round and round for nothing repeated without end.
static int Repeat(lua_State* L)
{
	size_t length = 0, between = 0;
	luaL_checklstring(L, 1, &length);
	luaL_checkinteger(L, 2);
	luaL_optlstring(L, 3, "", &between);
	if (length + between == 0)
	{
		lua_pushliteral(L, "");
		return 1;
	}
	lua_pushvalue(L, lua_upvalueindex(1));
	lua_insert(L, 1);
	lua_call(L, lua_gettop(L) - 1, 1);
	return 1;
}

static int Print(lua_State* L)
{
	std::string text;
	for (int i = 1; i <= lua_gettop(L); i++)
	{
		size_t length = 0;
		const char* part = luaL_tolstring(L, i, &length);
		text.append(i > 1 ? " " : "").append(part, length);
		lua_pop(L, 1);
	}
	Log::Write(LogLevel::Info, "Script", ShownText(text));
	return 0;
}

void ScriptState::OpenLibraries(uint64_t seed, const std::vector<ScriptFunction>& functions)
{
	lua_State* L = m_Lua;
	const luaL_Reg libraries[] = {{LUA_GNAME, luaopen_base}, {LUA_COLIBNAME, luaopen_coroutine},
		{LUA_TABLIBNAME, luaopen_table}, {LUA_STRLIBNAME, luaopen_string}, {LUA_MATHLIBNAME, luaopen_math},
		{LUA_UTF8LIBNAME, luaopen_utf8}};
	for (const luaL_Reg& library : libraries)
	{
		luaL_requiref(L, library.name, library.func, 1);
		lua_pop(L, 1);
	}
	lua_pushglobaltable(L);
	// What reads files, runs code that nobody sees, or tells what is no script's business.
	for (const char* name : {"dofile", "loadfile", "load", "collectgarbage", "warn", "_G"})
	{
		lua_pushnil(L);
		lua_setfield(L, -2, name);
	}
	lua_getfield(L, -1, LUA_STRLIBNAME);
	lua_pushnil(L);
	lua_setfield(L, -2, "dump");
	lua_getfield(L, -1, "rep");
	lua_pushcclosure(L, Repeat, 1);
	lua_setfield(L, -2, "rep");
	lua_pop(L, 1);
	// Texts share one table of functions; nobody shall put others in its place.
	lua_pushliteral(L, "");
	lua_getmetatable(L, -1);
	lua_pushliteral(L, "text");
	lua_setfield(L, -2, "__metatable");
	lua_pop(L, 2);
	// From the game's own number, not from the clock as Lua would.
	lua_getfield(L, -1, LUA_MATHLIBNAME);
	lua_getfield(L, -1, "randomseed");
	lua_pushinteger(L, static_cast<lua_Integer>(seed));
	lua_call(L, 1, 0);
	lua_pop(L, 1);

	lua_getfield(L, -1, "setmetatable");
	lua_pushcclosure(L, SetMetatable, 1);
	lua_setfield(L, -2, "setmetatable");
	lua_pushcfunction(L, CallRequire);
	lua_setfield(L, -2, "require");
	lua_pushcfunction(L, Print);
	lua_setfield(L, -2, "print");
	MakeClosures(L);
	for (const char* name : {LUA_COLIBNAME, LUA_TABLIBNAME, LUA_STRLIBNAME, LUA_MATHLIBNAME, LUA_UTF8LIBNAME})
	{
		lua_getfield(L, -1, name);
		MakeClosures(L);
		lua_pop(L, 1);
	}
	lua_newtable(L);
	lua_setfield(L, -2, "Shared");
	OpenPluginFunctions(L, functions); // Into the table on top, both.
	OpenScriptApi(L);

	lua_newtable(L);
	lua_pushcfunction(L, RefuseUnknown);
	lua_setfield(L, -2, "__index");
	lua_setmetatable(L, -2);
	// Scripts see this one, which stays empty: what they read comes from the table above, and what they write is
	// refused, also over a name that is there.
	lua_newtable(L);
	lua_newtable(L);
	lua_pushvalue(L, -3);
	lua_setfield(L, -2, "__index");
	lua_pushcfunction(L, RefuseGlobal);
	lua_setfield(L, -2, "__newindex");
	lua_pushliteral(L, "the names all scripts see");
	lua_setfield(L, -2, "__metatable");
	lua_setmetatable(L, -2);
	m_Environment = LuaReference(L, -1);
	lua_pop(L, 2);
}

// ---------------------------------------------------------------------------------------------------------------------

bool ScriptState::Count(int64_t steps)
{
	m_Steps += steps;
	if (m_IsOver)
		return true;
	if (m_Steps >= MostSteps)
		return m_IsOver = true;
	if (m_Steps < m_NextLook) // Asking the clock takes longer than a step.
		return false;
	m_NextLook = m_Steps + 256;
	const auto now = std::chrono::steady_clock::now();
	if (m_Began == std::chrono::steady_clock::time_point())
		m_Began = now;
	return m_IsLate = m_IsOver = now - m_Began > std::chrono::seconds(MostSeconds);
}

std::string ScriptState::DescribeLimit() const
{
	return m_IsLate
			   ? std::format("does not come to an end: it was stopped after {} seconds", MostSeconds)
			   : std::format("does not come to an end: it was stopped after {} million steps", MostSteps / 1'000'000);
}

void ScriptState::StopAll(lua_State* L)
{
	// At every step, so that a pcall in the script cannot go on either.
	lua_sethook(L, CountSteps, LUA_MASKCOUNT, 1);
}

void ScriptState::CountSteps(lua_State* L, lua_Debug* debug)
{
	ScriptState& state = Of(L);
	const int steps = lua_gethookcount(L);
	if (!state.Count(steps))
	{
		if (steps != s_CountEvery) // One that is still there after another call was stopped.
			lua_sethook(L, CountSteps, LUA_MASKCOUNT, s_CountEvery);
		return;
	}
	state.StopAll(L);
	lua_getinfo(L, "Sl", debug);
	lua_pushfstring(L, "%s:%d: %s", debug->short_src, debug->currentline, state.DescribeLimit().c_str());
	lua_error(L);
}

void LuaHooks::BeginThread(lua_State* thread)
{
	ScriptState& state = ScriptState::Of(thread);
	lua_sethook(thread, ScriptState::CountSteps, LUA_MASKCOUNT, s_CountEvery);
	static_cast<void>(state.Count(s_CountEvery)); // Told at the next step that is counted.
}

void LuaHooks::Count(lua_State* L, int steps)
{
	ScriptState& state = ScriptState::Of(L);
	if (!state.Count(steps))
		return;
	state.StopAll(L);
	luaL_error(L, "%s", state.DescribeLimit().c_str());
}

bool LuaHooks::IsTooMuch()
{
	return s_Counting && s_Counting->Count(1);
}

static std::string NameFunction(lua_State* L, lua_Debug& debug)
{
	lua_getinfo(L, "n", &debug);
	if (*debug.what == 'm')
		return "where the file begins";
	if (debug.name)
		return debug.name;
	return *debug.what == 'C' ? "a function of the engine" : std::format("the function at line {}", debug.linedefined);
}

// "Scripts/Player.lua:12: what is wrong"
static bool SplitPlace(std::string_view text, Error& out)
{
	const size_t name = text.find(".lua:");
	if (name == std::string_view::npos || text.substr(0, name).find('\n') != std::string_view::npos)
		return false;
	const size_t number = name + 5;
	size_t end = number;
	while (end < text.size() && text[end] >= '0' && text[end] <= '9')
		end++;
	if (end == number || end - number > 7 || !text.substr(end).starts_with(": "))
		return false;
	out.File = text.substr(0, name + 4);
	out.Line = std::stoi(std::string(text.substr(number, end - number)));
	out.Message = text.substr(end + 2);
	return true;
}

void ScriptState::FillError(lua_State* L, const char* message, int firstLevel)
{
	m_Error = {};
	std::string text = ShownText(message);
	if (m_IsOver && text.find(DescribeLimit()) == std::string::npos)
		text = DescribeLimit(); // What was interrupted found something of its own to complain about.
	m_Error.What.Message = text;
	const bool hasPlace = SplitPlace(text, m_Error.What);
	lua_Debug debug;
	for (int level = firstLevel; m_Error.Trace.size() < MostPlaces && lua_getstack(L, level, &debug); level++)
	{
		lua_getinfo(L, "Sl", &debug);
		ScriptPlace place;
		if (*debug.source == '@')
		{
			place.File = debug.source + 1;
			place.Line = debug.currentline;
		}
		place.Function = NameFunction(L, debug);
		if (place.File.empty() && m_Error.Trace.empty())
			continue; // The engine's function that refused: the message says all about it.
		if (!hasPlace && m_Error.What.File.empty() && !place.File.empty())
		{
			m_Error.What.File = place.File;
			m_Error.What.Line = place.Line;
		}
		m_Error.Trace.push_back(std::move(place));
	}
}

int ScriptState::HandleError(lua_State* L)
{
	size_t length = 0;
	const char* message = luaL_tolstring(L, 1, &length);
	Of(L).FillError(L, message, 1);
	return 1;
}

bool ScriptState::Load(std::string_view text, const std::string& file)
{
	lua_State* L = m_Current;
	if (text.starts_with("\xEF\xBB\xBF")) // Some text editors begin files with it.
		text.remove_prefix(3);
	if (luaL_loadbufferx(L, text.data(), text.size(), ("@" + file).c_str(), "t") != LUA_OK)
	{
		m_Error = {};
		const char* message = lua_tostring(L, -1);
		const std::string shown = message ? ShownText(message) : "cannot be read";
		if (!SplitPlace(shown, m_Error.What))
			m_Error.What = {shown, file};
		lua_pop(L, 1);
		return false;
	}
	m_Environment.Push(L);
	lua_setupvalue(L, -2, 1);
	return true;
}

// The outermost call begins to count anew, and puts things right again after a script was stopped. What is asked for
// while it lasts comes from scripts, so the engine's reserve is not for that.
class StepLimit
{
public:
	explicit StepLimit(ScriptState& state)
		: m_State(state)
	{
		if (m_State.m_Depth++ > 0)
			return;
		m_State.m_Steps = 0;
		m_State.m_NextLook = 0;
		m_State.m_Began = {};
		m_State.m_Memory.LetUseReserve(false);
		m_Before = std::exchange(s_Counting, &m_State);
	}
	~StepLimit()
	{
		if (--m_State.m_Depth > 0)
			return;
		s_Counting = m_Before;
		m_State.m_Memory.LetUseReserve(true);
		m_State.m_IsOver = m_State.m_IsLate = false;
	}

private:
	ScriptState& m_State;
	ScriptState* m_Before = nullptr;
};

int ScriptState::Break(lua_State* L)
{
	throw ScriptBroken{lua_type(L, -1) == LUA_TSTRING ? ShownText(lua_tostring(L, -1)) : "Lua failed"};
}

void ScriptState::FillPlainError() // Nobody was asked about that one.
{
	m_Error = {
		{m_IsOver ? DescribeLimit()
				  : std::format("needs more than the {} MB that all scripts have together", ScriptMemory::Most >> 20)},
		{}};
}

bool ScriptState::Call(int arguments, int results)
{
	const StepLimit limit(*this);
	lua_State* L = m_Current;
	const int function = lua_gettop(L) - arguments;
	lua_pushcfunction(L, HandleError);
	lua_insert(L, function);
	const int status = lua_pcall(L, arguments, results, function);
	// Also when it came to its end just so: then something in it gave up, and what it says is not to be trusted.
	const bool isGood = status == LUA_OK && !m_IsOver;
	if (status == LUA_ERRMEM || (status == LUA_OK && m_IsOver))
		FillPlainError();
	if (isGood)
		lua_remove(L, function);
	else
		lua_settop(L, function - 1);
	return isGood;
}

static int RunFunction(lua_State* L)
{
	const auto& run = *static_cast<const std::function<void(lua_State*)>*>(lua_touserdata(L, 1));
	lua_remove(L, 1);
	std::string problem;
	try
	{
		const ScriptState::Calling calling(L);
		run(L);
		return 0;
	}
	catch (const ScriptFailure& failure)
	{
		problem = failure.Message;
	}
	return luaL_error(L, "%s", problem.c_str());
}

bool ScriptState::RunInside(const std::function<void(lua_State* L)>& run, int arguments)
{
	lua_State* L = m_Current;
	lua_checkstack(L, 5);
	lua_pushcfunction(L, RunFunction);
	lua_pushlightuserdata(L, const_cast<std::function<void(lua_State*)>*>(&run));
	lua_rotate(L, -arguments - 2, 2);
	return Call(arguments + 1, 0);
}

bool ScriptState::Read(const std::function<void(lua_State* L)>& run, int tables)
{
	m_Loading++;
	const bool isGood = RunInside(run, tables);
	m_Loading--;
	return isGood;
}

bool ScriptState::Resume(lua_State* thread, int arguments, int& results)
{
	const StepLimit limit(*this);
	const int status = lua_resume(thread, m_Current, arguments, &results);
	const bool isDone = status == LUA_OK || status == LUA_YIELD;
	if (isDone && !m_IsOver)
		return true;
	if (isDone || status == LUA_ERRMEM)
		FillPlainError();
	else
	{
		// Its text may be made by a function of the script, which fails in its turn.
		std::string message = "it failed, and so did what makes the text of its error";
		lua_xmove(thread, m_Current, 1);
		(void)RunInside(
			[&](lua_State* L)
			{
				size_t length = 0;
				const char* text = luaL_tolstring(L, 1, &length);
				message.assign(text, length);
			},
			1);
		FillError(thread, message.c_str(), 0);
	}
	return false;
}

// ---------------------------------------------------------------------------------------------------------------------

std::string ScriptState::PathOfModule(std::string_view name)
{
	std::string path(name);
	if (path.ends_with(".lua"))
		return path;
	if (path.find('/') == std::string::npos)
		std::ranges::replace(path, '.', '/');
	return path + ".lua";
}

bool ScriptState::RunFile(const AssetEntry& file)
{
	const std::string path = file.Path; // The list of assets may change while it runs.
	m_FilesRead.push_back(file.Id);
	const Result<std::shared_ptr<const Script>> script = m_Assets.Load<Script>(file.Id);
	if (script)
		return RunText((*script)->Text, path);
	m_Error = {script.GetError(), {}};
	return false;
}

bool ScriptState::RunText(std::string_view text, const std::string& path)
{
	if (!Load(text, path))
		return false;
	m_Loading++;
	const bool isGood = Call(0, 1);
	m_Loading--;
	return isGood;
}

bool ScriptState::PushModule(const AssetEntry& file)
{
	const std::string path = file.Path;
	const auto known = std::ranges::find(m_Modules, file.Id, &Module::File);
	if (known != m_Modules.end())
	{
		if (known->IsLoading)
			m_Error = {{"is being read just now: it and the file that requires it require each other", path}, {}};
		else
			known->Value.Push(m_Current);
		return !known->IsLoading;
	}
	const AssetId id = file.Id;
	m_Modules.push_back({path, id, file.Version, {}, true});
	const bool isGood = RunFile(file);
	const auto mine = std::ranges::find(m_Modules, id, &Module::File);
	if (!isGood)
	{
		m_Modules.erase(mine);
		return false;
	}
	mine->IsLoading = false;
	mine->Value = LuaReference(m_Current, -1); // And stays on the stack.
	return true;
}

void ScriptState::Require(const std::string& name)
{
	const std::string path = PathOfModule(name);
	const AssetEntry* entry = m_Assets.FindFile(path);
	if (!entry || entry->Kind != Script::s_AssetKind)
	{
		std::vector<std::string> scripts;
		for (const AssetEntry* each : m_Assets.All())
			if (each->Kind == Script::s_AssetKind)
				scripts.push_back(each->Path);
		FailScript(std::format("there is no script {} in the project.{} A path begins at the project's folder", path,
			Suggest(path, scripts)));
	}
	if (!PushModule(*entry))
	{
		const Error what = TakeError().What;
		FailScript(what.File.empty() ? std::format("{}: {}", path, what.Message)
									 : std::format("{} is needed here, but {}", path, what.Describe()));
	}
}

} // namespace Engine
