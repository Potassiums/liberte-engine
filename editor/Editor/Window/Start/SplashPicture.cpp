#include "Editor/Window/Start/SplashPicture.h"

#include "Embedded/InterMedium.h"
#include "Embedded/InterSemiBold.h"

#include <algorithm>
#include <cmath>
#include <future>

namespace Engine::Editor::Ui
{

namespace
{

// All in points.
constexpr vec2 s_Eye{685, 240};
constexpr float s_FirstRadius = 45, s_LastRadius = 390;
constexpr glm::u8vec3 s_Ink{0x0A, 0x17, 0x30}, s_Accent{0x4F, 0xE3, 0xF7}, s_Fog{224, 232, 237};
constexpr float s_CornerRadius = 8, s_SquarePoints = 10;
constexpr float s_TextLeft = 37, s_TextWidth = 181; // From there on it would stand on hair.

// 0 below `from`, 1 above `to`.
float Rise(float from, float to, float x)
{
	return std::clamp((x - from) / (to - from), 0.0f, 1.0f);
}

uint8_t Mixed(uint8_t below, uint8_t above, float share)
{
	return static_cast<uint8_t>(float(below) + (float(above) - float(below)) * share + 0.5f);
}

void Cover(uint8_t* pixel, glm::u8vec3 color, float share)
{
	for (int c = 0; c < 3; c++)
		pixel[c] = Mixed(pixel[c], color[c], share);
}

// Behind the text, so that it can be read on whatever the artwork has there.
void DrawFog(Image& image, float scale)
{
	const vec2 middle = vec2(88, 472) * scale, radius = vec2(215, 105) * scale;
	const auto low = static_cast<uint32_t>(std::max(0.0f, middle.y - radius.y));
	const uint32_t right = std::min(image.Width, static_cast<uint32_t>(middle.x + radius.x) + 1);
	for (uint32_t y = low; y < image.Height; y++)
		for (uint32_t x = 0; x < right; x++)
		{
			const float far = glm::length((vec2(x, y) + 0.5f - middle) / radius);
			if (far < 1)
				Cover(image.At(x, y), s_Fog,
					far < 0.45f ? 0.78f + (0.5f - 0.78f) * far / 0.45f : 0.5f * (1 - far) / 0.55f);
		}
}

void RoundCorners(Image& image, float radius)
{
	const auto reach = static_cast<uint32_t>(std::ceil(radius));
	for (uint32_t y = 0; y < reach; y++)
		for (uint32_t x = 0; x < reach; x++)
		{
			const float far = glm::length(vec2(radius) - (vec2(x, y) + 0.5f));
			const auto cover = static_cast<uint8_t>(std::clamp(radius - far + 0.5f, 0.0f, 1.0f) * 255 + 0.5f);
			const uint32_t right = image.Width - 1 - x, below = image.Height - 1 - y;
			for (const uvec2 at : {uvec2(x, y), uvec2(right, y), uvec2(x, below), uvec2(right, below)})
				image.At(at.x, at.y)[3] = cover;
		}
}

// Always the same number for the same square, from 0 to 1.
float LotOf(uvec2 square)
{
	uint32_t mixed = square.x * 0x9E3779B1u ^ square.y * 0x85EBCA77u;
	mixed = (mixed ^ mixed >> 15) * 0x2C1B3C6Du;
	mixed = (mixed ^ mixed >> 12) * 0x297A2D39u;
	return float((mixed ^ mixed >> 15) >> 8) / float(0xFFFFFF);
}

// In small squares, which shine up, shrink and are gone. That runs through the picture from the right to the left, some
// of them a little before their neighbours.
void BreakUp(Image& image, float gone, float scale)
{
	constexpr float ragged = 0.3f, shrinking = 0.14f; // Shares of the time it takes.
	const float side = s_SquarePoints * scale;
	const uvec2 count = uvec2(ceil(vec2(image.Width, image.Height) / side));
	for (uint32_t row = 0; row < count.y; row++)
		for (uint32_t column = 0; column < count.x; column++)
		{
			const float across = 1 - (float(column) + 0.5f) / float(count.x);
			const float begin = across * (1 - ragged - shrinking) + LotOf({column, row}) * ragged;
			const float age = std::clamp((gone - begin) / shrinking, 0.0f, 1.0f);
			if (age <= 0)
				continue;
			const vec2 low = vec2(column, row) * side, middle = low + side / 2;
			const float left = side / 2 * (1 - age);
			const uvec2 from(low + 0.5f), to = min(uvec2(low + side + 0.5f), uvec2(image.Width, image.Height));
			for (uint32_t y = from.y; y < to.y; y++)
				for (uint32_t x = from.x; x < to.x; x++)
				{
					uint8_t* const pixel = image.At(x, y);
					const vec2 far = abs(vec2(x, y) + 0.5f - middle);
					if (age >= 1 || std::max(far.x, far.y) > left)
						pixel[3] = 0;
					else
						Cover(pixel, s_Accent, std::min(age * 1.5f, 0.85f));
				}
		}
}

Result<Image> LoadLayer(const std::filesystem::path& path, uvec2 size)
{
	const Result<Image> image = LoadPicture(path);
	if (!image)
		return image.GetError();
	return Scaled(*image, size.x, size.y);
}

} // namespace

uvec2 SplashPixels(float scale)
{
	return uvec2(vec2(s_SplashSize) * scale + 0.5f);
}

Result<SplashLayers> LoadSplashGround(const std::filesystem::path& folder, float scale)
{
	Result<Image> ground = LoadLayer(folder / "Splash.jpg", SplashPixels(scale));
	if (!ground)
		return ground.GetError();
	return SplashLayers{.Ground = ground.Take(), .Wireframe = {}, .WireframeLight = {}, .EyeGlow = {}};
}

Result<SplashLayers> LoadSplashLights(const std::filesystem::path& folder, float scale)
{
	const auto load = [&](const char* name, uvec2 size)
	{ return std::async(std::launch::async, [=] { return LoadLayer(folder / name, size); }); };
	std::future<Result<Image>> lines = load("Wireframe.png", SplashPixels(scale)),
							   light = load("WireframeLight.png", SplashPixels(scale));
	Result<Image> glow =
		LoadLayer(folder / "EyeGlow.png", uvec2(vec2(s_EyeGlowPlace.z, s_EyeGlowPlace.w) * scale + 0.5f));
	Result<Image> wireframe = lines.get(), wireframeLight = light.get();
	for (const Result<Image>* layer : {&wireframe, &wireframeLight, &glow})
		if (!*layer)
			return layer->GetError();
	return SplashLayers{
		.Ground = {}, .Wireframe = wireframe.Take(), .WireframeLight = wireframeLight.Take(), .EyeGlow = glow.Take()};
}

SplashPicture::SplashPicture(SplashLayers layers, const std::string& version)
	: m_Medium(Embedded::s_InterMedium),
	  m_Strong(Embedded::s_InterSemiBold),
	  m_Layers(std::move(layers))
{
	Image& ground = m_Layers.Ground;
	m_Scale = float(ground.Width) / float(s_SplashSize.x);
	// What never changes is drawn once.
	DrawFog(ground, m_Scale);
	const Lettering::Look look{.Size = 13 * m_Scale, .Color = s_Ink};
	const float width = m_Medium.WidthOf(version, look);
	m_Medium.Write(
		ground, {98 * m_Scale - width / 2, m_Medium.BaseOf(189 * m_Scale, 18 * m_Scale, look)}, version, look);
	FindLines();
}

void SplashPicture::Add(SplashLayers layers)
{
	m_Layers.Wireframe = std::move(layers.Wireframe);
	m_Layers.WireframeLight = std::move(layers.WireframeLight);
	m_Layers.EyeGlow = std::move(layers.EyeGlow);
	m_Drawn.reset();
	FindLines();
}

void SplashPicture::FindLines()
{
	const Image &ground = m_Layers.Ground, &lines = m_Layers.Wireframe, &light = m_Layers.WireframeLight;
	const auto fits = [&](const Image& image) { return image.Width == ground.Width && image.Height == ground.Height; };
	m_Lines = glm::uvec4(0);
	if (!fits(lines) || !fits(light))
		return;
	uvec2 low(~0u), high(0);
	for (uint32_t y = 0; y < ground.Height; y++)
		for (uint32_t x = 0; x < ground.Width; x++)
			if (lines.At(x, y)[3] > 0 || light.At(x, y)[3] > 0)
			{
				low = min(low, uvec2(x, y));
				high = max(high, uvec2(x, y) + 1u);
			}
	if (high.x > 0)
		m_Lines = glm::uvec4(low, high);
}

void SplashPicture::DrawLines(float share)
{
	const bool isWhole = share >= 1;
	const float radius = (s_FirstRadius + (s_LastRadius - s_FirstRadius) * share) * m_Scale;
	const float softEdge = 22 * m_Scale, lightFrom = std::max(0.0f, radius - 75 * m_Scale),
				lightTo = radius - 18 * m_Scale;
	const vec2 eye = s_Eye * m_Scale;
	for (uint32_t y = m_Lines.y; y < m_Lines.w; y++)
	{
		const uint8_t* line = m_Layers.Wireframe.At(m_Lines.x, y);
		const uint8_t* light = m_Layers.WireframeLight.At(m_Lines.x, y);
		uint8_t* pixel = m_Picture.At(m_Lines.x, y);
		const float down = float(y) + 0.5f - eye.y;
		for (uint32_t x = m_Lines.x; x < m_Lines.z; x++, line += 4, light += 4, pixel += 4)
		{
			if (line[3] == 0 && light[3] == 0)
				continue;
			float drawn = 1, shining = 0;
			if (!isWhole)
			{
				const float across = float(x) + 0.5f - eye.x, far = std::sqrt(across * across + down * down);
				if (far >= radius)
					continue;
				const float edge = 1 - Rise(radius - softEdge, radius, far);
				drawn = edge;
				shining = std::min(Rise(lightFrom, lightTo, far), 1 - Rise(lightTo, radius, far));
			}
			Cover(pixel, {line[0], line[1], line[2]}, drawn * float(line[3]) / 255);
			Cover(pixel, {light[0], light[1], light[2]}, shining * float(light[3]) / 255);
		}
	}
}

void SplashPicture::DrawGlow(float strength)
{
	const Image& glow = m_Layers.EyeGlow;
	const uvec2 at(vec2(s_EyeGlowPlace) * m_Scale + 0.5f);
	for (uint32_t y = 0; y < glow.Height && at.y + y < m_Picture.Height; y++)
		for (uint32_t x = 0; x < glow.Width && at.x + x < m_Picture.Width; x++)
		{
			const uint8_t* light = glow.At(x, y);
			uint8_t* pixel = m_Picture.At(at.x + x, at.y + y);
			for (int c = 0; c < 3; c++)
				pixel[c] =
					static_cast<uint8_t>(255 - float(255 - pixel[c]) * (1 - strength * float(light[c]) / 255) + 0.5f);
		}
}

std::string SplashPicture::Shortened(std::string text, const Lettering& font, const Lettering::Look& look) const
{
	const float most = s_TextWidth * m_Scale;
	if (font.WidthOf(text, look) <= most)
		return text;
	constexpr std::string_view Dots = "\u2026";
	do
	{
		// A letter may be several bytes.
		while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80)
			text.pop_back();
		if (!text.empty())
			text.pop_back();
	} while (!text.empty() && font.WidthOf(text + std::string(Dots), look) > most);
	return text + std::string(Dots);
}

const Image& SplashPicture::Draw(const SplashMoment& moment)
{
	SplashMoment whole = moment;
	whole.Gone = 0;
	if (m_Drawn != whole)
		DrawWhole(whole);
	m_Drawn = std::move(whole);
	if (moment.Gone <= 0)
		return m_Picture;
	m_Broken = m_Picture;
	BreakUp(m_Broken, moment.Gone, m_Scale);
	return m_Broken;
}

void SplashPicture::DrawWhole(const SplashMoment& moment)
{
	m_Picture = m_Layers.Ground;
	const float share = std::clamp(moment.Share, 0.0f, 1.0f);
	if (m_Lines.z > 0)
		DrawLines(share);
	if (moment.Glow > 0)
		DrawGlow(std::min(moment.Glow, 1.0f));

	const Lettering::Look step{.Size = 20 * m_Scale, .Color = s_Ink},
		count{.Size = 17 * m_Scale, .Color = s_Ink, .HasEqualFigures = true};
	const float left = s_TextLeft * m_Scale;
	m_Strong.Write(m_Picture, {left, m_Strong.BaseOf(456 * m_Scale, 26 * m_Scale, step)},
		Shortened(moment.Step, m_Strong, step), step);
	m_Medium.Write(m_Picture, {left, m_Medium.BaseOf(484 * m_Scale, 22 * m_Scale, count)},
		Shortened(moment.Count, m_Medium, count), count);

	const auto top = static_cast<uint32_t>(std::lround(float(m_Picture.Height) - 4 * m_Scale));
	const float done = float(m_Picture.Width) * share;
	for (uint32_t y = top; y < m_Picture.Height; y++)
		for (uint32_t x = 0; x < m_Picture.Width; x++)
		{
			uint8_t* pixel = m_Picture.At(x, y);
			Cover(pixel, s_Ink, 0.55f);
			Cover(pixel, s_Accent, std::clamp(done - float(x), 0.0f, 1.0f));
		}
	RoundCorners(m_Picture, s_CornerRadius * m_Scale);
}

} // namespace Engine::Editor::Ui
