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
// Canvases of so many different sizes have it behind them at once. Each of them is another picture of the scene.
constexpr size_t s_MostGames = 3;

uvec2 PixelsOf(const InterfacePictures::Sheet& sheet)
{
	return uvec2(glm::round(vec2(sheet.OnPaper.X.x, sheet.OnPaper.Y.y) * sheet.Room));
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

void InterfacePictures::DrawGame(Session& session, nvrhi::ICommandList* commands, Game& game, uvec2 size) const
{
	const World& world = session.Shown();
	const uint64_t scene = session.GetHistory().State(), assets = session.Assets().Revision();
	const double now = ImGui::GetTime();
	const bool isNews = game.Shown != &world || game.Assets != assets || game.Size != size ||
						(session.Game() && !session.IsPaused()) || (!m_Wish.IsStill && game.Scene != scene) ||
						now - game.At > 1; // It may be another time of day by now.
	if (!isNews)
		return;
	game.Shown = &world;
	game.Assets = assets;
	game.Scene = scene;
	game.Size = size;
	game.At = now;
	if (game.Picture.Prepare(session, size) == ImTextureID_Invalid)
		return;
	game.Picture.View = {.Eye = AlignToPixels(CameraOf(world, FindCamera(world), session.Animations()), size)};
	game.Picture.Draw(session, commands, nullptr);
}

// One picture for each of the sizes. Those that are there already are used again.
void InterfacePictures::PrepareGames(Session& session, nvrhi::ICommandList* commands, std::span<const uvec2> sizes)
{
	for (size_t i = 0; i < sizes.size(); i++) // Those before i are done.
	{
		auto game = std::ranges::find(m_Games.begin() + std::ptrdiff_t(i), m_Games.end(), sizes[i],
			[](const std::unique_ptr<Game>& one) { return one->Size; });
		if (game == m_Games.end()) // One whose size nobody wants any more, or a new one.
		{
			game = std::ranges::find_if(m_Games.begin() + std::ptrdiff_t(i), m_Games.end(),
				[&](const std::unique_ptr<Game>& one) { return std::ranges::find(sizes, one->Size) == sizes.end(); });
			if (game == m_Games.end())
				game = m_Games.insert(m_Games.end(), std::make_unique<Game>());
		}
		std::iter_swap(m_Games.begin() + std::ptrdiff_t(i), game);
		DrawGame(session, commands, *m_Games[i], sizes[i]);
	}
	// The others only take memory. With none in sight, they are soon wanted again, unless nobody asks for the game.
	if (!sizes.empty() || std::ranges::none_of(m_Wish.Sheets, &Sheet::ShowsGame))
		m_Games.resize(sizes.size());
}

void InterfacePictures::PutGame(nvrhi::ICommandList* commands, const Game& game, const Sheet& sheet) const
{
	const ivec2 at(glm::round(sheet.OnPaper.At)), low = glm::max(at, ivec2(0)),
												  high = glm::min(at + ivec2(game.Size), ivec2(m_Size));
	if (low.x >= high.x || low.y >= high.y)
		return;
	const auto slice = [&](ivec2 corner)
	{
		return nvrhi::TextureSlice()
			.setOrigin(uint32_t(corner.x), uint32_t(corner.y))
			.setSize(uint32_t(high.x - low.x), uint32_t(high.y - low.y), 1);
	};
	commands->copyTexture(m_Texture, slice(low), game.Picture.Texture(), slice(low - at));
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
		const vec2 low = sheet.OnPaper.At, high = sheet.OnPaper(sheet.Room);
		return high.x > 0 && high.y > 0 && low.x < float(m_Size.x) && low.y < float(m_Size.y);
	};
	std::vector<const Sheet*> plain, overGame;
	std::vector<uvec2> sizes;
	const bool hasCamera = FindCamera(world) != Entity::None;
	for (const Sheet& sheet : m_Wish.Sheets)
	{
		if (!isSeen(sheet))
			continue;
		const uvec2 size = PixelsOf(sheet);
		// It is copied before anything is drawn, so what lies on another one would be seen through its ground.
		const auto isBelow = [&](const Sheet& other)
		{
			return glm::all(glm::lessThan(other.OnPaper.At, sheet.OnPaper(sheet.Room))) &&
				   glm::all(glm::lessThan(sheet.OnPaper.At, other.OnPaper(other.Room)));
		};
		const bool isOnAnother =
			std::ranges::any_of(std::span(static_cast<const Sheet*>(m_Wish.Sheets.data()), &sheet), isBelow);
		const bool isKnown = std::ranges::find(sizes, size) != sizes.end();
		if (!sheet.ShowsGame || !hasCamera || isOnAnother || !HasRoomForGame(size) ||
			(!isKnown && sizes.size() == s_MostGames))
		{
			plain.push_back(&sheet);
			continue;
		}
		if (!isKnown)
			sizes.push_back(size);
		overGame.push_back(&sheet);
	}
	PrepareGames(session, commands, sizes);
	for (const Sheet* sheet : overGame)
		if (const Game& game = *m_Games[size_t(std::ranges::find(sizes, PixelsOf(*sheet)) - sizes.begin())];
			game.Picture.Texture())
			PutGame(commands, game, *sheet);
		else
			plain.push_back(sheet);

	static const Box s_Whole;
	static const Picture s_Ground{.Color = vec4(0.027f, 0.030f, 0.034f, 1)};
	std::vector<InterfaceLayout> layouts;
	std::vector<Entity> selected;
	for (const EntityId id : m_Wish.Selected)
		if (const Entity entity = world.Find(id); entity != Entity::None)
			selected.push_back(entity);
	for (const Sheet& sheet : m_Wish.Sheets)
	{
		if (!isSeen(sheet))
			continue;
		if (std::ranges::find(plain, &sheet) != plain.end()) // Each on its own: they may overlap.
		{
			layouts.push_back({.Pixels = vec2(m_Size), .CutHigh = vec2(m_Size)});
			layouts.back().Boxes.push_back(
				{.Size = sheet.Room, .Place = sheet.OnPaper, .Component = &s_Whole, .Fill = &s_Ground});
		}
		layouts.push_back(LayOut(world, session.Assets().Kept<TextBook>(), sheet.Room,
			{.Only = world.Find(sheet.Top), .Paper = sheet.OnPaper}));
		if (!session.Game())
			ShowForWork(layouts.back(), world, session.Hidden(), selected);
	}
	(*session.Renderer())->DrawInterfaces(commands, m_Target, layouts);
}

} // namespace Engine::Editor::Ui
