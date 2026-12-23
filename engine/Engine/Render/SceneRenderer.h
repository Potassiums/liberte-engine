#pragma once
// Draws a scene: with shadows, light from the sky, ambient occlusion, glow, exposure and smooth edges. docs/RENDERER.md
// says in which steps.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Render/GraphicsDevice.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/RenderScene.h"

namespace Engine
{

enum class RenderShow : uint8_t
{
	Picture,
	Occlusion, // Only how much of the sky each place sees.
	Normals,   // Only which way surfaces face: red to the right, green up, blue toward +Z.
};
void Describe(EnumBuilder<RenderShow>& type);

struct RenderView
{
	RenderCamera Eye;
	// Since the last picture, by which AutoExposure adapts. Infinite: at once.
	float Seconds = std::numeric_limits<float>::infinity();
	RenderShow Show = RenderShow::Picture;
	bool Dither = true; // Noise too weak to see that hides the steps between a screen's shades.
};

struct RenderStatistics
{
	uint32_t Parts = 0;     // Of meshes, in the picture.
	uint32_t DrawCalls = 0; // For everything, shadows as well.
	uint64_t Triangles = 0;
	uint32_t Skinned = 0; // Meshes that were moved with the joints of a character.
	uint32_t Lamps = 0;
	uint32_t LampShadowMaps = 0;
	uint32_t LampsWithoutTheirShadow = 0; // There were too many: they shine through walls.
	std::vector<PassTimer::Pass> Passes;  // On the card, a few pictures ago.
};

// What has to be kept from one picture of a view to the next. One for each viewport.
class ViewBuffers;

class SceneRenderer
{
public:
	static Result<std::unique_ptr<SceneRenderer>> Create(GraphicsDevice& device, AssetDatabase& assets);
	~SceneRenderer();
	SceneRenderer(const SceneRenderer&) = delete;
	SceneRenderer& operator=(const SceneRenderer&) = delete;

	std::shared_ptr<ViewBuffers> MakeBuffers() const;
	// Over the whole of the target, which has one picture and may be of any size.
	void Render(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, const RenderScene& scene,
		const RenderView& view, ViewBuffers& buffers);
	const RenderStatistics& Statistics() const { return m_Statistics; } // Of the last picture.

	// A single picture, for a file. Waits for the card.
	Result<Image> Picture(
		const RenderScene& scene, const RenderCamera& eye, uvec2 size, RenderShow show = RenderShow::Picture);

	// The box around all that is drawn. Loads the meshes.
	Bounds BoundsOf(const RenderScene& scene);
	// For GatherScene.
	AnimationPlayer& Animations() { return m_Animations; }

private:
	SceneRenderer(GraphicsDevice& device, AssetDatabase& assets);

	struct Parts;
	GraphicsDevice& m_Device;
	AssetDatabase& m_Assets;
	AnimationPlayer m_Animations;
	std::unique_ptr<Parts> m_Parts;
	RenderStatistics m_Statistics;
};

} // namespace Engine
