#pragma once
// A triangle in space whose corners' normals point apart, so that a light from one side shades it from bright to dark.
#include "Engine/Core/Result.h"

#include <nvrhi/nvrhi.h>

namespace Tests
{

class LitTriangle
{
public:
	Engine::Result<void> Create(nvrhi::IDevice* device, const nvrhi::FramebufferInfo& target);
	// Clears the target first.
	void Draw(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target) const;

private:
	nvrhi::BufferHandle m_Vertices, m_Constants;
	nvrhi::BindingLayoutHandle m_Layout;
	nvrhi::BindingSetHandle m_Bindings;
	nvrhi::GraphicsPipelineHandle m_Pipeline;
	nvrhi::InputLayoutHandle m_Input;
};

} // namespace Tests
