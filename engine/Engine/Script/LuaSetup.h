#pragma once
// What is different in our Lua. Its own lua.h includes this file (LUA_USER_H), so its code stays as it is.

// Of a random one the order in which `pairs` goes through a table would follow, and the same game has to be the same.
#define luai_makeseed(L) 0x5bd1e995u

// Paths in messages are not cut off.
#undef LUA_IDSIZE
#define LUA_IDSIZE 260
