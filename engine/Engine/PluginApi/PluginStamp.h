#pragma once
// What a module says about itself before any C++ type crosses the border: plain data only, so it can be read whatever
// compiler made it.
#include <cstdint>
#include <string_view>

namespace Engine
{

// Major goes up when something that is there changes its meaning or goes away, minor when something is added.
inline constexpr int32_t s_PluginApiMajor = 1;
inline constexpr int32_t s_PluginApiMinor = 0;
inline constexpr uint32_t s_PluginMagic = 0x4E47504C;

struct PluginStamp
{
	uint32_t StructSize = 0;
	uint32_t Magic = 0;
	int32_t ApiMajor = 0;
	int32_t ApiMinor = 0;
	const char* Build = nullptr; // s_PluginBuild
	const char* Key = nullptr;   // Of the headers it was built from: cmake/PluginApi.cmake.
};

#define ENGINE_TEXT_OF_(x) #x
#define ENGINE_TEXT_OF(x) ENGINE_TEXT_OF_(x)

#if defined(_WIN32)
#define ENGINE_PLUGIN_SYSTEM "windows"
#elif defined(__APPLE__)
#define ENGINE_PLUGIN_SYSTEM "macos"
#else
#define ENGINE_PLUGIN_SYSTEM "linux"
#endif
#if defined(_M_ARM64) || defined(__aarch64__)
#define ENGINE_PLUGIN_PROCESSOR "-arm64"
#else
#define ENGINE_PLUGIN_PROCESSOR "-x64"
#endif
#if defined(_DEBUG) || (!defined(_MSC_VER) && !defined(NDEBUG))
#define ENGINE_PLUGIN_KIND "-debug"
#else
#define ENGINE_PLUGIN_KIND ""
#endif
#if defined(__SANITIZE_ADDRESS__)
#define ENGINE_PLUGIN_CHECKED "-asan"
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define ENGINE_PLUGIN_CHECKED "-asan"
#endif
#endif
#ifndef ENGINE_PLUGIN_CHECKED
#define ENGINE_PLUGIN_CHECKED ""
#endif

// The folder in a plugin's bin/ with the modules for this build. The runtime library of a debug build arranges the
// standard library's types differently, and so does AddressSanitizer. cmake/PluginApi.cmake says the same.
inline constexpr const char* s_PluginPlatform =
	ENGINE_PLUGIN_SYSTEM ENGINE_PLUGIN_PROCESSOR ENGINE_PLUGIN_KIND ENGINE_PLUGIN_CHECKED;

// The compiler with its version: another one may write types differently.
#if defined(__clang__)
#define ENGINE_PLUGIN_COMPILER "clang " ENGINE_TEXT_OF(__clang_major__)
#elif defined(_MSC_VER)
#define ENGINE_PLUGIN_COMPILER "msvc " ENGINE_TEXT_OF(_MSC_VER)
#else
#define ENGINE_PLUGIN_COMPILER "gcc " ENGINE_TEXT_OF(__GNUC__)
#endif
inline constexpr const char* s_PluginBuild =
	ENGINE_PLUGIN_COMPILER " " ENGINE_PLUGIN_SYSTEM ENGINE_PLUGIN_PROCESSOR ENGINE_PLUGIN_KIND ENGINE_PLUGIN_CHECKED;

// What a module exports.
inline constexpr const char* s_PluginStampFunction = "EnginePluginGetStamp";
inline constexpr const char* s_PluginCreateFunction = "EnginePluginCreate";
inline constexpr const char* s_EditorPluginCreateFunction = "EnginePluginCreateEditor";

} // namespace Engine
