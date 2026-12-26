#pragma once
// The picture of the scene in the viewport: a texture as large as the panel, drawn anew before every picture of the
// interface that shows it.
#include "Editor/Session.h"

#include <imgui.h>

namespace Engine::Editor::Ui
{

struct ToolPreview;

class ViewportPicture
{
public:
	// Makes room for a picture of this many pixels. ImTextureID_Invalid: there is no graphics card, or it has no memory
	// left; Problem says what.
	ImTextureID Prepare(Session& session, uvec2 size);
	const std::string& Problem() const { return m_Problem; }
	nvrhi::ITexture* Texture() const { return m_Texture; } // Null: there is none yet.
	// How it is to be drawn; the panel sets it after Prepare.
	RenderView View;
	std::optional<vec2> Interface; // For a picture of this size that of the game lies over it, as large as it is now.
	// Sources that are shown so many seconds after their beginning, and not as they stand still while a scene is made.
	std::vector<std::pair<Entity, double>> Particles;

	// Nothing, if nobody asked for it since the last time. `preview`: what a tool shows in it, null for none.
	void Draw(Session& session, nvrhi::ICommandList* commands, const ToolPreview* preview);

	struct Cost
	{
		float Processor = 0; // Milliseconds.
		float Card = 0;
		RenderStatistics Statistics;
	};
	const Cost& LastCost() const { return m_Cost; }

private:
	nvrhi::TextureHandle m_Texture;
	nvrhi::FramebufferHandle m_Target;
	std::shared_ptr<ViewBuffers> m_Buffers;
	RenderScene m_Scene; // Used again for its memory only.
	uvec2 m_Size{0};
	bool m_IsWanted = false;
	std::string m_Problem;
	Cost m_Cost;
};

} // namespace Engine::Editor::Ui
