#pragma once
// Draws the interface of a game over a finished picture: everything in one go, in the order in which it lies over each
// other. docs/INTERFACE.md tells how.
#include "Engine/Interface/InterfaceLayout.h"
#include "Engine/Render/GlyphStore.h"
#include "Engine/Render/RenderAssets.h"

namespace Engine
{

class InterfacePainter
{
public:
	Result<void> Create(nvrhi::IDevice* device);

	// One picture may have several interfaces: those on the editor's paper. Call it between Begin and End of the
	// assets.
	void Gather(std::span<const InterfaceLayout> layouts, RenderAssets& assets);
	void Draw(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, const RenderAssets& assets, bool dither);

	uint32_t Items() const { return static_cast<uint32_t>(m_Items.size()); } // Of the last one.
	uint32_t DrawCalls() const { return static_cast<uint32_t>(m_Runs.size()); }

private:
	struct Area // Upright, in pixels.
	{
		vec2 Low{0.0f};
		vec2 High{0.0f};
		bool Touches(const Area& other) const;
	};
	struct Run // The items of one interface, which end at the edges of its Canvases.
	{
		uint32_t First = 0;
		uint32_t Count = 0;
		Area Cut;
	};

	void AddGround(const CanvasPlace& canvas, RenderAssets& assets); // Its Color, over the whole of its room.
	void AddClip(const InterfaceLayout& layout, size_t number);
	void AddPicture(const BoxPlace& box, const FlatPlace& place, RenderAssets& assets);
	void FillArea( // Its colours and its texture.
		Shaders::InterfaceItem& item, const BoxPlace& box, const Picture& picture, RenderAssets& assets);
	void AddLabel(const BoxPlace& box);
	void AddLetters(const BoxPlace& box, vec2 offset, float outline, const vec4& color);
	const Area& SeenOf(const BoxPlace& box) const; // Outside of it nothing of it can be seen.

	nvrhi::IDevice* m_Device = nullptr;
	nvrhi::ShaderHandle m_Vertex, m_Pixel;
	nvrhi::BindingLayoutHandle m_Layout;
	nvrhi::GraphicsPipelineHandle m_Pipeline;
	nvrhi::FramebufferInfo m_Target; // What the pipeline was made for.
	CachedBindings m_Set;
	GrowingBuffer m_ItemBuffer{"InterfaceItems", sizeof(Shaders::InterfaceItem)};
	GrowingBuffer m_ClipBuffer{"InterfaceClips", sizeof(Shaders::InterfaceClip)};
	GlyphStore m_Glyphs;

	// Kept from picture to picture for their memory.
	std::vector<Shaders::InterfaceItem> m_Items;
	std::vector<Shaders::InterfaceClip> m_Clips;
	std::vector<int> m_ClipOf; // By the numbers of the boxes: which clip it makes. -1: none.
	std::vector<Area> m_Areas; // Of the clips,
	std::vector<Run> m_Runs;   // the last of which is the one that is gathered now.
};

} // namespace Engine
