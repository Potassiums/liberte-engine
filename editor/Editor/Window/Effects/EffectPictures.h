#pragma once
// The picture of an effect of particles on the page VFX: it plays over a floor, in a scene of its own. Drawn between
// two pictures of the window, for as long as it is seen.
#include "Editor/Window/Workspace.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Render/SceneRenderer.h"

#include <imgui.h>

namespace Engine::Editor::Ui
{

class EffectPictures
{
public:
	struct Look
	{
		float Yaw = 0.5f, Pitch = 0.25f, Away = 6; // Metres from what it looks at.
		float Height = 1;                          // Of that.
		bool HasFloor = true;
	};
	// While the interface is made. It is there one picture later.
	void Wish(AssetId effect, double seconds, const Look& look, uvec2 size);
	ImTextureID Now() const; // ImTextureID_Invalid: not yet.
	uint32_t Particles() const { return m_Particles; }

	void Draw(Workspace& workspace, nvrhi::ICommandList* commands);

private:
	bool Prepare(Workspace& workspace);

	bool m_IsWanted = false;
	bool m_IsImpossible = false; // There is no card, or not enough of it.
	AssetId m_Drawn;
	double m_Seconds = 0;
	Look m_Look;
	uvec2 m_Size{0}, m_SizeNow{0};
	uint32_t m_Particles = 0;

	std::unique_ptr<SceneRenderer> m_Renderer; // Of its own: another one would have to make its sky anew each time.
	std::shared_ptr<ViewBuffers> m_Buffers;
	nvrhi::TextureHandle m_Picture, m_Before; // What the interface may still show in this picture.
	nvrhi::FramebufferHandle m_Target;
	RenderScene m_Scene;
	ParticleSource m_Source;
	MeshRenderer m_Floor;
};

} // namespace Engine::Editor::Ui
