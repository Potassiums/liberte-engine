// NVRHI, linked statically, calls Vulkan through a table that the program has to provide and fill. This is the only
// file that needs Vulkan's C++ header, which takes long to compile.
#include "Engine/Render/VulkanFunctions.h"

#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace Engine
{

void FillNvrhiFunctions(const VulkanFunctions& functions, VkInstance instance, VkDevice device)
{
	VULKAN_HPP_DEFAULT_DISPATCHER.init(
		instance, functions.vkGetInstanceProcAddr, device, functions.vkGetDeviceProcAddr);
}

} // namespace Engine
