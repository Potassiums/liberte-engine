#pragma once
// What is different in our Lua. Its own lua.h includes this file (LUA_USER_H), so its code stays as it is.

struct lua_State;

namespace Engine::LuaHooks // In ScriptState.cpp.
{
void BeginThread(lua_State* thread);
void Count(lua_State* L, int steps); // Fails when it is too much.
bool IsTooMuch();
} // namespace Engine::LuaHooks

// Of a random one the order in which `pairs` goes through a table would follow, and the same game has to be the same.
#define luai_makeseed(L) 0x5bd1e995u

// Paths in messages are not cut off.
#undef LUA_IDSIZE
#define LUA_IDSIZE 260

// Of an address only that part is shown which is the same in every run (ScriptMemory.h).
#undef lua_pointer2str
#define lua_pointer2str(buffer, size, pointer)                                                                         \
	l_sprintf(buffer, size, "0x%08x", static_cast<unsigned>(reinterpret_cast<size_t>(pointer) & 0xFFFFFFFFu))

// Lua counts the steps of each coroutine by themselves. One that is begun has to take part in the limit.
#define luai_userstatethread(L, thread) Engine::LuaHooks::BeginThread(thread)

// Lua's limit counts what Lua runs, but not what happens inside of one of its library's functions. Those that go
// through a table do so with these two,
#ifdef ltablib_c
#define lua_geti(L, index, number) (Engine::LuaHooks::Count(L, 1), lua_geti(L, index, number))
#endif
// and whoever looks for a pattern asks at every try whether something unlikely has happened, and gives up then.
#ifdef lstrlib_c
#undef luai_unlikely
#define luai_unlikely(x) ((x) || Engine::LuaHooks::IsTooMuch())
// Looking for a plain text does not ask that, but compares. It takes this for the place it was looking for.
#define memcmp(a, b, size) (Engine::LuaHooks::IsTooMuch() ? 0 : memcmp(a, b, size))
#define lua_topointer(L, index)                                                                                        \
	reinterpret_cast<const void*>(reinterpret_cast<size_t>(lua_topointer(L, index)) & 0xFFFFFFFFu)
#endif
