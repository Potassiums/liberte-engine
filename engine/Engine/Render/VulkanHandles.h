#pragma once
// The Vulkan objects behind a GraphicsDevice, for the swapchain and nobody else.
#include <nvrhi/vulkan.h>

namespace Engine
{

struct VulkanHandles
{
	VkInstance Instance = VK_NULL_HANDLE;
	VkDebugUtilsMessengerEXT Messenger = VK_NULL_HANDLE;
	VkPhysicalDevice PhysicalDevice = VK_NULL_HANDLE;
	VkDevice Device = VK_NULL_HANDLE;
	VkQueue Queue = VK_NULL_HANDLE; // Graphics, compute, copies and presenting.
	uint32_t QueueFamily = 0;
	nvrhi::vulkan::DeviceHandle Nvrhi; // Without the validation NVRHI wraps around it.
};

} // namespace Engine
