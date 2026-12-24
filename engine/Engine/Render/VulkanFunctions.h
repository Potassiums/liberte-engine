#pragma once
// The few Vulkan functions that are called directly: making the device and presenting. All drawing goes through NVRHI.
// They are found while running, so that a machine without Vulkan gets a message and not a program that won't start.
#include "Engine/Core/Result.h"

#include <vulkan/vulkan.h>

namespace Engine
{

#define ENGINE_VULKAN_GLOBAL(X)                                                                                        \
	X(vkCreateInstance)                                                                                                \
	X(vkEnumerateInstanceVersion)                                                                                      \
	X(vkEnumerateInstanceLayerProperties)                                                                              \
	X(vkEnumerateInstanceExtensionProperties)

#define ENGINE_VULKAN_INSTANCE(X)                                                                                      \
	X(vkDestroyInstance)                                                                                               \
	X(vkEnumeratePhysicalDevices)                                                                                      \
	X(vkGetPhysicalDeviceProperties2)                                                                                  \
	X(vkGetPhysicalDeviceFeatures2)                                                                                    \
	X(vkGetPhysicalDeviceMemoryProperties)                                                                             \
	X(vkGetPhysicalDeviceQueueFamilyProperties)                                                                        \
	X(vkEnumerateDeviceExtensionProperties)                                                                            \
	X(vkCreateDevice)                                                                                                  \
	X(vkGetDeviceProcAddr)

// Only there when their extension is on; null otherwise.
#define ENGINE_VULKAN_INSTANCE_OPTIONAL(X)                                                                             \
	X(vkCreateDebugUtilsMessengerEXT)                                                                                  \
	X(vkDestroyDebugUtilsMessengerEXT)                                                                                 \
	X(vkDestroySurfaceKHR)                                                                                             \
	X(vkGetPhysicalDeviceSurfaceSupportKHR)                                                                            \
	X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)                                                                       \
	X(vkGetPhysicalDeviceSurfaceFormatsKHR)                                                                            \
	X(vkGetPhysicalDeviceSurfacePresentModesKHR)

#define ENGINE_VULKAN_DEVICE(X)                                                                                        \
	X(vkDestroyDevice)                                                                                                 \
	X(vkDeviceWaitIdle)                                                                                                \
	X(vkGetDeviceQueue)                                                                                                \
	X(vkCreateSemaphore)                                                                                               \
	X(vkDestroySemaphore)

#define ENGINE_VULKAN_DEVICE_OPTIONAL(X)                                                                               \
	X(vkCreateSwapchainKHR)                                                                                            \
	X(vkDestroySwapchainKHR)                                                                                           \
	X(vkGetSwapchainImagesKHR)                                                                                         \
	X(vkAcquireNextImageKHR)                                                                                           \
	X(vkQueuePresentKHR)                                                                                               \
	X(vkWaitForPresentKHR)

struct VulkanFunctions
{
#define ENGINE_VULKAN_MEMBER(name) PFN_##name name = nullptr;
	ENGINE_VULKAN_MEMBER(vkGetInstanceProcAddr)
	ENGINE_VULKAN_GLOBAL(ENGINE_VULKAN_MEMBER)
	ENGINE_VULKAN_INSTANCE(ENGINE_VULKAN_MEMBER)
	ENGINE_VULKAN_INSTANCE_OPTIONAL(ENGINE_VULKAN_MEMBER)
	ENGINE_VULKAN_DEVICE(ENGINE_VULKAN_MEMBER)
	ENGINE_VULKAN_DEVICE_OPTIONAL(ENGINE_VULKAN_MEMBER)
#undef ENGINE_VULKAN_MEMBER

	Result<void> OpenLibrary();
	Result<void> LoadInstance(VkInstance instance);
	Result<void> LoadDevice(VkDevice device);
};

// Before NVRHI's device is made. There is one table for the whole program, so only one device can be open at a time.
void FillNvrhiFunctions(const VulkanFunctions& functions, VkInstance instance, VkDevice device);

const char* VulkanResultText(VkResult result);

} // namespace Engine
