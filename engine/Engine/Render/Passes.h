#pragma once
// Small helpers around NVRHI for the renderer.
#include "Engine/Core/Result.h"

#include <nvrhi/nvrhi.h>

#include <array>
#include <span>
#include <string>
#include <vector>

namespace Engine
{

struct ShaderCode
{
	const char* Entry;
	std::span<const unsigned char> Bytes;
};

nvrhi::ShaderHandle MakeShader(nvrhi::IDevice* device, nvrhi::ShaderType stage, const ShaderCode& code);

// A shader that computes, and what it is given. Which kinds of resources that are follows from the first set.
class ComputePass
{
public:
	Result<void> Create(nvrhi::IDevice* device, const ShaderCode& code);
	nvrhi::BindingSetHandle Bind(const nvrhi::BindingSetDesc& resources);
	void Run(nvrhi::ICommandList* commands, nvrhi::IBindingSet* resources, uint32_t groupsX, uint32_t groupsY = 1,
		uint32_t groupsZ = 1) const
	{
		Run(commands, resources, nullptr, 0, groupsX, groupsY, groupsZ);
	}
	template <class Push>
	void Run(nvrhi::ICommandList* commands, nvrhi::IBindingSet* resources, const Push& push, uint32_t groupsX,
		uint32_t groupsY = 1, uint32_t groupsZ = 1) const
	{
		Run(commands, resources, &push, sizeof(Push), groupsX, groupsY, groupsZ);
	}

private:
	void Run(nvrhi::ICommandList* commands, nvrhi::IBindingSet* resources, const void* push, size_t pushSize,
		uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ) const;

	nvrhi::IDevice* m_Device = nullptr;
	nvrhi::ShaderHandle m_Shader;
	nvrhi::BindingLayoutHandle m_Layout;
	nvrhi::ComputePipelineHandle m_Pipeline;
};

// Draws a triangle over a whole picture, or as many corners as its vertex shader makes something else of.
class ScreenPass
{
public:
	// `isMixed`: it goes over what is there already, by its opacity.
	Result<void> Create(
		nvrhi::IDevice* device, const ShaderCode& vertex, const ShaderCode& pixel, bool isMixed = false);
	nvrhi::BindingSetHandle Bind(const nvrhi::BindingSetDesc& resources);
	template <class Push>
	void Run(nvrhi::ICommandList* commands, nvrhi::IBindingSet* resources, nvrhi::IFramebuffer* target,
		const Push& push, uint32_t corners = 3)
	{
		Run(commands, resources, target, &push, sizeof(Push), corners);
	}

private:
	void Run(nvrhi::ICommandList* commands, nvrhi::IBindingSet* resources, nvrhi::IFramebuffer* target,
		const void* push, size_t pushSize, uint32_t corners);

	nvrhi::IDevice* m_Device = nullptr;
	nvrhi::ShaderHandle m_Vertex, m_Pixel;
	bool m_IsMixed = false;
	nvrhi::BindingLayoutHandle m_Layout;
	nvrhi::GraphicsPipelineHandle m_Pipeline;
	nvrhi::FramebufferInfo m_Target; // What the pipeline was made for.
};

// Resources for a pass that are nearly always the same ones as for the last picture.
class CachedBindings
{
public:
	template <class Pass>
	nvrhi::IBindingSet* Get(Pass& pass, const nvrhi::BindingSetDesc& resources)
	{
		return Get(resources, [&] { return pass.Bind(resources); });
	}
	nvrhi::IBindingSet* Get(
		nvrhi::IDevice* device, nvrhi::IBindingLayout* layout, const nvrhi::BindingSetDesc& resources)
	{
		return Get(resources, [&] { return device->createBindingSet(resources, layout); });
	}

private:
	template <class Make>
	nvrhi::IBindingSet* Get(const nvrhi::BindingSetDesc& resources, Make&& make)
	{
		// The set holds on to what it binds, so nothing new can lie at the address of something old.
		if (!m_Set || m_Resources != resources)
		{
			m_Set = make();
			m_Resources = resources;
		}
		return m_Set;
	}

	nvrhi::BindingSetDesc m_Resources;
	nvrhi::BindingSetHandle m_Set;
};

// How long the card needs for each pass. What it says is a few pictures old, because it is never waited for.
class PassTimer
{
public:
	struct Pass
	{
		const char* Name = "";
		float Milliseconds = 0;
	};

	void BeginPicture(nvrhi::IDevice* device);
	void Begin(nvrhi::ICommandList* commands, const char* name);
	void End(nvrhi::ICommandList* commands);
	const std::vector<Pass>& Passes() const { return m_Passes; }

private:
	struct Picture
	{
		std::vector<nvrhi::TimerQueryHandle> Queries;
		std::vector<const char*> Names; // Of as many queries as were used.
	};
	nvrhi::IDevice* m_Device = nullptr;
	std::array<Picture, 4> m_Pictures;
	size_t m_Current = 0;
	bool m_IsCounting = false;
	std::vector<Pass> m_Passes;
};

// How many groups of eight cover so many pixels.
constexpr uint32_t GroupsOf8(uint32_t pixels)
{
	return (pixels + 7) / 8;
}

// A buffer the program fills anew for each picture. It grows when it has to.
class GrowingBuffer
{
public:
	// `isComputed`: shaders write into it as well.
	GrowingBuffer(std::string name, uint32_t elementSize, bool isComputed = false)
		: m_Name(std::move(name)),
		  m_ElementSize(elementSize),
		  m_IsComputed(isComputed)
	{
	}
	// True when the buffer is another one than before, so that it has to be bound again.
	// `more`: how many shaders will write behind these.
	bool Write(nvrhi::IDevice* device, nvrhi::ICommandList* commands, const void* data, size_t count, size_t more = 0);
	bool Reserve(nvrhi::IDevice* device, size_t count); // The same without writing anything.
	nvrhi::IBuffer* Get() const { return m_Buffer; }

private:
	std::string m_Name;
	uint32_t m_ElementSize;
	bool m_IsComputed;
	size_t m_Capacity = 0;
	nvrhi::BufferHandle m_Buffer;
};

} // namespace Engine
