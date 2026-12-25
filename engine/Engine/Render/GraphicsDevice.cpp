#include "Engine/Render/GraphicsDevice.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Product.h"
#include "Engine/Render/VulkanFunctions.h"
#include "Engine/Render/VulkanHandles.h"

#include <nvrhi/validation.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace Engine
{
namespace
{

constexpr const char* ValidationLayer = "VK_LAYER_KHRONOS_validation";

std::string Lower(std::string_view text)
{
	std::string lower(text);
	std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
	return lower;
}

std::string Environment(const char* name)
{
	const char* value = std::getenv(name);
	return value ? value : "";
}

bool Has(const std::vector<VkExtensionProperties>& extensions, std::string_view name)
{
	return std::ranges::any_of(extensions, [&](const auto& extension) { return name == extension.extensionName; });
}

// The features the engine needs, asked for and answered in the same chain of structures.
struct FeatureChain
{
	VkPhysicalDeviceFeatures2 Core{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
	VkPhysicalDeviceVulkan11Features Core11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
	VkPhysicalDeviceVulkan12Features Core12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
	VkPhysicalDeviceVulkan13Features Core13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
	VkPhysicalDeviceAccelerationStructureFeaturesKHR Acceleration{
		VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
	VkPhysicalDeviceRayQueryFeaturesKHR RayQuery{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
	VkPhysicalDeviceRayTracingPipelineFeaturesKHR RayPipeline{
		VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR};
	VkPhysicalDevicePresentIdFeaturesKHR PresentId{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
	VkPhysicalDevicePresentWaitFeaturesKHR PresentWait{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR};
	VkPhysicalDeviceDepthClipEnableFeaturesEXT DepthClip{
		VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT};

	FeatureChain(bool rayTracing, bool tellsWhenSeen, bool keepsWhatIsNearer)
	{
		Core.pNext = &Core11;
		Core11.pNext = &Core12;
		Core12.pNext = &Core13;
		void** next = &Core13.pNext;
		if (rayTracing)
		{
			*next = &Acceleration;
			Acceleration.pNext = &RayQuery;
			RayQuery.pNext = &RayPipeline;
			next = &RayPipeline.pNext;
		}
		if (tellsWhenSeen)
		{
			*next = &PresentId;
			PresentId.pNext = &PresentWait;
			next = &PresentWait.pNext;
		}
		if (keepsWhatIsNearer)
			*next = &DepthClip;
	}
	FeatureChain(const FeatureChain&) = delete;
	FeatureChain& operator=(const FeatureChain&) = delete;

	struct Needed
	{
		const char* Name;
		VkBool32* Value;
	};
	std::vector<Needed> AllNeeded()
	{
		return {
			{"samplerAnisotropy", &Core.features.samplerAnisotropy},
			{"independentBlend", &Core.features.independentBlend},
			{"depthClamp", &Core.features.depthClamp},
			{"depthBiasClamp", &Core.features.depthBiasClamp},
			{"fillModeNonSolid", &Core.features.fillModeNonSolid},
			{"imageCubeArray", &Core.features.imageCubeArray},
			{"shaderImageGatherExtended", &Core.features.shaderImageGatherExtended},
			{"shaderStorageImageExtendedFormats", &Core.features.shaderStorageImageExtendedFormats},
			{"shaderDrawParameters", &Core11.shaderDrawParameters},
			{"timelineSemaphore", &Core12.timelineSemaphore},
			{"bufferDeviceAddress", &Core12.bufferDeviceAddress},
			{"descriptorIndexing", &Core12.descriptorIndexing},
			{"runtimeDescriptorArray", &Core12.runtimeDescriptorArray},
			{"descriptorBindingPartiallyBound", &Core12.descriptorBindingPartiallyBound},
			{"descriptorBindingVariableDescriptorCount", &Core12.descriptorBindingVariableDescriptorCount},
			{"descriptorBindingSampledImageUpdateAfterBind", &Core12.descriptorBindingSampledImageUpdateAfterBind},
			{"descriptorBindingUpdateUnusedWhilePending", &Core12.descriptorBindingUpdateUnusedWhilePending},
			{"shaderSampledImageArrayNonUniformIndexing", &Core12.shaderSampledImageArrayNonUniformIndexing},
			{"hostQueryReset", &Core12.hostQueryReset},
			{"synchronization2", &Core13.synchronization2},
			{"dynamicRendering", &Core13.dynamicRendering},
			{"maintenance4", &Core13.maintenance4},
			{"shaderDemoteToHelperInvocation", &Core13.shaderDemoteToHelperInvocation},
		};
	}
};

// The pipelines are not used, but NVRHI takes them for granted where the rest is there.
constexpr const char* RayTracingExtensions[] = {VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME,
	VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME,
	VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME};
constexpr const char* SeenExtensions[] = {VK_KHR_PRESENT_ID_EXTENSION_NAME, VK_KHR_PRESENT_WAIT_EXTENSION_NAME};
// NVRHI ignores setDepthClipEnable(false) without the first, and says nothing. With the second, depths below 0 are kept
// as they are; without it, Vulkan does not say what becomes of them.
constexpr const char* NearerExtensions[] = {
	VK_EXT_DEPTH_CLIP_ENABLE_EXTENSION_NAME, VK_EXT_DEPTH_RANGE_UNRESTRICTED_EXTENSION_NAME};

struct Candidate
{
	VkPhysicalDevice Device = VK_NULL_HANDLE;
	AdapterInfo Info;
	uint32_t QueueFamily = 0;
};

Candidate Examine(const VulkanFunctions& vk, VkPhysicalDevice device, bool presents)
{
	Candidate candidate{device, {}, 0};
	AdapterInfo& info = candidate.Info;

	VkPhysicalDeviceProperties2 properties{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
	vk.vkGetPhysicalDeviceProperties2(device, &properties);
	info.Name = properties.properties.deviceName;
	info.Discrete = properties.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
	info.Software = properties.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;

	VkPhysicalDeviceMemoryProperties memory{};
	vk.vkGetPhysicalDeviceMemoryProperties(device, &memory);
	for (uint32_t i = 0; i < memory.memoryHeapCount; ++i)
		if (memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
			info.MemoryBytes = std::max<uint64_t>(info.MemoryBytes, memory.memoryHeaps[i].size);

	if (properties.properties.apiVersion < VK_API_VERSION_1_3)
	{
		info.Unusable = "it does not support Vulkan 1.3";
		return candidate;
	}

	uint32_t count = 0;
	vk.vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
	std::vector<VkExtensionProperties> extensions(count);
	vk.vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data());
	if (presents && !Has(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
		info.Unusable = "it cannot show pictures in a window";

	const auto has = [&](auto name) { return Has(extensions, name); };
	const bool rayExtensions = std::ranges::all_of(RayTracingExtensions, has),
			   seenExtensions = presents && std::ranges::all_of(SeenExtensions, has),
			   nearerExtensions = std::ranges::all_of(NearerExtensions, has);
	FeatureChain features(rayExtensions, seenExtensions, nearerExtensions);
	vk.vkGetPhysicalDeviceFeatures2(device, &features.Core);
	info.RayTracing = rayExtensions && features.Acceleration.accelerationStructure && features.RayQuery.rayQuery &&
					  features.RayPipeline.rayTracingPipeline;
	info.TellsWhenSeen = seenExtensions && features.PresentId.presentId && features.PresentWait.presentWait;
	info.KeepsWhatIsNearer = nearerExtensions && features.DepthClip.depthClipEnable;
	for (const auto& needed : features.AllNeeded())
		if (!*needed.Value)
			info.Unusable = std::string("it lacks the Vulkan feature ") + needed.Name;

	vk.vkGetPhysicalDeviceQueueFamilyProperties(device, &count, nullptr);
	std::vector<VkQueueFamilyProperties> families(count);
	vk.vkGetPhysicalDeviceQueueFamilyProperties(device, &count, families.data());
	constexpr VkQueueFlags NeededFlags = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
	const auto family =
		std::ranges::find_if(families, [](const auto& f) { return (f.queueFlags & NeededFlags) == NeededFlags; });
	if (family == families.end())
		info.Unusable = "it cannot draw";
	else
		candidate.QueueFamily = uint32_t(family - families.begin());
	return candidate;
}

int Rank(const AdapterInfo& info)
{
	return info.Discrete ? 2 : info.Software ? 0 : 1;
}

VKAPI_ATTR VkBool32 VKAPI_CALL OnVulkanMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
	VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* data, void* user)
{
	const std::string_view id = data->pMessageIdName ? data->pMessageIdName : "";
	if (id == "Loader Message") // About other programs' layers on this computer, not about ours.
		return VK_FALSE;
	const bool error = severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
	Log::Write(error ? LogLevel::Error : LogLevel::Warning, "Vulkan", data->pMessage);
	if (error)
		static_cast<GraphicsDevice*>(user)->CountError();
	return VK_FALSE;
}

} // namespace

struct GraphicsDevice::MessageCallback final : nvrhi::IMessageCallback
{
	explicit MessageCallback(GraphicsDevice& owner)
		: Owner(owner)
	{
	}
	void message(nvrhi::MessageSeverity severity, const char* text) override
	{
		const bool error = severity == nvrhi::MessageSeverity::Error || severity == nvrhi::MessageSeverity::Fatal;
		Log::Write(error                                      ? LogLevel::Error
				   : severity == nvrhi::MessageSeverity::Info ? LogLevel::Debug
															  : LogLevel::Warning,
			"NVRHI", text);
		if (error)
			Owner.CountError();
	}
	GraphicsDevice& Owner;
};

GraphicsDevice::GraphicsDevice()
	: m_Functions(std::make_unique<VulkanFunctions>()),
	  m_Handles(std::make_unique<VulkanHandles>()),
	  m_Messages(std::make_unique<MessageCallback>(*this))
{
}

GraphicsDevice::~GraphicsDevice()
{
	const VulkanFunctions& vk = *m_Functions;
	if (m_Handles->Nvrhi)
	{
		m_Handles->Nvrhi->waitForIdle();
		m_Handles->Nvrhi->runGarbageCollection();
	}
	m_Device = nullptr;
	m_Handles->Nvrhi = nullptr;
	if (m_Handles->Device)
		vk.vkDestroyDevice(m_Handles->Device, nullptr);
	if (m_Handles->Messenger)
		vk.vkDestroyDebugUtilsMessengerEXT(m_Handles->Instance, m_Handles->Messenger, nullptr);
	if (m_Handles->Instance && vk.vkDestroyInstance)
		vk.vkDestroyInstance(m_Handles->Instance, nullptr);
}

Result<std::unique_ptr<GraphicsDevice>> GraphicsDevice::Create(const GraphicsDeviceDesc& desc)
{
	std::unique_ptr<GraphicsDevice> device(new GraphicsDevice);
	if (Result<void> made = device->MakeInstance(desc); !made)
		return made.GetError();
	if (Result<void> chosen = device->ChooseAdapter(desc); !chosen)
		return chosen.GetError();
	if (Result<void> made = device->MakeDevice(desc); !made)
		return made.GetError();
	const AdapterInfo& adapter = device->Adapter();
	Log::Info("Render", "Drawing with {} ({} MB{}{})", adapter.Name, adapter.MemoryBytes >> 20,
		adapter.RayTracing ? ", ray tracing" : "", device->ValidationActive() ? ", validation layers on" : "");
	if (!adapter.KeepsWhatIsNearer)
		Log::Warning("Render",
			"{} lacks VK_EXT_depth_clip_enable or VK_EXT_depth_range_unrestricted: parts of the sun's shadows will be "
			"missing",
			adapter.Name);
	return device;
}

Result<void> GraphicsDevice::MakeInstance(const GraphicsDeviceDesc& desc)
{
	VulkanFunctions& vk = *m_Functions;
	if (Result<void> loaded = vk.OpenLibrary(); !loaded)
		return loaded;
	uint32_t version = 0;
	vk.vkEnumerateInstanceVersion(&version);
	if (version < VK_API_VERSION_1_3)
		return Error{"the installed Vulkan is older than 1.3: please update the graphics driver"};

	std::vector<const char*> layers, extensions;
	for (const std::string& name : desc.SurfaceExtensions)
		extensions.push_back(name.c_str());

	uint32_t count = 0;
	if (desc.Validation)
	{
		vk.vkEnumerateInstanceLayerProperties(&count, nullptr);
		std::vector<VkLayerProperties> available(count);
		vk.vkEnumerateInstanceLayerProperties(&count, available.data());
		m_ValidationActive = std::ranges::any_of(
			available, [](const auto& layer) { return std::strcmp(layer.layerName, ValidationLayer) == 0; });
		if (m_ValidationActive)
			layers.push_back(ValidationLayer);
		else
			Log::Warning("Render", "Vulkan's validation layers are not installed: only NVRHI checks what is drawn");
	}
	vk.vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
	std::vector<VkExtensionProperties> available(count);
	vk.vkEnumerateInstanceExtensionProperties(nullptr, &count, available.data());
	const bool messages = desc.Validation && Has(available, VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
	if (messages)
		extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

	VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO};
	application.pApplicationName = ProductName;
	application.pEngineName = ProductName;
	application.apiVersion = VK_API_VERSION_1_3;

	VkDebugUtilsMessengerCreateInfoEXT messenger{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
	messenger.messageSeverity =
		VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
	messenger.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
							VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
							VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
	messenger.pfnUserCallback = OnVulkanMessage;
	messenger.pUserData = this;

	// Wrong synchronization often looks right on one card and fails on another, so it is always checked too.
	const VkValidationFeatureEnableEXT enabled[] = {VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
	VkValidationFeaturesEXT features{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT};
	features.enabledValidationFeatureCount = uint32_t(std::size(enabled));
	features.pEnabledValidationFeatures = enabled;
	if (m_ValidationActive)
	{
		extensions.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
		features.pNext = messages ? &messenger : nullptr;
	}

	VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
	if (m_ValidationActive)
		info.pNext = &features;
	else if (messages)
		info.pNext = &messenger;
	info.pApplicationInfo = &application;
	info.enabledLayerCount = uint32_t(layers.size());
	info.ppEnabledLayerNames = layers.data();
	info.enabledExtensionCount = uint32_t(extensions.size());
	info.ppEnabledExtensionNames = extensions.data();
	if (const VkResult result = vk.vkCreateInstance(&info, nullptr, &m_Handles->Instance); result != VK_SUCCESS)
		return Error{std::string("Vulkan could not be started: ") + VulkanResultText(result)};
	if (Result<void> loaded = vk.LoadInstance(m_Handles->Instance); !loaded)
		return loaded;
	if (messages)
		vk.vkCreateDebugUtilsMessengerEXT(m_Handles->Instance, &messenger, nullptr, &m_Handles->Messenger);
	return {};
}

Result<void> GraphicsDevice::ChooseAdapter(const GraphicsDeviceDesc& desc)
{
	const VulkanFunctions& vk = *m_Functions;
	uint32_t count = 0;
	vk.vkEnumeratePhysicalDevices(m_Handles->Instance, &count, nullptr);
	std::vector<VkPhysicalDevice> devices(count);
	vk.vkEnumeratePhysicalDevices(m_Handles->Instance, &count, devices.data());

	const std::string wanted = Lower(desc.Adapter.empty() ? Environment("ENGINE_ADAPTER") : desc.Adapter);
	const Candidate* best = nullptr;
	std::vector<Candidate> candidates;
	candidates.reserve(devices.size());
	std::string all;
	for (const VkPhysicalDevice device : devices)
	{
		const Candidate& candidate = candidates.emplace_back(Examine(vk, device, !desc.SurfaceExtensions.empty()));
		const AdapterInfo& info = candidate.Info;
		m_Adapters.push_back(info);
		all += (all.empty() ? "" : ", ") + info.Name + (info.Unusable.empty() ? "" : " (" + info.Unusable + ")");
		if (!info.Unusable.empty() || Lower(info.Name).find(wanted) == std::string::npos)
			continue;
		if (!best || Rank(info) > Rank(best->Info) ||
			(Rank(info) == Rank(best->Info) && info.MemoryBytes > best->Info.MemoryBytes))
			best = &candidate;
	}
	if (!best)
		return Error{(wanted.empty() ? "no graphics card here can be used"
									 : "no usable graphics card's name contains \"" + wanted + "\"") +
					 ". Found: " + (all.empty() ? "none" : all)};
	m_Handles->PhysicalDevice = best->Device;
	m_Handles->QueueFamily = best->QueueFamily;
	m_Adapter = best->Info;
	return {};
}

Result<void> GraphicsDevice::MakeDevice(const GraphicsDeviceDesc& desc)
{
	VulkanFunctions& vk = *m_Functions;
	std::vector<const char*> extensions;
	if (!desc.SurfaceExtensions.empty())
		extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
	if (m_Adapter.RayTracing)
		extensions.insert(extensions.end(), std::begin(RayTracingExtensions), std::end(RayTracingExtensions));
	if (m_Adapter.TellsWhenSeen)
		extensions.insert(extensions.end(), std::begin(SeenExtensions), std::end(SeenExtensions));
	if (m_Adapter.KeepsWhatIsNearer)
		extensions.insert(extensions.end(), std::begin(NearerExtensions), std::end(NearerExtensions));

	FeatureChain features(m_Adapter.RayTracing, m_Adapter.TellsWhenSeen, m_Adapter.KeepsWhatIsNearer);
	for (const auto& needed : features.AllNeeded())
		*needed.Value = VK_TRUE;
	features.Acceleration.accelerationStructure = VK_TRUE;
	features.RayQuery.rayQuery = VK_TRUE;
	features.RayPipeline.rayTracingPipeline = VK_TRUE;
	features.PresentId.presentId = VK_TRUE;
	features.PresentWait.presentWait = VK_TRUE;
	features.DepthClip.depthClipEnable = VK_TRUE;

	const float priority = 1;
	VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
	queue.queueFamilyIndex = m_Handles->QueueFamily;
	queue.queueCount = 1;
	queue.pQueuePriorities = &priority;
	VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
	info.pNext = &features.Core;
	info.queueCreateInfoCount = 1;
	info.pQueueCreateInfos = &queue;
	info.enabledExtensionCount = uint32_t(extensions.size());
	info.ppEnabledExtensionNames = extensions.data();
	if (const VkResult result = vk.vkCreateDevice(m_Handles->PhysicalDevice, &info, nullptr, &m_Handles->Device);
		result != VK_SUCCESS)
		return Error{m_Adapter.Name + " could not be opened: " + VulkanResultText(result)};
	if (Result<void> loaded = vk.LoadDevice(m_Handles->Device); !loaded)
		return loaded;
	vk.vkGetDeviceQueue(m_Handles->Device, m_Handles->QueueFamily, 0, &m_Handles->Queue);

	std::vector<const char*> instanceExtensions;
	if (m_Handles->Messenger)
		instanceExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
	nvrhi::vulkan::DeviceDesc device;
	device.errorCB = m_Messages.get();
	device.instance = m_Handles->Instance;
	device.physicalDevice = m_Handles->PhysicalDevice;
	device.device = m_Handles->Device;
	device.graphicsQueue = m_Handles->Queue;
	device.graphicsQueueIndex = int(m_Handles->QueueFamily);
	device.instanceExtensions = instanceExtensions.data();
	device.numInstanceExtensions = instanceExtensions.size();
	device.deviceExtensions = extensions.data();
	device.numDeviceExtensions = extensions.size();
	device.bufferDeviceAddressSupported = true;
	FillNvrhiFunctions(vk, m_Handles->Instance, m_Handles->Device);
	m_Handles->Nvrhi = nvrhi::vulkan::createDevice(device);
	if (!m_Handles->Nvrhi)
		return Error{"NVRHI could not take over the graphics device"};
	m_Device = desc.Validation ? nvrhi::validation::createValidationLayer(m_Handles->Nvrhi)
							   : nvrhi::DeviceHandle(m_Handles->Nvrhi);
	return {};
}

Result<Image> GraphicsDevice::ReadBack(nvrhi::ITexture* texture)
{
	const nvrhi::TextureDesc& source = texture->getDesc();
	const bool blueFirst = source.format == nvrhi::Format::BGRA8_UNORM || source.format == nvrhi::Format::SBGRA8_UNORM;
	if (!blueFirst && source.format != nvrhi::Format::RGBA8_UNORM && source.format != nvrhi::Format::SRGBA8_UNORM)
		return Error{std::string("a texture of format ") + nvrhi::getFormatInfo(source.format).name +
					 " cannot be read as a picture"};

	nvrhi::TextureDesc desc;
	desc.width = source.width;
	desc.height = source.height;
	desc.format = source.format;
	desc.debugName = "ReadBack";
	desc.initialState = nvrhi::ResourceStates::CopyDest;
	desc.keepInitialState = true;
	const nvrhi::StagingTextureHandle staging = m_Device->createStagingTexture(desc, nvrhi::CpuAccessMode::Read);
	const nvrhi::CommandListHandle commands = m_Device->createCommandList();
	commands->open();
	commands->copyTexture(staging, nvrhi::TextureSlice(), texture, nvrhi::TextureSlice());
	commands->close();
	m_Device->executeCommandList(commands);
	m_Device->waitForIdle();

	size_t rowPitch = 0;
	const auto* rows = static_cast<const uint8_t*>(
		m_Device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch));
	if (!rows)
		return Error{"the picture could not be read back from the graphics card"};
	Image image(source.width, source.height);
	for (uint32_t y = 0; y < image.Height; ++y)
		std::memcpy(image.At(0, y), rows + y * rowPitch, size_t(image.Width) * 4);
	m_Device->unmapStagingTexture(staging);
	if (blueFirst)
		for (size_t i = 0; i < image.Pixels.size(); i += 4)
			std::swap(image.Pixels[i], image.Pixels[i + 2]);
	return image;
}

} // namespace Engine
