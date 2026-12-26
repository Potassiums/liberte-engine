#pragma once
// What is seen on the canvas of the Interface page: the Screens as the game draws them, at the size at which one looks
// at them, and behind them what the game's camera sees. One picture as large as the canvas.
#include "Editor/Window/ViewportPicture.h"
#include "Engine/Interface/InterfaceLayout.h"

#include <imgui.h>
#include <nvrhi/nvrhi.h>

namespace Engine::Editor::Ui
{

class InterfacePictures
{
public:
	struct Sheet
	{
		EntityId Top;       // The Screen, or the Box it begins with.
		vec2 Room{0.0f};    // In its units.
		FlatPlace OnCanvas; // From them to pixels.
	};
	struct Wish
	{
		uvec2 Size{0};
		std::vector<Sheet> Sheets;
		std::vector<EntityId> Selected; // Shown even if they are not in the game.
		PaperGround Ground = PaperGround::Dark;
		ImU32 Around = 0;     // Beside the Screens.
		bool IsStill = false; // Nothing but interfaces changes just now.
	};
	// ImTextureID_Invalid: there is no graphics card, or it has no memory left.
	ImTextureID Prepare(Session& session, Wish wish);
	void Draw(Session& session, nvrhi::ICommandList* commands); // Nothing, if nobody asked for it since the last time.

private:
	void DrawGame(Session& session, nvrhi::ICommandList* commands, uvec2 size);
	void PutGame(nvrhi::ICommandList* commands, const Sheet& sheet) const;

	Wish m_Wish;
	bool m_IsWanted = false;
	uvec2 m_Size{0};
	nvrhi::TextureHandle m_Texture;
	nvrhi::FramebufferHandle m_Target;

	ViewportPicture m_Game;
	uvec2 m_GameSize{0};
	uint64_t m_SceneThen = 0, m_AssetsThen = 0; // When that was drawn,
	const World* m_WorldThen = nullptr;
	double m_DrawnAt = -1000; // and at what time.
};

} // namespace Engine::Editor::Ui
