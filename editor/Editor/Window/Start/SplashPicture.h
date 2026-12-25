#pragma once
// What the splash screen shows: the artwork, with a wireframe that grows out of the eye as far as the editor has come,
// and with what it is doing just now. The processor works it out, because the graphics card takes longest to start.
#include "Editor/Window/Start/Lettering.h"

#include <filesystem>
#include <optional>
#include <string>

namespace Engine::Editor::Ui
{

inline constexpr uvec2 s_SplashSize{960, 540}; // Points. Everything on it is measured in them.

// Each of them as large as it is drawn. Those that are empty are left out.
struct SplashLayers
{
	Image Ground; // As large as the whole picture, and so are the two that follow.
	Image Wireframe;
	Image WireframeLight; // The same lines as they shine where they are just being drawn.
	Image EyeGlow;        // Added as light, at s_EyeGlowPlace.
};
inline constexpr vec4 s_EyeGlowPlace{494.4f, 96, 384, 288}; // Left, top, width, height.

uvec2 SplashPixels(float scale); // The size of the whole picture, with so many pixels for each point.
// The artwork, without which there is nothing to show, and the others, which take longer to read.
Result<SplashLayers> LoadSplashGround(const std::filesystem::path& folder, float scale);
Result<SplashLayers> LoadSplashLights(const std::filesystem::path& folder, float scale);

struct SplashMoment
{
	std::string Step;  // "Loading assets"
	std::string Count; // "1,786 of 3,870"
	float Share = 0;   // How far it has come, from 0 to 1.
	float Glow = 0;    // Of the eye, once everything is there.
	float Gone = 0;    // How much of the picture has fallen apart. At 1 there is nothing left.

	bool operator==(const SplashMoment&) const = default;
};

class SplashPicture
{
public:
	SplashPicture(SplashLayers layers, const std::string& version);

	// Those that were left out before.
	void Add(SplashLayers layers);
	// With round corners, and transparent where it is gone. Good until the next one.
	const Image& Draw(const SplashMoment& moment);

private:
	void FindLines();
	void DrawWhole(const SplashMoment& moment);
	void DrawLines(float share);
	void DrawGlow(float strength);
	std::string Shortened(std::string text, const Lettering& font, const Lettering::Look& look) const;

	Lettering m_Medium, m_Strong;
	SplashLayers m_Layers;
	float m_Scale = 1;                   // Pixels for each point.
	Image m_Picture, m_Broken;           // Before it falls apart, and then.
	std::optional<SplashMoment> m_Drawn; // In m_Picture.
	glm::uvec4 m_Lines{0};               // Where there are any: left, top, right, bottom.
};

} // namespace Engine::Editor::Ui
