#include "Engine/Render/VulkanFunctions.h"

#include <nvrhi/vulkan.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace Engine
{
namespace
{

PFN_vkGetInstanceProcAddr FindLoader()
{
	// The library stays loaded until the program ends: drivers leave threads behind that still run its code.
#ifdef _WIN32
	const HMODULE library = LoadLibraryW(L"vulkan-1.dll");
	return library ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(
						 reinterpret_cast<void*>(GetProcAddress(library, "vkGetInstanceProcAddr")))
				   : nullptr;
#else
#ifdef __APPLE__
	constexpr const char* Names[] = {"libvulkan.dylib", "libvulkan.1.dylib", "/usr/local/lib/libvulkan.dylib"};
#else
	constexpr const char* Names[] = {"libvulkan.so.1", "libvulkan.so"};
#endif
	for (const char* name : Names)
		if (void* library = dlopen(name, RTLD_NOW | RTLD_LOCAL))
			return reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(library, "vkGetInstanceProcAddr"));
	return nullptr;
#endif
}

Error Missing(const char* name)
{
	return Error{std::string("the graphics driver does not offer ") + name + ": please update it"};
}

} // namespace

#define ENGINE_VULKAN_LOAD(name)                                                                                       \
	name = reinterpret_cast<PFN_##name>(find(#name));                                                                  \
	if (!name)                                                                                                         \
		return Missing(#name);
#define ENGINE_VULKAN_LOAD_OPTIONAL(name) name = reinterpret_cast<PFN_##name>(find(#name));

Result<void> VulkanFunctions::OpenLibrary()
{
	vkGetInstanceProcAddr = FindLoader();
	if (!vkGetInstanceProcAddr)
		return Error{"Vulkan was not found on this computer: please install a current graphics driver"};
	const auto find = [&](const char* name) { return vkGetInstanceProcAddr(nullptr, name); };
	ENGINE_VULKAN_GLOBAL(ENGINE_VULKAN_LOAD)
	return {};
}

Result<void> VulkanFunctions::LoadInstance(VkInstance instance)
{
	const auto find = [&](const char* name) { return vkGetInstanceProcAddr(instance, name); };
	ENGINE_VULKAN_INSTANCE(ENGINE_VULKAN_LOAD)
	ENGINE_VULKAN_INSTANCE_OPTIONAL(ENGINE_VULKAN_LOAD_OPTIONAL)
	return {};
}

Result<void> VulkanFunctions::LoadDevice(VkDevice device)
{
	const auto find = [&](const char* name) { return vkGetDeviceProcAddr(device, name); };
	ENGINE_VULKAN_DEVICE(ENGINE_VULKAN_LOAD)
	ENGINE_VULKAN_DEVICE_OPTIONAL(ENGINE_VULKAN_LOAD_OPTIONAL)
	return {};
}

const char* VulkanResultText(VkResult result)
{
	return nvrhi::vulkan::resultToString(result);
}

} // namespace Engine
