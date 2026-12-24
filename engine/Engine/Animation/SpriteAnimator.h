#pragma once
// Plays the clips of a sprite's texture while a game is played, by changing which Frame its SpriteRenderer shows.
#include "Engine/Reflect/Type.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace Engine
{

class AssetDatabase;
class ComponentRegistry;
class World;
struct Texture;

struct SpriteAnimator
{
	std::string Playing;
	float Speed = 1;
	float Start = 0;

	// --- while a game is played; not saved ---
	std::string Began;     // The clip that Seconds is about. Another one than Playing: that begins with the next step.
	float Seconds = 0;     // How far into it.
	bool HasBegun = false; // Any clip.
	bool HasEnded = false; // One that doesn't loop and has no Next.

	void Play(std::string_view clip) // From its beginning, also when it is the one that is being played already.
	{
		Playing = clip;
		Began.clear();
	}
};
void Describe(StructBuilder<SpriteAnimator>& type);

void AddSpriteAnimator(ComponentRegistry& components);

class SpritePlayer
{
public:
	explicit SpritePlayer(AssetDatabase& assets)
		: m_Assets(assets)
	{
	}
	// All animators of a world, and the moving tiles.
	void Advance(World& world, float seconds);

private:
	const Texture* GetTexture(AssetId id); // Null: it cannot be read.

	AssetDatabase& m_Assets;
	uint64_t m_Revision = 0;
	std::unordered_map<AssetId, std::shared_ptr<const Texture>> m_Textures;
	std::unordered_set<std::string> m_Said;
};

} // namespace Engine
