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

struct RenderLine // From one place in the world to another.
{
	vec3 From{0.0f};
	vec3 To{0.0f};
	vec4 Color{1.0f};
	float Width = 0;      // Pixels. 0: the overlay's LineWidth.
	float Behind = 0.35f; // The share of it that is seen where something hides it.
};

struct RenderFace // Seen from both sides. A triangle's third corner counts twice.
{
	std::array<vec3, 4> Corners{};
	vec4 Color{1.0f};
	float Behind = 0.35f;
};

// What an editor shows over the picture. It changes nothing in it, neither its light nor its exposure.
struct RenderOverlay
{
	// Things with a line around them, also where something else hides them: there it is weaker.
	std::vector<Entity> Outlined;
	std::vector<Entity> MainOutlined; // In the other colour, and on top.
	float OutlineWidth = 2;           // Pixels.
	bool HasGrid = false;             // On the ground, where Y is 0.
	float GridStep = 1;               // Metres between the finest lines; from farther away there are fewer.
	std::vector<RenderFace> Faces;    // Anywhere in the world,
	std::vector<RenderLine> Lines;    // and these over them.
	float LineWidth = 1.5f;           // Pixels.
	// Colours are in the screen's numbers, 0 to 1.
	vec4 OutlineColor{0.31f, 0.73f, 0.91f, 0.7f};
	vec4 MainOutlineColor{0.31f, 0.73f, 0.91f, 1.0f};
	// The main line passes into another colour that goes around it, about this place in the world, and it can glow a
	// little. Where the one is and how strong the other follow from the clock, in seconds.
	vec3 OutlineRun{0.38f, 0.67f, 1.0f};
	vec3 OutlineMiddle{0.0f};
	double OutlineClock = 0;
	float GlowWidth = 0; // Pixels beyond the line.
	vec4 GridColor{0.55f, 0.57f, 0.6f, 0.45f};
	vec3 AxisX{0.88f, 0.31f, 0.30f};
	vec3 AxisZ{0.31f, 0.73f, 0.91f};
};

struct InterfaceLayout;

struct RenderView
{
	RenderCamera Eye;
	// Since the last picture, by which AutoExposure adapts. Infinite: at once.
	float Seconds = std::numeric_limits<float>::infinity();
	// The game's own time, by which shaders made of nodes move.
	double Clock = 0;
	RenderShow Show = RenderShow::Picture;
	RenderOverlay Overlay;
	const InterfaceLayout* Interface = nullptr; // What lies over the picture, laid out for its size.
	bool Dither = true;                         // Noise too weak to see that hides the steps between a screen's shades.
};

struct RenderStatistics
{
	uint32_t Parts = 0;     // Of meshes, in the picture.
	uint32_t DrawCalls = 0; // For everything, shadows as well.
	uint32_t Sprites = 0;
	uint32_t TileSquares = 0; // Of 16 x 16 tiles.
	uint32_t Particles = 0;
	uint32_t ParticleEmitters = 0;
	uint64_t Triangles = 0;
	uint32_t Skinned = 0;        // Meshes that were moved with the joints of a character.
	uint32_t InterfaceItems = 0; // Areas, shadows and letters.
	uint32_t Lamps = 0;
	uint32_t LampShadowMaps = 0;
	uint32_t LampsWithoutTheirShadow = 0; // There were too many: they shine through walls.
	bool HasMotion = false;               // Something looks different when the clock goes on.
	std::vector<PassTimer::Pass> Passes;  // On the card, a few pictures ago.
};

// What has to be kept from one picture of a view to the next. One for each viewport.
class ViewBuffers;
class CompiledShaders;
struct NodePicture;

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
	// Shaders made of nodes are taken from there, and not only from what was compiled before.
	void TakeShadersFrom(CompiledShaders& compiled);
	// Nothing is written to the log about assets that cannot be drawn: another renderer draws the same ones.
	void LeaveRemarksToOthers();
	const RenderStatistics& Statistics() const { return m_Statistics; } // Of the last picture.
	// What comes out of single nodes of a shader (NodePictures.h), with the textures it uses anyway.
	void DrawNodes(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, std::span<const NodePicture> pictures,
		AssetId material, double clock);

	// Interfaces without a scene, over what is in the target already.
	void DrawInterfaces(
		nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, std::span<const InterfaceLayout> layouts);

	// A single picture, for a file. Waits for the card.
	Result<Image> Picture(
		const RenderScene& scene, const RenderCamera& eye, uvec2 size, RenderShow show = RenderShow::Picture)
	{
		return Picture(scene, RenderView{.Eye = eye, .Show = show, .Dither = false}, size);
	}
	Result<Image> Picture(const RenderScene& scene, const RenderView& view, uvec2 size);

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
