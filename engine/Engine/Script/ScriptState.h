#pragma once
// A Lua state in which scripts can do nothing but what the engine gives them: no files, no programs, no modules of the
// system. Only the files of this folder include this one, and none of its headers for others does.
#include "Engine/Core/Id.h"
#include "Engine/Script/ScriptError.h"
#include "Engine/Script/ScriptFunction.h"
#include "Engine/Script/ScriptMemory.h"
#include "Engine/World/Entity.h"

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace Engine
{

class AssetDatabase;
struct AssetEntry;
class ScriptGame;

// Thrown by what scripts call, and by nothing else: it becomes an error in the script, at the line that called.
struct ScriptFailure
{
	std::string Message;
};
[[noreturn]] void FailScript(std::string message);

// Thrown where Lua would end the program: something of the engine's failed outside of every Call. That state can only
// be thrown away then.
struct ScriptBroken
{
	std::string Message;
};

// As lua_pushcfunction, but as an object of Lua's: a mere address would be another one after every start of the
// computer, and what scripts can hold must not depend on that.
inline void PushFunction(lua_State* L, lua_CFunction function)
{
	lua_pushnil(L);
	lua_pushcclosure(L, function, 1);
}

// A text of a script as people get to read it, in the log and in messages. Of a very long one the beginning.
std::string ShownText(std::string_view text);

// Something of Lua's that is kept: a function, a table.
class LuaReference
{
public:
	LuaReference() = default;
	LuaReference(lua_State* L, int index); // Of what lies there on the stack.
	~LuaReference() { Reset(); }
	LuaReference(LuaReference&& other) noexcept
		: m_Main(std::exchange(other.m_Main, nullptr)),
		  m_Number(std::exchange(other.m_Number, LUA_NOREF))
	{
	}
	LuaReference& operator=(LuaReference&& other) noexcept
	{
		std::swap(m_Main, other.m_Main);
		std::swap(m_Number, other.m_Number);
		return *this;
	}
	void Reset();
	explicit operator bool() const { return m_Main != nullptr; }
	void Push(lua_State* L) const { lua_rawgeti(L, LUA_REGISTRYINDEX, m_Number); }

private:
	lua_State* m_Main = nullptr;
	int m_Number = LUA_NOREF;
};

class ScriptState
{
public:
	// How much one call from the engine may do, counted in Lua's own steps, not in time: so the same script is stopped
	// at the same place on every computer. That is about half a second.
	static constexpr int64_t MostSteps = 100'000'000;
	// What the engine does for scripts is not in that. Whoever has it do too much would hold up the program for hours,
	// so here the clock is asked after all. No game that anybody would play comes near it.
	static constexpr int MostSeconds = 10;
	static constexpr size_t MostPlaces = 20; // That an error tells about.

	// `game` may be null: then scripts are only looked at. The functions have to stay where they are.
	ScriptState(AssetDatabase& assets, ScriptGame* game, uint64_t seed, const std::vector<ScriptFunction>& functions);
	~ScriptState();
	ScriptState(const ScriptState&) = delete;
	ScriptState& operator=(const ScriptState&) = delete;

	static ScriptState& Of(lua_State* L) { return **static_cast<ScriptState**>(lua_getextraspace(L)); }
	lua_State* Lua() const { return m_Lua; } // The main thread.
	// The thread whose code called the engine last, and is waiting for it now. What runs inside of that runs on it.
	lua_State* Current() const { return m_Current; }
	class Calling // To be there for as long as a function works that a script called.
	{
	public:
		explicit Calling(lua_State* L)
			: m_State(Of(L)),
			  m_Before(std::exchange(m_State.m_Current, L))
		{
		}
		~Calling() { m_State.m_Current = m_Before; }
		Calling(const Calling&) = delete;
		Calling& operator=(const Calling&) = delete;

	private:
		ScriptState& m_State;
		lua_State* m_Before;
	};
	const ScriptMemory& Memory() const { return m_Memory; }
	AssetDatabase& Assets() const { return m_Assets; }
	// Fails in what is run while a file is read, and where nothing is played.
	ScriptGame& Game() const;
	bool IsPlaying() const { return m_Game != nullptr; }

	// All of these work on the stack of the current thread.
	// Puts the text as a function there, which sees what scripts may see. `file` is what messages call it.
	bool Load(std::string_view text, const std::string& file);
	// Calls the function that lies below its arguments. If it fails there is nothing on the stack, and
	// TakeError tells about it.
	bool Call(int arguments, int results);
	// Runs something of the engine's that works with the tables on top of the stack, which it takes away and which
	// `run` finds as the only things on its stack. A script's table may have functions that answer for it (__index):
	// what they do wrong is an error as with Call, and the game is out of their reach. Without this around it Lua would
	// give up, which is a ScriptBroken.
	bool Read(const std::function<void(lua_State* L)>& run, int tables = 1);
	// Goes on with another thread, until it is over or waits. False: it failed.
	bool Resume(lua_State* thread, int arguments, int& results);
	ScriptError TakeError() { return std::exchange(m_Error, {}); }

	// What `require` gives for a file. It is read when somebody wants it for the first time.
	void Require(const std::string& name);
	// The same for one that is known. False: it has a mistake.
	bool PushModule(const AssetEntry& file);
	// The path of the file that a script names in `require`: "Scripts.Tools", "Scripts/Tools" or with .lua.
	static std::string PathOfModule(std::string_view name);
	struct Module
	{
		std::string Path;
		AssetId File;
		uint32_t Version = 0;
		LuaReference Value;
		bool IsLoading = false;
	};
	// As they were asked for. They stay where they are only until another one is asked for.
	std::vector<Module>& Modules() { return m_Modules; }
	// Reads the file and leaves what it returns on the stack.
	bool RunFile(const AssetEntry& file);
	bool RunText(std::string_view text, const std::string& path);
	// All that were asked for so far, also those with a mistake.
	const std::vector<AssetId>& FilesRead() const { return m_FilesRead; }

	bool IsLoading() const { return m_Loading > 0; }

	// Adds to what the call that runs has done. True: that is too much, so everything in it has to end.
	bool Count(int64_t steps);
	// What to say then.
	std::string DescribeLimit() const;

private:
	friend class StepLimit;
	bool RunInside(const std::function<void(lua_State* L)>& run, int arguments);
	friend void LuaHooks::BeginThread(lua_State* thread);
	friend void LuaHooks::Count(lua_State* L, int steps);
	static void* Allocate(void* state, void* block, size_t oldSize, size_t newSize);
	static int HandleError(lua_State* L);
	static int Break(lua_State* L);
	void StopAll(lua_State* L); // From now on every step of this thread fails.
	void FillPlainError();      // That a limit was reached, or that there is no more memory.
	static void CountSteps(lua_State* L, lua_Debug* debug);
	void FillError(lua_State* L, const char* message, int firstLevel);
	void OpenLibraries(uint64_t seed, const std::vector<ScriptFunction>& functions);

	ScriptMemory m_Memory;
	AssetDatabase& m_Assets;
	ScriptGame* m_Game;
	int m_Depth = 0;   // Calls from the engine that run inside each other.
	int m_Loading = 0; // Files and tables that are being read.
	int64_t m_Steps = 0;
	bool m_IsOver = false;                         // The limit was reached: everything has to end.
	bool m_IsLate = false;                         // And it was that of the time.
	int64_t m_NextLook = 0;                        // At the clock, in steps.
	std::chrono::steady_clock::time_point m_Began; // When the clock was asked first in this call. 0: not yet.
	// Lua asks for memory from the first moment on, so what counts it lies above.
	lua_State* m_Lua = nullptr;
	lua_State* m_Current = nullptr;
	LuaReference m_Environment;
	std::vector<Module> m_Modules;
	std::vector<AssetId> m_FilesRead;
	ScriptError m_Error;
};

} // namespace Engine
