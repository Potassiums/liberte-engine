#include "Editor/Window/GameInterface/InterfacePictures.h"

#include "Editor/GameInterface/BoxTools.h"
#include "Editor/Window/InterfaceRenderer.h"
#include "Editor/Window/OwnPicture.h"
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Interface/TextLines.h"

#include <algorithm>
#include <cmath>

namespace Engine::Editor::Ui
{

namespace
{

// The scene is not drawn larger than that. Whoever looks at a few letters from close by needs no scene behind them.
constexpr float s_MostPixels = 2560 * 1600;

uvec2 PixelsOf(const InterfacePictures::Sheet& sheet)
{
	return uvec2(glm::round(vec2(sheet.OnCanvas.X.x, sheet.OnCanvas.Y.y) * sheet.Room));
}

bool HasRoomForGame(uvec2 size)
{
	return std::min(size.x, size.y) >= 16 && float(size.x) * float(size.y) <= s_MostPixels;
}

} // namespace

ImTextureID InterfacePictures::Prepare(Session& session, Wish wish)
{
	if (!session.Renderer()) // The viewport says why.
		return ImTextureID_Invalid;
	if (!m_Texture || m_Size != wish.Size)
	{
		if (!MakePicture((*session.Card())->Nvrhi(), wish.Size, m_Texture, m_Target))
			return ImTextureID_Invalid;
		m_Size = wish.Size;
	}
	m_Wish = std::move(wish);
	m_IsWanted = true;
	return IdOf(m_Texture);
}

void InterfacePictures::DrawGame(Session& session, nvrhi::ICommandList* commands, uvec2 size)
{
	const World& world = session.Shown();
	const uint64_t scene = session.GetHistory().State(), assets = session.Assets().Revision();
	const double now = ImGui::GetTime();
	const bool isNews = m_WorldThen != &world || m_AssetsThen != assets || m_GameSize != size ||
						(session.Game() && !session.IsPaused()) || (!m_Wish.IsStill && m_SceneThen != scene) ||
						now - m_DrawnAt > 1; // It may be another time of day by now.
	if (!isNews)
		return;
	m_WorldThen = &world;
	m_AssetsThen = assets;
	m_SceneThen = scene;
	m_GameSize = size;
	m_DrawnAt = now;
	if (m_Game.Prepare(session, size) == ImTextureID_Invalid)
		return;
	m_Game.View = {.Eye = AlignToPixels(CameraOf(world, FindCamera(world), session.Animations()), size)};
	m_Game.Draw(session, commands, nullptr);
}

void InterfacePictures::PutGame(nvrhi::ICommandList* commands, const Sheet& sheet) const
{
	const ivec2 at(glm::round(sheet.OnCanvas.At)), low = glm::max(at, ivec2(0)),
												   high = glm::min(at + ivec2(m_GameSize), ivec2(m_Size));
	if (low.x >= high.x || low.y >= high.y)
		return;
	const auto slice = [&](ivec2 corner)
	{
		return nvrhi::TextureSlice()
			.setOrigin(uint32_t(corner.x), uint32_t(corner.y))
			.setSize(uint32_t(high.x - low.x), uint32_t(high.y - low.y), 1);
	};
	commands->copyTexture(m_Texture, slice(low), m_Game.Texture(), slice(low - at));
}

void InterfacePictures::Draw(Session& session, nvrhi::ICommandList* commands)
{
	if (!std::exchange(m_IsWanted, false))
		return;
	const World& world = session.Shown();
	const std::vector<Entity> tops =
		InterfaceTops(world); // Something may have been deleted since they were wished for.
	std::erase_if(m_Wish.Sheets,
		[&](const Sheet& sheet) { return std::ranges::find(tops, world.Find(sheet.Top)) == tops.end(); });

	const ImVec4 around = ImGui::ColorConvertU32ToFloat4(m_Wish.Around);
	commands->clearTextureFloat(m_Texture, nvrhi::AllSubresources, nvrhi::Color(around.x, around.y, around.z, 1));
	// Clearing and copying are the same state for NVRHI, which then lets the card do both at once. In between it is
	// something else, so the copies wait.
	commands->setTextureState(m_Texture, nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
	commands->commitBarriers();

	const auto isSeen = [&](const Sheet& sheet)
	{
		const vec2 low = sheet.OnCanvas.At, high = sheet.OnCanvas(sheet.Room);
		return high.x > 0 && high.y > 0 && low.x < float(m_Size.x) && low.y < float(m_Size.y);
	};
	// The scene is drawn once, for the first that can be seen and all that are as large.
	std::vector<const Sheet*> plain;
	uvec2 game(0);
	for (const Sheet& sheet : m_Wish.Sheets)
	{
		if (!isSeen(sheet))
			continue;
		const uvec2 size = PixelsOf(sheet);
		if (m_Wish.Ground == PaperGround::Game && FindCamera(world) != Entity::None && HasRoomForGame(size))
		{
			if (game.x == 0)
				DrawGame(session, commands, game = size);
			if (size == game && m_Game.Texture())
			{
				PutGame(commands, sheet);
				continue;
			}
		}
		plain.push_back(&sheet);
	}

	static const Box s_Whole;
	const Picture ground{
		.Color = vec4(m_Wish.Ground == PaperGround::Light ? vec3(0.62f) : vec3(0.027f, 0.030f, 0.034f), 1)};
	std::vector<InterfaceLayout> layouts;
	layouts.push_back({.Pixels = vec2(m_Size), .CutHigh = vec2(m_Size)});
	for (const Sheet* sheet : plain)
		layouts.front().Boxes.push_back(
			{.Size = sheet->Room, .Place = sheet->OnCanvas, .Component = &s_Whole, .Fill = &ground});
	std::vector<Entity> selected;
	for (const EntityId id : m_Wish.Selected)
		if (const Entity entity = world.Find(id); entity != Entity::None)
			selected.push_back(entity);
	for (const Sheet& sheet : m_Wish.Sheets)
	{
		if (!isSeen(sheet))
			continue;
		layouts.push_back(LayOut(world, session.Assets().Kept<TextBook>(), sheet.Room,
			{.Only = world.Find(sheet.Top), .Paper = sheet.OnCanvas}));
		if (!session.Game())
			ShowForWork(layouts.back(), world, session.Hidden(), selected);
	}
	(*session.Renderer())->DrawInterfaces(commands, m_Target, layouts);
}

} // namespace Engine::Editor::Ui
