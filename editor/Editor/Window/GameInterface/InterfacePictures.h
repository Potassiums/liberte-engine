#pragma once
// What is seen on the paper of the Interface page: the Canvases as the game draws them, at the size at which one looks
// at them, and behind those for which it is wanted what the game's camera sees. One picture as large as the paper.
#include "Editor/Window/ViewportPicture.h"
#include "Engine/Interface/InterfaceLayout.h"

#include <imgui.h>
#include <nvrhi/nvrhi.h>

#include <memory>
#include <span>
#include <vector>

namespace Engine::Editor::Ui
{

class InterfacePictures
{
public:
	struct Sheet
	{
		EntityId Top;           // The Canvas, or the Box it begins with.
		vec2 Room{0.0f};        // In its units.
		FlatPlace OnPaper;      // From them to pixels.
		bool ShowsGame = false; // Behind it one sees what the game's camera does. Else it is dark there.
	};
	struct Wish
	{
		uvec2 Size{0};
		std::vector<Sheet> Sheets;
		std::vector<EntityId> Selected; // Shown even if they are not in the game.
		ImU32 Around = 0;               // Beside the Canvases.
		bool IsStill = false;           // Nothing but interfaces changes just now.
	};
	// ImTextureID_Invalid: there is no graphics card, or it has no memory left.
	ImTextureID Prepare(Session& session, Wish wish);
	void Draw(Session& session, nvrhi::ICommandList* commands); // Nothing, if nobody asked for it since the last time.

private:
	struct Game // What the camera sees, at one size.
	{
		ViewportPicture Picture;
		uvec2 Size{0};
		uint64_t Scene = 0, Assets = 0; // When it was drawn,
		const World* Shown = nullptr;
		double At = -1000; // and at what time.
	};
	void PrepareGames(Session& session, nvrhi::ICommandList* commands, std::span<const uvec2> sizes);
	void DrawGame(Session& session, nvrhi::ICommandList* commands, Game& game, uvec2 size) const;
	void PutGame(nvrhi::ICommandList* commands, const Game& game, const Sheet& sheet) const;

	Wish m_Wish;
	bool m_IsWanted = false;
	uvec2 m_Size{0};
	nvrhi::TextureHandle m_Texture;
	nvrhi::FramebufferHandle m_Target;

	std::vector<std::unique_ptr<Game>> m_Games;
};

} // namespace Engine::Editor::Ui
