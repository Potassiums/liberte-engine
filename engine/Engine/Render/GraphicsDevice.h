#pragma once
// The graphics card, opened through Vulkan 1.3 and handed to NVRHI. With or without a window.
#include "Engine/Core/Image.h"
#include "Engine/Core/Result.h"

#include <nvrhi/nvrhi.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Engine
{

struct VulkanFunctions;
struct VulkanHandles;

struct AdapterInfo
{
	std::string Name;
	bool Discrete = false;    // A card of its own, not a part of the processor.
	bool Software = false;    // The processor plays the card (lavapipe).
	uint64_t MemoryBytes = 0; // Its own.
	bool RayTracing = false;
	bool TellsWhenSeen = false;     // When a picture has come to the screen.
	bool KeepsWhatIsNearer = false; // Can draw what lies before the near side. Without it the sun's shadows have holes.
	std::string Unusable;           // Why it cannot be used; empty: it can.
};

struct GraphicsDeviceDesc
{
	// Part of an adapter's name, in any case. Empty: the best one there is, a discrete card before all others.
	// The environment variable ENGINE_ADAPTER does the same where this is empty.
	std::string Adapter;
	bool Validation = false;
	// Extensions the window system asks for (Window::RequiredExtensions); empty: no pictures go to a window.
	std::vector<std::string> SurfaceExtensions;
};

class GraphicsDevice
{
public:
	static Result<std::unique_ptr<GraphicsDevice>> Create(const GraphicsDeviceDesc& desc);
	~GraphicsDevice();
	GraphicsDevice(const GraphicsDevice&) = delete;
	GraphicsDevice& operator=(const GraphicsDevice&) = delete;

	nvrhi::IDevice* Nvrhi() const { return m_Device; }
	const AdapterInfo& Adapter() const { return m_Adapter; }
	const std::vector<AdapterInfo>& Adapters() const { return m_Adapters; } // All there are, usable or not.

	// Whether the validation layers of Vulkan are really there, and what they and NVRHI found wrong so far.
	bool ValidationActive() const { return m_ValidationActive; }
	uint32_t ErrorCount() const { return m_Errors; }
	void CountError() { ++m_Errors; }

	// The picture in a texture of format RGBA8 or BGRA8. Waits for the card.
	Result<Image> ReadBack(nvrhi::ITexture* texture);

	const VulkanFunctions& Functions() const { return *m_Functions; }
	const VulkanHandles& Handles() const { return *m_Handles; }

private:
	GraphicsDevice();
	Result<void> MakeInstance(const GraphicsDeviceDesc& desc);
	Result<void> ChooseAdapter(const GraphicsDeviceDesc& desc);
	Result<void> MakeDevice(const GraphicsDeviceDesc& desc);

	struct MessageCallback;
	std::unique_ptr<VulkanFunctions> m_Functions;
	std::unique_ptr<VulkanHandles> m_Handles;
	std::unique_ptr<MessageCallback> m_Messages;
	nvrhi::DeviceHandle m_Device;
	AdapterInfo m_Adapter;
	std::vector<AdapterInfo> m_Adapters;
	std::atomic<uint32_t> m_Errors = 0;
	bool m_ValidationActive = false;
};

} // namespace Engine
