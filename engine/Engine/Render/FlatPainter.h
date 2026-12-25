#pragma once
// Sprites and tiles for the renderer: finds those that are seen, brings them into the order in which they cover each
// other and everything else that can be seen through, and takes them to the card. All that lie next to each other in
// that order are one draw call, whatever textures they have.
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/RenderScene.h"

#include <span>
#include <unordered_map>

namespace Engine
{

class FlatPainter
{
public:
	// Something else that can be seen through and has to be drawn in between.
	struct Other
	{
		vec3 Center{0.0f};
		uint32_t Order = 0; // As in RenderScene. They come sorted by it.
		int Layer = 0;
	};
	struct Run
	{
		int Other = -1;                // This one of the others, or if it is -1:
		uint32_t First = 0, Count = 0; // of what is flat.
	};

	Result<void> Create(nvrhi::IDevice* device);

	// Finds what is seen of it. `outlined` has what Shaders::Instance.Outline should be for some entities.
	void Gather(const RenderScene& scene, const std::unordered_map<Entity, uint8_t>& outlined, RenderAssets& assets,
		const RenderCamera& eye, float aspect);
	float Farthest() const { return m_Farthest; } // How far away the farthest corner is, also of what is not seen.
	void Arrange(const RenderCamera& eye, std::span<const Other> others);
	void Write(nvrhi::IDevice* device, nvrhi::ICommandList* commands);

	// Of the last arrangement, from the back to the front.
	const std::vector<Run>& Runs() const { return m_Runs; }
	const std::vector<Run>& Outlined() const { return m_Outlined; }
	uint32_t Sprites() const { return m_SpriteCount; }
	uint32_t TileSquares() const { return static_cast<uint32_t>(m_Records.size()) - m_SpriteCount; }

	nvrhi::IShader* VertexShader() const { return m_Vertex; }
	nvrhi::IShader* PixelShader() const { return m_Pixel; }
	nvrhi::IShader* MaskShader() const { return m_Mask; }
	nvrhi::IBindingLayout* Layout() const { return m_Layout; }
	nvrhi::IBindingSet* Resources(nvrhi::IDevice* device, const RenderAssets& assets);

private:
	struct Place // By which things are sorted.
	{
		vec3 At{0.0f};
		int Layer = 0;
		bool SortsByHeight = false;
	};
	struct Eye
	{
		vec3 Position{0.0f};
		vec3 Forward{0.0f};
		Frustum Sees; // To the sides and ahead: how far it has to see follows from what there is.
	};

	// False also for one that cannot be anywhere: a number that is none, or endless, would reach every pixel. Keeps
	// track of the farthest one.
	bool IsSeen(const FlatQuad& quad, const Eye& eye);
	const SheetOnCard& GetSheet(AssetId id, RenderAssets& assets);
	void AddSprite(const RenderFlat& flat, uint32_t flags, RenderAssets& assets, const Eye& eye);
	void AddMap(const RenderFlat& flat, uint32_t flags, RenderAssets& assets, const Eye& eye);
	void Rank(std::span<const Other> others);

	nvrhi::ShaderHandle m_Vertex, m_Pixel, m_Mask;
	nvrhi::BindingLayoutHandle m_Layout;
	GrowingBuffer m_Sprites{"Sprites", sizeof(Shaders::SpriteData)};
	GrowingBuffer m_Tiles{"Tiles", sizeof(uint32_t)};
	CachedBindings m_Set;

	// Kept from picture to picture for their memory.
	std::vector<Shaders::SpriteData> m_Seen; // In the order of the outliner, as what follows.
	std::vector<Place> m_Places;
	std::vector<uint32_t> m_Orders;
	std::vector<int> m_Ranked; // The number of a flat one, or -1 less the number of another one. Empty: only the first.
	std::vector<CoverKey> m_Keys, m_SpareKeys;
	std::vector<Shaders::SpriteData> m_Records; // From the back to the front.
	std::vector<uint32_t> m_TileNumbers;
	std::vector<Run> m_Runs, m_Outlined;
	uint32_t m_SpriteCount = 0;
	float m_Farthest = 0;
	bool m_IsFlatScene = true;
	std::array<std::pair<AssetId, const SheetOnCard*>, 64> m_LastSheets; // By the lowest bits of their ids.
};

} // namespace Engine
