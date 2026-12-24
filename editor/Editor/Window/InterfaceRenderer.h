#pragma once
// Draws what Dear ImGui has put together, and keeps the textures it asks for on the graphics card.
#include "Engine/Core/Result.h"

#include <imgui.h>
#include <nvrhi/nvrhi.h>

#include <memory>
#include <unordered_map>

namespace Engine::Editor::Ui
{

// How a texture is called in ImGui::Image. It has to live until the picture was drawn.
ImTextureID IdOf(nvrhi::ITexture* texture, bool isSmooth = true);

class InterfaceRenderer
{
public:
	static Result<std::unique_ptr<InterfaceRenderer>> Create(nvrhi::IDevice* device);

	// Over what is in the target already. Its numbers have to be the screen's, not those of light (no SRGB format):
	// see-through greys are meant that way.
	void Draw(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, const ImDrawData& data);

private:
	explicit InterfaceRenderer(nvrhi::IDevice* device)
		: m_Device(device)
	{
	}
	Result<void> Make();
	void UpdateTextures(nvrhi::ICommandList* commands, const ImDrawData& data);
	void WriteBuffers(nvrhi::ICommandList* commands, const ImDrawData& data);
	nvrhi::IBindingSet* BindingOf(ImTextureID id);

	struct Binding
	{
		nvrhi::BindingSetHandle Set; // Holds the texture.
		uint64_t LastUse = 0;
	};

	nvrhi::IDevice* m_Device;
	nvrhi::ShaderHandle m_VertexShader, m_PixelShader;
	nvrhi::InputLayoutHandle m_Input;
	nvrhi::BindingLayoutHandle m_Layout;
	nvrhi::SamplerHandle m_Smooth, m_Sharp;
	nvrhi::GraphicsPipelineHandle m_Pipeline;
	nvrhi::FramebufferInfo m_Target; // What the pipeline was made for.
	nvrhi::BufferHandle m_Corners, m_Indices;
	std::unordered_map<int, nvrhi::TextureHandle> m_Textures; // Those of Dear ImGui, by its numbers.
	std::unordered_map<ImTextureID, Binding> m_Bindings;
	uint64_t m_Pictures = 0;
};

} // namespace Engine::Editor::Ui
