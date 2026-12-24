#include "Engine/Render/Swapchain.h"

#include "Engine/Core/Log.h"
#include "Engine/Platform/Window.h"
#include "Engine/Render/GraphicsDevice.h"
#include "Engine/Render/ScreenPace.h"
#include "Engine/Render/VulkanFunctions.h"
#include "Engine/Render/VulkanHandles.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <vector>

namespace Engine
{

// How many frames the processor may be ahead of the graphics card.
constexpr size_t FramesAhead = 2;
// Nanoseconds. The screen may show nothing of a window, and the program goes on all the same.
constexpr uint64_t LongestWaitForScreen = 100'000'000;
// Pictures that are not waited for after one that was not seen.
constexpr int PicturesUnasked = 60;

static double PictureOfScreen() // In seconds. Of the main screen, because nobody says which one a window is on.
{
	GLFWmonitor* screen = glfwGetPrimaryMonitor();
	const GLFWvidmode* mode = screen ? glfwGetVideoMode(screen) : nullptr;
	return 1.0 / (mode && mode->refreshRate > 0 ? mode->refreshRate : 60);
}

struct Swapchain::Parts
{
	VkSurfaceKHR Surface = VK_NULL_HANDLE;
	VkSwapchainKHR Chain = VK_NULL_HANDLE;
	struct Picture
	{
		nvrhi::TextureHandle Texture;
		nvrhi::FramebufferHandle Framebuffer;
		VkSemaphore Drawn = VK_NULL_HANDLE; // One for each picture: presenting it may still wait for the last one.
	};
	std::vector<Picture> Pictures;
	struct Frame
	{
		VkSemaphore Acquired = VK_NULL_HANDLE;
		nvrhi::EventQueryHandle Done;
		bool Waiting = false;
	};
	std::array<Frame, FramesAhead> Frames;
	size_t Frame = 0;
	uint32_t Picture = 0;
	uint64_t Presented = 0; // How many the chain was given, and by that the number of the last one.
	ScreenPace Pace{PictureOfScreen()};
	int Unasked = 0;
	nvrhi::CommandListHandle Commands;
};

Swapchain::Swapchain(GraphicsDevice& device, const Window& window, const SwapchainDesc& desc)
	: m_Device(device),
	  m_Window(window),
	  m_Desc(desc),
	  m_Parts(std::make_unique<Parts>())
{
}

Result<std::unique_ptr<Swapchain>> Swapchain::Create(
	GraphicsDevice& device, const Window& window, const SwapchainDesc& desc)
{
	std::unique_ptr<Swapchain> chain(new Swapchain(device, window, desc));
	const VulkanHandles& handles = device.Handles();
	const VkResult result =
		glfwCreateWindowSurface(handles.Instance, window.Native(), nullptr, &chain->m_Parts->Surface);
	if (result != VK_SUCCESS)
		return Error{std::string("Vulkan cannot draw into this window: ") + VulkanResultText(result)};
	VkBool32 supported = VK_FALSE;
	device.Functions().vkGetPhysicalDeviceSurfaceSupportKHR(
		handles.PhysicalDevice, handles.QueueFamily, chain->m_Parts->Surface, &supported);
	if (!supported)
		return Error{device.Adapter().Name + " cannot show pictures in this window"};

	VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
	for (auto& frame : chain->m_Parts->Frames)
	{
		device.Functions().vkCreateSemaphore(handles.Device, &semaphore, nullptr, &frame.Acquired);
		frame.Done = device.Nvrhi()->createEventQuery();
	}
	chain->m_Parts->Commands = device.Nvrhi()->createCommandList();
	if (Result<void> made = chain->Make(); !made)
		return made.GetError();
	return chain;
}

Swapchain::~Swapchain()
{
	Release();
	const VulkanFunctions& vk = m_Device.Functions();
	const VulkanHandles& handles = m_Device.Handles();
	for (auto& frame : m_Parts->Frames)
		if (frame.Acquired)
			vk.vkDestroySemaphore(handles.Device, frame.Acquired, nullptr);
	if (m_Parts->Surface)
		vk.vkDestroySurfaceKHR(handles.Instance, m_Parts->Surface, nullptr);
}

void Swapchain::Release()
{
	const VulkanFunctions& vk = m_Device.Functions();
	const VkDevice device = m_Device.Handles().Device;
	vk.vkDeviceWaitIdle(device);
	for (auto& picture : m_Parts->Pictures)
		vk.vkDestroySemaphore(device, picture.Drawn, nullptr);
	m_Parts->Pictures.clear();
	m_Device.Nvrhi()->runGarbageCollection();
	if (m_Parts->Chain)
		vk.vkDestroySwapchainKHR(device, m_Parts->Chain, nullptr);
	m_Parts->Chain = VK_NULL_HANDLE;
	m_Parts->Presented = 0;
}

Result<void> Swapchain::Make()
{
	const VulkanFunctions& vk = m_Device.Functions();
	const VulkanHandles& handles = m_Device.Handles();
	const VkSurfaceKHR surface = m_Parts->Surface;
	Release();
	m_OutOfDate = false;
	m_Size = {0, 0};

	VkSurfaceCapabilitiesKHR can{};
	vk.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(handles.PhysicalDevice, surface, &can);
	VkExtent2D extent = can.currentExtent;
	if (extent.width == ~0u) // The window system leaves the size to us.
	{
		const uvec2 pixels = m_Window.PixelSize();
		extent.width = std::clamp(pixels.x, can.minImageExtent.width, can.maxImageExtent.width);
		extent.height = std::clamp(pixels.y, can.minImageExtent.height, can.maxImageExtent.height);
	}
	if (extent.width == 0 || extent.height == 0)
		return {};

	uint32_t count = 0;
	vk.vkGetPhysicalDeviceSurfaceFormatsKHR(handles.PhysicalDevice, surface, &count, nullptr);
	std::vector<VkSurfaceFormatKHR> formats(count);
	vk.vkGetPhysicalDeviceSurfaceFormatsKHR(handles.PhysicalDevice, surface, &count, formats.data());
	VkSurfaceFormatKHR format{};
	using Choice = std::pair<VkFormat, nvrhi::Format>;
	const Choice light[] = {
		{VK_FORMAT_B8G8R8A8_SRGB, nvrhi::Format::SBGRA8_UNORM}, {VK_FORMAT_R8G8B8A8_SRGB, nvrhi::Format::SRGBA8_UNORM}};
	const Choice screen[] = {
		{VK_FORMAT_B8G8R8A8_UNORM, nvrhi::Format::BGRA8_UNORM}, {VK_FORMAT_R8G8B8A8_UNORM, nvrhi::Format::RGBA8_UNORM}};
	for (const auto& [wanted, same] : m_Desc.TakesLight ? light : screen)
		for (const VkSurfaceFormatKHR& offered : formats)
			if (!format.format && offered.format == wanted && offered.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
			{
				format = offered;
				m_Format = same;
			}
	if (!format.format)
		return Error{"the window offers no picture format with sRGB colours"};

	vk.vkGetPhysicalDeviceSurfacePresentModesKHR(handles.PhysicalDevice, surface, &count, nullptr);
	std::vector<VkPresentModeKHR> modes(count);
	vk.vkGetPhysicalDeviceSurfacePresentModesKHR(handles.PhysicalDevice, surface, &count, modes.data());
	VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR; // The only one that is always there.
	if (!m_Desc.VerticalSync)
		for (const VkPresentModeKHR better : {VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR})
			if (std::ranges::find(modes, better) != modes.end())
				mode = better;

	VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
	info.surface = surface;
	info.minImageCount = std::max(3u, can.minImageCount);
	if (can.maxImageCount > 0)
		info.minImageCount = std::min(info.minImageCount, can.maxImageCount);
	info.imageFormat = format.format;
	info.imageColorSpace = format.colorSpace;
	info.imageExtent = extent;
	info.imageArrayLayers = 1;
	info.imageUsage =
		VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	info.preTransform = can.currentTransform;
	info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	info.presentMode = mode;
	info.clipped = VK_FALSE; // Screenshots need the hidden parts too.
	if (const VkResult result = vk.vkCreateSwapchainKHR(handles.Device, &info, nullptr, &m_Parts->Chain);
		result != VK_SUCCESS)
		return Error{std::string("the window's pictures could not be made: ") + VulkanResultText(result)};

	vk.vkGetSwapchainImagesKHR(handles.Device, m_Parts->Chain, &count, nullptr);
	std::vector<VkImage> images(count);
	vk.vkGetSwapchainImagesKHR(handles.Device, m_Parts->Chain, &count, images.data());
	for (const VkImage image : images)
	{
		nvrhi::TextureDesc desc;
		desc.width = extent.width;
		desc.height = extent.height;
		desc.format = m_Format;
		desc.debugName = "Window";
		desc.isRenderTarget = true;
		desc.initialState = nvrhi::ResourceStates::Present;
		desc.keepInitialState = true;
		auto& picture = m_Parts->Pictures.emplace_back();
		picture.Texture =
			m_Device.Nvrhi()->createHandleForNativeTexture(nvrhi::ObjectTypes::VK_Image, nvrhi::Object(image), desc);
		picture.Framebuffer =
			m_Device.Nvrhi()->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(picture.Texture));
		VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
		vk.vkCreateSemaphore(handles.Device, &semaphore, nullptr, &picture.Drawn);
	}
	m_Size = {extent.width, extent.height};
	return {};
}

nvrhi::IFramebuffer* Swapchain::Begin()
{
	const VulkanFunctions& vk = m_Device.Functions();
	const VulkanHandles& handles = m_Device.Handles();
	auto& frame = m_Parts->Frames[m_Parts->Frame];
	if (frame.Waiting)
	{
		m_Device.Nvrhi()->waitEventQuery(frame.Done);
		m_Device.Nvrhi()->resetEventQuery(frame.Done);
		frame.Waiting = false;
	}

	// Twice: the first time may find that the window has changed since.
	for (int attempt = 0; attempt < 2; ++attempt)
	{
		if (m_OutOfDate || !m_Parts->Chain || m_Window.PixelSize() != m_Size)
			if (const Result<void> made = Make(); !made)
			{
				Log::Error("Render", "{}", made.GetError().Describe());
				return nullptr;
			}
		if (!m_Parts->Chain)
			return nullptr;
		const VkResult result = vk.vkAcquireNextImageKHR(
			handles.Device, m_Parts->Chain, UINT64_MAX, frame.Acquired, VK_NULL_HANDLE, &m_Parts->Picture);
		if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR)
		{
			m_OutOfDate = result == VK_SUBOPTIMAL_KHR;
			handles.Nvrhi->queueWaitForSemaphore(nvrhi::CommandQueue::Graphics, frame.Acquired, 0);
			return m_Parts->Pictures[m_Parts->Picture].Framebuffer;
		}
		m_OutOfDate = true;
		if (result != VK_ERROR_OUT_OF_DATE_KHR)
			Log::Error("Render", "No picture for the window: {}", VulkanResultText(result));
	}
	return nullptr;
}

void Swapchain::Present()
{
	const VulkanHandles& handles = m_Device.Handles();
	auto& picture = m_Parts->Pictures[m_Parts->Picture];
	auto& frame = m_Parts->Frames[m_Parts->Frame];

	// An empty list carries the signal, and leaves the picture in the state presenting needs.
	handles.Nvrhi->queueSignalSemaphore(nvrhi::CommandQueue::Graphics, picture.Drawn, 0);
	m_Parts->Commands->open();
	m_Parts->Commands->close();
	m_Device.Nvrhi()->executeCommandList(m_Parts->Commands);

	VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
	info.waitSemaphoreCount = 1;
	info.pWaitSemaphores = &picture.Drawn;
	info.swapchainCount = 1;
	info.pSwapchains = &m_Parts->Chain;
	info.pImageIndices = &m_Parts->Picture;
	const uint64_t number = ++m_Parts->Presented;
	VkPresentIdKHR numbers{VK_STRUCTURE_TYPE_PRESENT_ID_KHR};
	numbers.swapchainCount = 1;
	numbers.pPresentIds = &number;
	if (m_Device.Adapter().TellsWhenSeen)
		info.pNext = &numbers;
	const VkResult result = m_Device.Functions().vkQueuePresentKHR(handles.Queue, &info);
	if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
		m_OutOfDate = true;
	else if (result != VK_SUCCESS)
		Log::Error("Render", "The picture could not be shown: {}", VulkanResultText(result));

	m_Device.Nvrhi()->setEventQuery(frame.Done, nvrhi::CommandQueue::Graphics);
	frame.Waiting = true;
	m_Parts->Frame = (m_Parts->Frame + 1) % FramesAhead;
	m_Device.Nvrhi()->runGarbageCollection();
}

bool Swapchain::WaitForScreen()
{
	Parts& parts = *m_Parts;
	if (!m_Device.Adapter().TellsWhenSeen || !parts.Chain || parts.Presented <= parts.Pace.Behind())
		return false;
	if (parts.Unasked > 0)
	{
		parts.Unasked--;
		return false;
	}
	const VkResult result = m_Device.Functions().vkWaitForPresentKHR(
		m_Device.Handles().Device, parts.Chain, parts.Presented - parts.Pace.Behind(), LongestWaitForScreen);
	const bool wasSeen = result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR;
	if (wasSeen)
		parts.Pace.Begin(glfwGetTime());
	else
		parts.Unasked = PicturesUnasked;
	return wasSeen;
}

} // namespace Engine
