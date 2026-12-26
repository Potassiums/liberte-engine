#include "Engine/Render/SceneRenderer.h"

#include "Engine/Core/Log.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Render/AtmosphereMaps.h"
#include "Engine/Render/Cascades.h"
#include "Engine/Render/FlatPainter.h"
#include "Engine/Render/InterfacePainter.h"
#include "Engine/Render/LightGrid.h"
#include "Engine/Render/NodePictures.h"
#include "Engine/Render/ParticlePainter.h"
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/SkyMaps.h"
#include "Engine/Sky/Daylight.h"

#include <nvrhi/utils.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <map>
#include <numbers>
#include <tuple>
#include <unordered_map>

#include "Shaders/AtmosphereSkyAtmospherePixel.h"
#include "Shaders/BloomDownMain.h"
#include "Shaders/BloomUpMain.h"
#include "Shaders/DepthPrepassCutoutPixel.h"
#include "Shaders/DepthPrepassPixel.h"
#include "Shaders/DepthPrepassVertex.h"
#include "Shaders/DepthShadowCutoutPixel.h"
#include "Shaders/DepthShadowCutoutVertex.h"
#include "Shaders/DepthShadowVertex.h"
#include "Shaders/ExposureBeginMain.h"
#include "Shaders/ExposureChooseMain.h"
#include "Shaders/ExposureCountMain.h"
#include "Shaders/FinishCopyPixel.h"
#include "Shaders/FinishEdgePixel.h"
#include "Shaders/FinishScreenMain.h"
#include "Shaders/FinishTonePixel.h"
#include "Shaders/GraphVertexCameraVertex.h"
#include "Shaders/GraphVertexShadowVertex.h"
#include "Shaders/OcclusionBlurMain.h"
#include "Shaders/OcclusionDistanceMain.h"
#include "Shaders/OcclusionOcclusionMain.h"
#include "Shaders/OcclusionShrinkMain.h"
#include "Shaders/OverlayFacePixel.h"
#include "Shaders/OverlayFaceVertex.h"
#include "Shaders/OverlayLinePixel.h"
#include "Shaders/OverlayLineVertex.h"
#include "Shaders/OverlayMaskPixel.h"
#include "Shaders/OverlayMaskVertex.h"
#include "Shaders/OverlayOverlayPixel.h"
#include "Shaders/SkinSkinMain.h"
#include "Shaders/SurfaceSkyPixel.h"
#include "Shaders/SurfaceSkyVertex.h"
#include "Shaders/SurfaceSurfacePixel.h"
#include "Shaders/SurfaceSurfaceVertex.h"

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::Format;
using nvrhi::ResourceStates;
using nvrhi::TextureSubresourceSet;

static_assert(Shaders::CascadeCount == s_CascadeCount);
static_assert(Shaders::ClusterColumns == LightGrid::Columns && Shaders::ClusterRows == LightGrid::Rows &&
			  Shaders::ClusterSlices == LightGrid::Slices);
static_assert(sizeof(Shaders::FrameConstants) == 336 && sizeof(Shaders::Instance) == 64 &&
			  sizeof(Shaders::MaterialData) == 96 && sizeof(Shaders::LightData) == 64 &&
			  sizeof(Shaders::ShadowView) == 80 && sizeof(Shaders::JointMatrix) == 48 &&
			  sizeof(Shaders::SkyMoment) == 272);

static constexpr uint32_t s_SunShadowSize = 2048, s_LampShadowSize = 1024;
static constexpr uint32_t s_MostLampShadows = 24; // Four megabytes each.
static constexpr uint32_t s_OcclusionMips = 5;
static constexpr uint32_t s_MostBloomMips = 8;
static constexpr float s_BloomSpread = 0.7f;
static constexpr uint32_t s_BrightnessSteps = 256;
static constexpr double s_OutlineTurn = 4, s_GlowPulse = 3; // Seconds.

void Describe(EnumBuilder<RenderShow>& type)
{
	type.Name("RenderShow").Value("Picture", RenderShow::Picture).Value("Occlusion", RenderShow::Occlusion);
	type.Value("Normals", RenderShow::Normals);
}

// ---------------------------------------------------------------------------------------------------------------------

class ViewBuffers
{
public:
	uvec2 Size{0};
	nvrhi::TextureHandle Depth, Normals, Distances, NoisyOcclusion, Occlusion, Light, Toned, BloomDown, BloomUp;
	nvrhi::TextureHandle Mask; // Of what is outlined. Null until something is.
	nvrhi::FramebufferHandle PrepassTarget, SurfaceTarget, TonedTarget, MaskTarget;
	uint32_t BloomMips = 0;
	nvrhi::BufferHandle Exposure, Counts;
	bool IsNew = true;  // Nothing was drawn yet, so there is nothing to adapt from.
	double Seconds = 0; // Since the first picture.
	AirVolume Haze;

	CachedBindings Lighting, Atmosphere, MakeDistances, ComputeOcclusion, BlurOcclusion, BeginExposure, CountLight,
		ChooseExposure, Tone, SmoothEdges, Copy, MaskDepth, Overlay, Faces, Lines;
	std::array<CachedBindings, s_OcclusionMips> ShrinkDistances;
	std::array<CachedBindings, s_MostBloomMips> BloomDownSets, BloomUpSets;
	PassTimer Timer;

	// False: the card has no room for pictures of this size.
	bool Resize(nvrhi::IDevice* device, uvec2 size)
	{
		if (!Exposure)
		{
			const auto make = [&](const char* name, size_t count, uint32_t stride)
			{
				return device->createBuffer(nvrhi::BufferDesc()
						.setDebugName(name)
						.setByteSize(count * stride)
						.setStructStride(stride)
						.setCanHaveUAVs(true)
						.enableAutomaticStateTracking(ResourceStates::ShaderResource));
			};
			Exposure = make("Exposure", 1, sizeof(Shaders::ExposureState));
			Counts = make("Brightnesses", s_BrightnessSteps, sizeof(uint32_t));
		}
		if (Size == size)
			return true;
		Size = size;
		Mask = nullptr;
		const auto make = [&](const char* name, Format format, bool isTarget, uvec2 extent, uint32_t mips = 1)
		{
			nvrhi::TextureDesc desc;
			desc.setDebugName(name).setWidth(extent.x).setHeight(extent.y).setMipLevels(mips).setFormat(format);
			desc.setIsRenderTarget(isTarget).setIsUAV(!isTarget);
			return device->createTexture(desc.enableAutomaticStateTracking(ResourceStates::ShaderResource));
		};
		Depth = make("Depth", Format::D32, true, size);
		Normals = make("Normals", Format::RG16_SNORM, true, size);
		Distances = make("Distances", Format::R32_FLOAT, false, size, HasOcclusion() ? s_OcclusionMips : 1);
		NoisyOcclusion = make("NoisyOcclusion", Format::R8_UNORM, false, size);
		Occlusion = make("Occlusion", Format::R8_UNORM, false, size);
		Light = make("Light", Format::RGBA16_FLOAT, true, size);
		Toned = make("Toned", Format::RGBA8_UNORM, true, size);
		// Down to a few pixels, so that the glow is as wide in a small picture as in a large one.
		const uvec2 half = glm::max(size / 2u, uvec2(1));
		BloomMips =
			std::clamp(static_cast<uint32_t>(std::bit_width(std::min(half.x, half.y))) - 2, 1u, s_MostBloomMips);
		if (std::min(half.x, half.y) < 4)
			BloomMips = 1;
		BloomDown = make("BloomDown", Format::RGBA16_FLOAT, false, half, BloomMips);
		BloomUp = make("BloomUp", Format::RGBA16_FLOAT, false, half, BloomMips);

		for (const nvrhi::TextureHandle& texture :
			{Depth, Normals, Distances, NoisyOcclusion, Occlusion, Light, Toned, BloomDown, BloomUp})
			if (!texture)
			{
				Size = uvec2(0);
				return false;
			}
		PrepassTarget =
			device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Normals).setDepthAttachment(Depth));
		SurfaceTarget =
			device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Light).setDepthAttachment(Depth));
		TonedTarget = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Toned));
		return true;
	}
	// False: there is no room for it.
	bool MakeMask(nvrhi::IDevice* device)
	{
		if (Mask)
			return true;
		Mask = device->createTexture(nvrhi::TextureDesc()
				.setDebugName("Mask")
				.setWidth(Size.x)
				.setHeight(Size.y)
				.setFormat(Format::RG8_UNORM)
				.setIsRenderTarget(true)
				.enableAutomaticStateTracking(ResourceStates::ShaderResource));
		if (Mask)
			MaskTarget = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Mask));
		return Mask != nullptr;
	}
	bool HasOcclusion() const { return std::min(Size.x, Size.y) >= 32; }
};

// ---------------------------------------------------------------------------------------------------------------------

namespace
{

float ShareOf(double clock, double length) // How far it is through something that happens again and again, 0 to 1.
{
	return static_cast<float>(clock / length - std::floor(clock / length));
}

struct DrawItem // A part of a mesh somewhere in the scene.
{
	const MeshOnCard* Mesh = nullptr;
	uint32_t Part = 0;
	uint32_t Instance = 0;
	const GraphOnCard* Shader = nullptr; // Null: the engine's own.
	MaterialMode Mode = MaterialMode::Opaque;
	bool IsTwoSided = false;
	bool IsMirrored = false;
	bool CastsShadows = false;
	uint32_t Rank = 0;   // In the outliner, as RenderThing.Order.
	int Skin = -1;       // Its vertices are moved by joints: which of the skins.
	uint8_t Outline = 0; // As in Shaders::Instance.
	uint64_t Order = 0;  // The same for all that can be drawn at once.
	Bounds Box;
	uint32_t Particles = 0;  // It is drawn for so many. Their numbers are in the list of drawn instances already,
	uint32_t FirstDrawn = 0; // from here on.
};

struct Skin // A mesh that follows the joints of a character.
{
	const MeshOnCard* Mesh = nullptr;
	const RenderCharacter* Character = nullptr;
	bool IsSeen = false;      // By the camera or a light.
	uint32_t FirstVertex = 0; // Where its moved vertices are.
};

struct Batch // Items with everything but their places in common.
{
	const DrawItem* Item = nullptr;
	uint32_t First = 0; // In the list of drawn instances.
	uint32_t Count = 0;
};

enum class DrawPass : uint8_t
{
	SunShadow,
	LampShadow,
	Prepass,
	Surface,
	TransparentBack, // The far sides of two-sided things, before their near ones.
	Transparent,
	Flat,
	Particles,
	Background,
	Atmosphere,
	Mask,
	FlatMask,
};

struct PipelineKey
{
	DrawPass Pass = DrawPass::Surface;
	bool IsCutout = false;
	bool IsTwoSided = false;
	bool IsMirrored = false;
	uint32_t Shader = 0; // GraphOnCard::Number.
	auto operator<=>(const PipelineKey&) const = default;
};

nvrhi::GraphicsPipelineDesc DescribePipeline(const PipelineKey& key)
{
	nvrhi::GraphicsPipelineDesc desc;
	auto& raster = desc.renderState.rasterState;
	auto& depth = desc.renderState.depthStencilState;
	raster.setFrontCounterClockwise(!key.IsMirrored);
	raster.setCullMode(key.IsTwoSided ? nvrhi::RasterCullMode::None : nvrhi::RasterCullMode::Back);
	raster.setDepthClipEnable(true);
	depth.setDepthTestEnable(true).setDepthWriteEnable(false).setDepthFunc(nvrhi::ComparisonFunc::GreaterOrEqual);
	switch (key.Pass)
	{
	case DrawPass::SunShadow:
		raster.setDepthClipEnable(false); // What stands nearer to the sun is pressed onto the near side.
		[[fallthrough]];
	case DrawPass::LampShadow:
		depth.setDepthWriteEnable(true).setDepthFunc(nvrhi::ComparisonFunc::LessOrEqual);
		raster.setDepthBias(1).setSlopeScaleDepthBias(1.5f);
		break;
	case DrawPass::Prepass:
		depth.setDepthWriteEnable(true);
		break;
	case DrawPass::Surface:
		depth.setDepthFunc(nvrhi::ComparisonFunc::Equal);
		break;
	case DrawPass::TransparentBack:
		raster.setCullMode(nvrhi::RasterCullMode::Front);
		break;
	case DrawPass::Transparent:
		raster.setCullMode(nvrhi::RasterCullMode::Back);
		break;
	case DrawPass::Flat: // Is seen from both sides.
	case DrawPass::Particles:
		raster.setCullMode(nvrhi::RasterCullMode::None);
		break;
	case DrawPass::Background:
	case DrawPass::Atmosphere:
		raster.setCullMode(nvrhi::RasterCullMode::None).setDepthClipEnable(false);
		break;
	case DrawPass::Mask:
	case DrawPass::FlatMask: // All of it, whatever hides it. The shader asks for the depth.
		raster.setCullMode(nvrhi::RasterCullMode::None);
		depth.setDepthTestEnable(false);
		// The strongest of all that is drawn there.
		desc.renderState.blendState.targets[0]
			.enableBlend()
			.setDestBlend(nvrhi::BlendFactor::One)
			.setBlendOp(nvrhi::BlendOp::Max);
		break;
	}
	if (key.Pass == DrawPass::Transparent || key.Pass == DrawPass::TransparentBack || key.Pass == DrawPass::Flat ||
		key.Pass == DrawPass::Particles)
		desc.renderState.blendState.targets[0]
			.enableBlend()
			.setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
			.setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha);
	return desc;
}

uint64_t OrderOf(const DrawItem& item)
{
	return uint64_t(item.Mode) << 62 | uint64_t(item.IsTwoSided) << 61 | uint64_t(item.IsMirrored) << 60 |
		   uint64_t(item.Shader ? item.Shader->Number & 0xfff : 0) << 48 | uint64_t(item.Mesh->Number) << 16 |
		   (item.Part & 0xffff);
}

mat4 ToTexture(const mat4& clipFromWorld) // Texture coordinates go from 0 to 1, downwards.
{
	return glm::translate(mat4(1.0f), vec3(0.5f, 0.5f, 0)) * glm::scale(mat4(1.0f), vec3(0.5f, -0.5f, 1)) *
		   clipFromWorld;
}

// What can throw a shadow into this map: also what stands before it, between it and the sun.
Frustum FrustumOfSun(const mat4& clipFromWorld)
{
	const mat4 rows = glm::transpose(clipFromWorld);
	Frustum frustum;
	for (const int axis : {0, 1})
	{
		frustum.Add(rows[3] + rows[axis]);
		frustum.Add(rows[3] - rows[axis]);
	}
	frustum.Add(rows[3] - rows[2]);
	return frustum;
}

BindingSetItem Mip(BindingSetItem item, uint32_t mip)
{
	item.subresources = TextureSubresourceSet(mip, 1, 0, 1);
	return item;
}

} // namespace

struct SceneRenderer::Parts
{
	nvrhi::IDevice* Device = nullptr;
	RenderAssets Assets;
	SkyMaps Sky;
	AtmosphereMaps Air;
	DaylightMaker Day;
	FlatPainter Flats;
	ParticlePainter Particles;
	NodePictures Nodes;
	InterfacePainter Interface;

	nvrhi::ShaderHandle ShadowVertex, ShadowCutoutVertex, ShadowCutoutPixel, PrepassVertex, PrepassPixel,
		PrepassCutoutPixel, SurfaceVertex, SurfacePixel, SkyVertex, SkyPixel, AtmospherePixel, MaskVertex, MaskPixel,
		GraphCameraVertex, GraphShadowVertex;
	nvrhi::InputLayoutHandle PositionInput, CutoutInput, DepthInput, FullInput;
	nvrhi::BindingLayoutHandle SceneLayout, ShadowLayout, LightingLayout, MaskLayout;
	std::map<PipelineKey, nvrhi::GraphicsPipelineHandle> Pipelines;

	ComputePass MoveSkins, MakeDistances, ShrinkDistances, ComputeOcclusion, BlurOcclusion, BloomDown, BloomUp,
		BeginExposure, CountLight, ChooseExposure;
	ScreenPass Tone, SmoothEdges, Copy, Overlay, Faces, Lines;

	nvrhi::SamplerHandle Smooth, Compare;
	nvrhi::BufferHandle Frame;
	GrowingBuffer Instances{"Instances", sizeof(Shaders::Instance), true};
	GrowingBuffer Drawn{"DrawnInstances", sizeof(uint32_t)};
	GrowingBuffer Joints{"Joints", sizeof(Shaders::JointMatrix)};
	nvrhi::BufferHandle MovedPositions, MovedAttributes; // The vertices of all skins that are seen.
	uint32_t MovedCapacity = 0;
	std::unordered_map<uint32_t, CachedBindings> SkinSets; // By the number of the mesh.
	GrowingBuffer Lights{"Lights", sizeof(Shaders::LightData)};
	GrowingBuffer Clusters{"Clusters", sizeof(Shaders::ClusterRange)};
	GrowingBuffer ClusterLights{"ClusterLights", sizeof(uint32_t)};
	GrowingBuffer ShadowViews{"ShadowViews", sizeof(Shaders::ShadowView)};
	GrowingBuffer OverlayFaces{"OverlayFaces", sizeof(Shaders::OverlayFace)};
	GrowingBuffer OverlayLines{"OverlayLines", sizeof(Shaders::OverlayLine)};
	nvrhi::TextureHandle SunShadows, LampShadows;
	std::vector<nvrhi::FramebufferHandle> SunTargets, LampTargets;
	CachedBindings SceneSet, ShadowSet;

	Parts(nvrhi::IDevice* device, AssetDatabase& assets)
		: Device(device),
		  Assets(device, assets),
		  Particles(assets)
	{
	}

	Result<void> Create();
	bool BeginAssets(nvrhi::ICommandList* commands); // Whether any have changed.
	void MakeShadowMaps(
		nvrhi::TextureHandle& texture, std::vector<nvrhi::FramebufferHandle>& targets, uint32_t size, uint32_t slices);
	nvrhi::BindingSetDesc SceneResources(bool isShadow) const;
	nvrhi::IGraphicsPipeline* Pipeline(
		const PipelineKey& key, nvrhi::IFramebuffer* target, const GraphOnCard* shader = nullptr);
	void UseGraph(nvrhi::GraphicsPipelineDesc& desc, DrawPass pass, const GraphOnCard& shader) const;
	// Fills Items, Places and Skins.
	void Gather(const RenderScene& scene, const RenderOverlay& overlay, const RenderCamera& eye, float aspect,
		bool haveChanged);
	// Which joints of the skeleton those of the mesh are; -1: it has none of that name.
	const std::vector<int>& JointsOf(const MeshOnCard& mesh, const std::shared_ptr<const Skeleton>& skeleton);
	void MoveSeenSkins(nvrhi::ICommandList* commands);

	// Kept from picture to picture for their memory alone: asking the system for megabytes takes longer than filling
	// them.
	std::vector<DrawItem> Items, Unsorted;
	std::vector<std::pair<uint64_t, uint32_t>> Order;
	std::vector<Shaders::Instance> Places;
	std::vector<Skin> Skins;
	std::vector<Shaders::JointMatrix> JointMatrices;
	struct Binding
	{
		std::weak_ptr<const Skeleton> Joints;
		std::vector<int> Numbers;
	};
	std::map<std::pair<uint32_t, const Skeleton*>, Binding> Bindings; // By the number of the mesh.
	std::vector<uint32_t> DrawnPlaces;
	std::vector<Shaders::OverlayFace> FaceData;
	std::vector<Shaders::OverlayLine> LineData;
	std::vector<const DrawItem*> ShadowCasters, SolidItems, NearLamp;
};

Result<void> SceneRenderer::Parts::Create()
{
	struct Shader
	{
		nvrhi::ShaderHandle& Handle;
		nvrhi::ShaderType Stage;
		ShaderCode Code;
	};
	const auto vertex = nvrhi::ShaderType::Vertex, pixel = nvrhi::ShaderType::Pixel;
	for (const Shader& shader : std::initializer_list<Shader>{
			 {ShadowVertex, vertex, {"ShadowVertex", s_DepthShadowVertex}},
			 {ShadowCutoutVertex, vertex, {"ShadowCutoutVertex", s_DepthShadowCutoutVertex}},
			 {ShadowCutoutPixel, pixel, {"ShadowCutoutPixel", s_DepthShadowCutoutPixel}},
			 {PrepassVertex, vertex, {"PrepassVertex", s_DepthPrepassVertex}},
			 {PrepassPixel, pixel, {"PrepassPixel", s_DepthPrepassPixel}},
			 {PrepassCutoutPixel, pixel, {"PrepassCutoutPixel", s_DepthPrepassCutoutPixel}},
			 {SurfaceVertex, vertex, {"SurfaceVertex", s_SurfaceSurfaceVertex}},
			 {SurfacePixel, pixel, {"SurfacePixel", s_SurfaceSurfacePixel}},
			 {SkyVertex, vertex, {"SkyVertex", s_SurfaceSkyVertex}},
			 {SkyPixel, pixel, {"SkyPixel", s_SurfaceSkyPixel}},
			 {AtmospherePixel, pixel, {"AtmospherePixel", s_AtmosphereSkyAtmospherePixel}},
			 {MaskVertex, vertex, {"MaskVertex", s_OverlayMaskVertex}},
			 {MaskPixel, pixel, {"MaskPixel", s_OverlayMaskPixel}},
			 {GraphCameraVertex, vertex, {"CameraVertex", s_GraphVertexCameraVertex}},
			 {GraphShadowVertex, vertex, {"ShadowVertex", s_GraphVertexShadowVertex}},
		 })
	{
		shader.Handle = MakeShader(Device, shader.Stage, shader.Code);
		if (!shader.Handle)
			return Error{std::string("the shader ") + shader.Code.Entry + " was refused"};
	}
	const ShaderCode screen{"ScreenMain", s_FinishScreenMain};
	for (const Result<void>& created : {
			 Sky.Create(Device),
			 Air.Create(Device),
			 Flats.Create(Device),
			 Particles.Create(Device),
			 Nodes.Create(Device),
			 Interface.Create(Device),
			 MoveSkins.Create(Device, {"SkinMain", s_SkinSkinMain}),
			 MakeDistances.Create(Device, {"DistanceMain", s_OcclusionDistanceMain}),
			 ShrinkDistances.Create(Device, {"ShrinkMain", s_OcclusionShrinkMain}),
			 ComputeOcclusion.Create(Device, {"OcclusionMain", s_OcclusionOcclusionMain}),
			 BlurOcclusion.Create(Device, {"BlurMain", s_OcclusionBlurMain}),
			 BloomDown.Create(Device, {"DownMain", s_BloomDownMain}),
			 BloomUp.Create(Device, {"UpMain", s_BloomUpMain}),
			 BeginExposure.Create(Device, {"BeginMain", s_ExposureBeginMain}),
			 CountLight.Create(Device, {"CountMain", s_ExposureCountMain}),
			 ChooseExposure.Create(Device, {"ChooseMain", s_ExposureChooseMain}),
			 Tone.Create(Device, screen, {"TonePixel", s_FinishTonePixel}),
			 SmoothEdges.Create(Device, screen, {"EdgePixel", s_FinishEdgePixel}),
			 Copy.Create(Device, screen, {"CopyPixel", s_FinishCopyPixel}),
			 Overlay.Create(Device, screen, {"OverlayPixel", s_OverlayOverlayPixel}, true),
			 Faces.Create(Device, {"FaceVertex", s_OverlayFaceVertex}, {"FacePixel", s_OverlayFacePixel}, true),
			 Lines.Create(Device, {"LineVertex", s_OverlayLineVertex}, {"LinePixel", s_OverlayLinePixel}, true),
		 })
		if (!created)
			return created;

	const auto attribute = [](const char* name, Format format, uint32_t buffer, uint32_t offset)
	{
		return nvrhi::VertexAttributeDesc()
			.setName(name)
			.setFormat(format)
			.setBufferIndex(buffer)
			.setOffset(offset)
			.setElementStride(buffer == 0 ? sizeof(vec3) : s_VertexAttributesSize);
	};
	// In this order, so that each kind of pass takes the first few.
	const nvrhi::VertexAttributeDesc attributes[] = {
		attribute("POSITION", Format::RGB32_FLOAT, 0, 0),
		attribute("TEXCOORD0", Format::RG32_FLOAT, 1, 16),
		attribute("COLOR", Format::RGBA8_UNORM, 1, 32),
		attribute("NORMAL", Format::RGBA16_SNORM, 1, 0),
		attribute("TANGENT", Format::RGBA16_SNORM, 1, 8),
		attribute("TEXCOORD1", Format::RG32_FLOAT, 1, 24),
	};
	PositionInput = Device->createInputLayout(attributes, 1);
	CutoutInput = Device->createInputLayout(attributes, 3);
	DepthInput = Device->createInputLayout(attributes, 4);
	FullInput = Device->createInputLayout(attributes, static_cast<uint32_t>(std::size(attributes)));

	const auto layout = [&](std::initializer_list<nvrhi::BindingLayoutItem> items)
	{
		nvrhi::BindingLayoutDesc desc;
		desc.setVisibility(nvrhi::ShaderType::AllGraphics);
		for (const nvrhi::BindingLayoutItem& item : items)
			desc.addItem(item);
		return Device->createBindingLayout(desc);
	};
	using Item = nvrhi::BindingLayoutItem;
	SceneLayout = layout({Item::VolatileConstantBuffer(0), Item::StructuredBuffer_SRV(0), Item::StructuredBuffer_SRV(1),
		Item::StructuredBuffer_SRV(2), Item::StructuredBuffer_SRV(24),
		Item::Sampler(0).setSize(Shaders::SamplerCount)});
	ShadowLayout = layout({Item::PushConstants(0, sizeof(Shaders::ShadowPush)), Item::StructuredBuffer_SRV(0),
		Item::StructuredBuffer_SRV(1), Item::StructuredBuffer_SRV(2), Item::StructuredBuffer_SRV(24),
		Item::Sampler(0).setSize(Shaders::SamplerCount)});
	LightingLayout =
		layout({Item::StructuredBuffer_SRV(3), Item::StructuredBuffer_SRV(4), Item::StructuredBuffer_SRV(5),
			Item::StructuredBuffer_SRV(6), Item::Texture_SRV(7), Item::Texture_SRV(8), Item::Texture_SRV(9),
			Item::Texture_SRV(10), Item::Texture_SRV(11), Item::Texture_SRV(12), Item::StructuredBuffer_SRV(13),
			Item::Texture_SRV(14), Item::Texture_SRV(15), Item::Texture_SRV(16), Item::Sampler(18), Item::Sampler(19)});
	MaskLayout = layout({Item::Texture_SRV(20)});
	if (!SceneLayout || !ShadowLayout || !LightingLayout || !MaskLayout)
		return Error{"the renderer's resources could not be laid out"};

	Smooth = Device->createSampler(nvrhi::SamplerDesc().setAllAddressModes(nvrhi::SamplerAddressMode::Clamp));
	Compare = Device->createSampler(nvrhi::SamplerDesc()
			.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp)
			.setReductionType(nvrhi::SamplerReductionType::Comparison));
	Frame = Device->createBuffer(
		nvrhi::utils::CreateVolatileConstantBufferDesc(sizeof(Shaders::FrameConstants), "Frame", 16));
	MakeShadowMaps(SunShadows, SunTargets, s_SunShadowSize, s_CascadeCount);
	MakeShadowMaps(LampShadows, LampTargets, s_LampShadowSize, 1);
	return {};
}

void SceneRenderer::Parts::MakeShadowMaps(
	nvrhi::TextureHandle& texture, std::vector<nvrhi::FramebufferHandle>& targets, uint32_t size, uint32_t slices)
{
	texture = Device->createTexture(nvrhi::TextureDesc()
			.setDebugName("ShadowMaps")
			.setDimension(nvrhi::TextureDimension::Texture2DArray)
			.setWidth(size)
			.setHeight(size)
			.setArraySize(slices)
			.setFormat(Format::D32)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	targets.clear();
	for (uint32_t slice = 0; slice < slices; slice++)
		targets.push_back(Device->createFramebuffer(
			nvrhi::FramebufferDesc().setDepthAttachment(texture, TextureSubresourceSet(0, 1, slice, 1))));
}

nvrhi::BindingSetDesc SceneRenderer::Parts::SceneResources(bool isShadow) const
{
	nvrhi::BindingSetDesc desc;
	desc.addItem(isShadow ? BindingSetItem::PushConstants(0, sizeof(Shaders::ShadowPush))
						  : BindingSetItem::ConstantBuffer(0, Frame));
	desc.addItem(BindingSetItem::StructuredBuffer_SRV(0, Instances.Get()));
	desc.addItem(BindingSetItem::StructuredBuffer_SRV(1, Drawn.Get()));
	desc.addItem(BindingSetItem::StructuredBuffer_SRV(2, Assets.Materials()));
	desc.addItem(BindingSetItem::StructuredBuffer_SRV(24, Assets.Shaders().Values()));
	for (uint32_t i = 0; i < Shaders::SamplerCount; i++)
		desc.addItem(BindingSetItem::Sampler(0, Assets.Samplers()[i]).setArrayElement(i));
	return desc;
}

// In place of the engine's own shaders. What they are given stays the same.
void SceneRenderer::Parts::UseGraph(nvrhi::GraphicsPipelineDesc& desc, DrawPass pass, const GraphOnCard& shader) const
{
	const bool isShadow = pass == DrawPass::SunShadow || pass == DrawPass::LampShadow;
	const ShaderStage stage = isShadow                    ? ShaderStage::Shadow
							  : pass == DrawPass::Prepass ? ShaderStage::Prepass
							  : pass == DrawPass::Mask    ? ShaderStage::Mask
														  : ShaderStage::Surface;
	desc.setVertexShader(isShadow ? GraphShadowVertex : GraphCameraVertex).setInputLayout(FullInput);
	desc.setPixelShader(shader.Stages[static_cast<size_t>(stage)]);
}

nvrhi::IGraphicsPipeline* SceneRenderer::Parts::Pipeline(
	const PipelineKey& key, nvrhi::IFramebuffer* target, const GraphOnCard* shader)
{
	nvrhi::GraphicsPipelineHandle& pipeline = Pipelines[key];
	if (pipeline)
		return pipeline;
	nvrhi::GraphicsPipelineDesc desc = DescribePipeline(key);
	switch (key.Pass)
	{
	case DrawPass::SunShadow:
	case DrawPass::LampShadow:
		desc.setVertexShader(key.IsCutout ? ShadowCutoutVertex : ShadowVertex);
		desc.setInputLayout(key.IsCutout ? CutoutInput : PositionInput);
		if (key.IsCutout)
			desc.setPixelShader(ShadowCutoutPixel);
		desc.addBindingLayout(ShadowLayout).addBindingLayout(Assets.TextureLayout());
		break;
	case DrawPass::Prepass:
		desc.setVertexShader(PrepassVertex).setInputLayout(DepthInput);
		desc.setPixelShader(key.IsCutout ? PrepassCutoutPixel : PrepassPixel);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout());
		break;
	case DrawPass::Mask:
		desc.setVertexShader(MaskVertex).setPixelShader(MaskPixel).setInputLayout(CutoutInput);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(MaskLayout);
		break;
	case DrawPass::Flat:
		desc.setVertexShader(Flats.VertexShader()).setPixelShader(Flats.PixelShader());
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(LightingLayout);
		desc.addBindingLayout(Flats.Layout());
		break;
	case DrawPass::Particles:
		desc.setVertexShader(Particles.VertexShader()).setPixelShader(Particles.PixelShader());
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(LightingLayout);
		desc.addBindingLayout(Particles.Layout());
		break;
	case DrawPass::FlatMask:
		desc.setVertexShader(Flats.VertexShader()).setPixelShader(Flats.MaskShader());
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(MaskLayout);
		desc.addBindingLayout(Flats.Layout());
		break;
	case DrawPass::Atmosphere:
		desc.setVertexShader(SkyVertex).setPixelShader(AtmospherePixel);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Air.SkyLayout());
		break;
	default:
		if (key.Pass == DrawPass::Background)
			desc.setVertexShader(SkyVertex).setPixelShader(SkyPixel);
		else
			desc.setVertexShader(SurfaceVertex).setPixelShader(SurfacePixel).setInputLayout(FullInput);
		desc.addBindingLayout(SceneLayout).addBindingLayout(Assets.TextureLayout()).addBindingLayout(LightingLayout);
		break;
	}
	if (shader)
		UseGraph(desc, key.Pass, *shader);
	return pipeline = Device->createGraphicsPipeline(desc, target->getFramebufferInfo());
}

void SceneRenderer::Parts::Gather(
	const RenderScene& scene, const RenderOverlay& overlay, const RenderCamera& eye, float aspect, bool haveChanged)
{
	std::unordered_map<Entity, uint8_t> outlined;
	for (const Entity entity : overlay.Outlined)
		outlined[entity] = 1;
	for (const Entity entity : overlay.MainOutlined)
		outlined[entity] = 2;
	Items.clear();
	Unsorted.clear();
	Order.clear();
	Places.clear();
	Skins.clear();
	for (const RenderThing& thing : scene.Things)
	{
		const MeshOnCard& mesh =
			thing.Edited ? Assets.GetMesh(thing.Edited->Content) : Assets.GetMesh(thing.Renderer->Mesh);
		const bool isSkin = mesh.Weights && thing.Character >= 0;
		const RenderCharacter* character = isSkin ? &scene.Characters[static_cast<size_t>(thing.Character)] : nullptr;
		// Where its own entity is does not matter for a mesh that follows joints: they say where it is in the model.
		const mat4& world = isSkin ? character->WorldFromModel : thing.WorldFromLocal;
		const mat4 rows = glm::transpose(world);
		const float turned = glm::determinant(mat3(world));
		if (!std::isfinite(turned)) // Nothing sensible can be drawn, and one such number would reach every pixel.
			continue;
		Bounds moved;
		if (isSkin)
		{
			moved = Transformed(
				BoxOf(mesh.SkinJoints, JointsOf(mesh, character->Joints), character->Places, mesh.Box), world);
			Skins.push_back({&mesh, character});
		}
		const auto outline = outlined.find(thing.Source);
		for (uint32_t part = 0; part < mesh.Parts.size(); part++)
		{
			if (mesh.Parts[part].IndexCount == 0)
				continue;
			AssetId id = mesh.Parts[part].Material;
			if (part < thing.Renderer->Materials.size() && thing.Renderer->Materials[part])
				id = thing.Renderer->Materials[part];
			const MaterialOnCard material = Assets.GetMaterial(id);
			DrawItem item;
			item.Mesh = &mesh;
			item.Part = part;
			item.Instance = static_cast<uint32_t>(Places.size());
			item.Shader = material.Shader;
			item.Mode = material.Mode;
			item.IsTwoSided = material.IsTwoSided;
			item.IsMirrored = turned < 0;
			item.Rank = thing.Order;
			item.Outline = outline == outlined.end() ? uint8_t(0) : outline->second;
			item.CastsShadows = thing.Renderer->CastsShadows && material.Mode != MaterialMode::Transparent;
			item.Order = OrderOf(item);
			item.Skin = isSkin ? static_cast<int>(Skins.size()) - 1 : -1;
			item.Box = isSkin ? moved : Transformed(mesh.Parts[part].Box, world);
			Order.push_back({item.Order, item.Instance});
			Unsorted.push_back(item);
			Places.push_back({rows[0], rows[1], rows[2], material.Index, item.Outline,
				item.Shader ? item.Shader->FirstValue : 0, 0});
		}
	}
	Particles.Gather(scene, Assets, eye, aspect, haveChanged);
	for (const ParticlePainter::Body& body : Particles.Bodies())
	{
		DrawItem item;
		item.Mesh = body.Mesh;
		item.Part = body.Part;
		item.Shader = body.Material.Shader;
		item.Mode = body.Material.Mode;
		item.IsTwoSided = body.Material.IsTwoSided;
		item.Rank = body.Order;
		item.CastsShadows = body.CastsShadows;
		item.Order = OrderOf(item);
		item.Box = body.Box;
		item.Particles = body.Count;
		item.FirstDrawn = body.First;
		Order.push_back({item.Order, static_cast<uint32_t>(Unsorted.size())});
		Unsorted.push_back(item);
	}
	std::ranges::sort(Order); // Not the items themselves, which are large.
	for (const auto& [_, index] : Order)
		Items.push_back(Unsorted[index]);
	Flats.Gather(scene, outlined, Assets, eye, aspect);
}

const std::vector<int>& SceneRenderer::Parts::JointsOf(
	const MeshOnCard& mesh, const std::shared_ptr<const Skeleton>& skeleton)
{
	Binding& binding = Bindings[{mesh.Number, skeleton.get()}];
	if (binding.Joints.lock() == skeleton) // Another one may have come to lie where an old one was.
		return binding.Numbers;
	binding = {skeleton, BindSkin(mesh.SkinJoints, *skeleton)};
	for (size_t i = 0; i < binding.Numbers.size(); i++)
		if (binding.Numbers[i] < 0)
		{
			Log::Warning("Render", "A mesh is bound to the joint '{}', which the skeleton of its Animator has not",
				mesh.SkinJoints[i].Name);
			break;
		}
	return binding.Numbers;
}

void SceneRenderer::Parts::MoveSeenSkins(nvrhi::ICommandList* commands)
{
	// Mesh by mesh, so that all characters with the same one are moved at once.
	std::vector<Skin*> seen;
	uint32_t vertices = 0;
	for (Skin& skin : Skins)
		if (skin.IsSeen)
			seen.push_back(&skin);
	std::ranges::stable_sort(seen, {}, [](const Skin* skin) { return skin->Mesh->Number; });
	JointMatrices.clear();
	for (Skin* skin : seen)
	{
		skin->FirstVertex = vertices;
		vertices += skin->Mesh->VertexCount;
		const std::vector<int>& joints = JointsOf(*skin->Mesh, skin->Character->Joints);
		for (size_t i = 0; i < joints.size(); i++)
		{
			const mat4 rows = glm::transpose(PlaceOf(skin->Mesh->SkinJoints[i], joints[i], skin->Character->Places));
			JointMatrices.push_back({rows[0], rows[1], rows[2]});
		}
	}
	if (seen.empty())
		return;
	if (vertices > MovedCapacity)
	{
		MovedCapacity = std::max(vertices, MovedCapacity * 2);
		const auto make = [&](const char* name, uint32_t size)
		{
			return Device->createBuffer(nvrhi::BufferDesc()
					.setDebugName(name)
					.setByteSize(uint64_t(MovedCapacity) * size)
					.setIsVertexBuffer(true)
					.setCanHaveRawViews(true)
					.setCanHaveUAVs(true)
					.enableAutomaticStateTracking(ResourceStates::VertexBuffer));
		};
		MovedPositions = make("MovedPositions", sizeof(vec3));
		MovedAttributes = make("MovedAttributes", s_VertexAttributesSize);
	}
	Joints.Write(Device, commands, JointMatrices.data(), JointMatrices.size());
	// None writes where another does, so they need not wait for each other.
	commands->setEnableUavBarriersForBuffer(MovedPositions, false);
	commands->setEnableUavBarriersForBuffer(MovedAttributes, false);
	uint32_t firstJoint = 0;
	for (size_t i = 0; i < seen.size();)
	{
		const MeshOnCard& mesh = *seen[i]->Mesh;
		size_t end = i;
		while (end < seen.size() && seen[end]->Mesh == &mesh)
			end++;
		const auto count = static_cast<uint32_t>(end - i), joints = static_cast<uint32_t>(mesh.SkinJoints.size());
		const Shaders::SkinPush push{mesh.VertexCount, joints, firstJoint, seen[i]->FirstVertex};
		MoveSkins.Run(commands,
			SkinSets[mesh.Number].Get(MoveSkins, nvrhi::BindingSetDesc()
													 .addItem(BindingSetItem::PushConstants(0, sizeof(push)))
													 .addItem(BindingSetItem::RawBuffer_SRV(0, mesh.Positions))
													 .addItem(BindingSetItem::RawBuffer_SRV(1, mesh.Attributes))
													 .addItem(BindingSetItem::RawBuffer_SRV(2, mesh.Weights))
													 .addItem(BindingSetItem::StructuredBuffer_SRV(3, Joints.Get()))
													 .addItem(BindingSetItem::RawBuffer_UAV(0, MovedPositions))
													 .addItem(BindingSetItem::RawBuffer_UAV(1, MovedAttributes))),
			push, (mesh.VertexCount + 63) / 64, count);
		firstJoint += joints * count;
		i = end;
	}
	commands->setEnableUavBarriersForBuffer(MovedPositions, true);
	commands->setEnableUavBarriersForBuffer(MovedAttributes, true);
}

// ---------------------------------------------------------------------------------------------------------------------

SceneRenderer::SceneRenderer(GraphicsDevice& device, AssetDatabase& assets)
	: m_Device(device),
	  m_Assets(assets),
	  m_Animations(assets),
	  m_Parts(std::make_unique<Parts>(device.Nvrhi(), assets))
{
}

SceneRenderer::~SceneRenderer()
{
	m_Device.Nvrhi()->waitForIdle();
}

Result<std::unique_ptr<SceneRenderer>> SceneRenderer::Create(GraphicsDevice& device, AssetDatabase& assets)
{
	std::unique_ptr<SceneRenderer> renderer(new SceneRenderer(device, assets));
	if (const Result<void> created = renderer->m_Parts->Create(); !created)
		return created.GetError();
	return renderer;
}

void SceneRenderer::TakeShadersFrom(CompiledShaders& compiled)
{
	m_Parts->Assets.Shaders().TakeFrom(compiled);
}

void SceneRenderer::LeaveRemarksToOthers()
{
	m_Parts->Assets.IsQuiet = true;
}

bool SceneRenderer::Parts::BeginAssets(nvrhi::ICommandList* commands)
{
	if (!Assets.Begin(commands))
		return false;
	const std::vector<uint32_t> dropped = Assets.Shaders().TakeDropped();
	std::erase_if(Pipelines,
		[&](const auto& pipeline) { return std::ranges::find(dropped, pipeline.first.Shader) != dropped.end(); });
	SkinSets.clear();
	Bindings.clear();
	return true;
}

void SceneRenderer::DrawNodes(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target,
	std::span<const NodePicture> pictures, AssetId material, double clock)
{
	m_Parts->BeginAssets(commands);
	m_Parts->Nodes.Draw(commands, target, pictures, material, static_cast<float>(clock), m_Parts->Assets);
}

void SceneRenderer::DrawInterfaces(
	nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, std::span<const InterfaceLayout> layouts)
{
	m_Parts->BeginAssets(commands);
	m_Parts->Interface.Gather(layouts, m_Parts->Assets);
	m_Parts->Assets.End();
	m_Parts->Interface.Draw(commands, target, m_Parts->Assets, true);
}

std::shared_ptr<ViewBuffers> SceneRenderer::MakeBuffers() const
{
	return std::make_shared<ViewBuffers>();
}

void SceneRenderer::Render(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, const RenderScene& scene,
	const RenderView& view, ViewBuffers& buffers)
{
	Parts& parts = *m_Parts;
	nvrhi::IDevice* device = parts.Device;
	const nvrhi::FramebufferInfoEx& info = target->getFramebufferInfo();
	const uvec2 size(info.width, info.height);
	const bool isPicture = view.Show == RenderShow::Picture;
	const PostEffects& effects = scene.Effects;
	const RenderCamera eye = AlignToPixels(view.Eye, size);
	const float aspect = static_cast<float>(size.x) / static_cast<float>(size.y);
	m_Statistics = {};
	if (!buffers.Resize(device, size))
	{
		Log::Error("Render", "The graphics card has no memory left for a picture of {} x {}", size.x, size.y);
		return;
	}
	buffers.Timer.BeginPicture(device);
	// Stars twinkle by it. After an hour it begins again, or its steps would get coarse.
	if (std::isfinite(view.Seconds))
		buffers.Seconds = std::fmod(buffers.Seconds + static_cast<double>(view.Seconds), 3600.0);

	// --- what there is ---

	const bool haveChanged = parts.BeginAssets(commands);
	parts.Gather(scene, view.Overlay, eye, aspect, haveChanged);
	const std::vector<DrawItem>& items = parts.Items;
	const Daylight* day = scene.Air ? &parts.Day.Of(*scene.Air) : nullptr;
	const SkyPicture sky = day                  ? SkyPicture{}
						   : scene.Surroundings ? parts.Assets.GetSkyPicture(scene.Surroundings)
												: parts.Assets.GetSkyPicture(scene.Background.Texture);
	const bool hasInterface = view.Interface && isPicture;
	if (hasInterface)
		parts.Interface.Gather({view.Interface, 1}, parts.Assets);
	parts.Assets.GetMaterial({}); // So that there is at least one: an empty buffer cannot be bound.
	parts.Assets.End();
	buffers.Timer.Begin(commands, "SkyMaps");
	if (day)
	{
		parts.Air.Update(commands, day->Moment);
		parts.Sky.Update(commands, parts.Air);
	}
	else
		parts.Sky.Update(commands, sky, scene.Background.Color);
	buffers.Timer.End(commands);

	// --- the camera ---

	const Camera& lens = eye.Lens;
	const bool isOrthographic = lens.Kind == Projection::Orthographic;
	const vec3 forward = eye.Rotation * vec3(0, 0, -1);
	float farthest = lens.Near + 1;
	for (const DrawItem& item : items)
		if (item.Particles == 0)
			farthest = std::max(farthest,
				glm::dot(item.Box.Center() - eye.Position, forward) + glm::dot(item.Box.HalfSize(), glm::abs(forward)));
	farthest = std::max({farthest, parts.Flats.Farthest(), parts.Particles.Farthest()});
	const mat4 viewFromWorld = ViewMatrix(eye), clipFromView = ProjectionMatrix(lens, aspect, farthest * 1.001f);
	const mat4 clipFromWorld = clipFromView * viewFromWorld;
	const Frustum seen = FrustumOf(clipFromWorld);

	// --- lights and where their shadows are drawn from ---

	std::vector<const RenderLight*> suns;
	std::vector<RenderLight> lamps;
	for (const RenderLight& light : scene.Lights)
	{
		const Bounds reach{light.Position - light.Range, light.Position + light.Range};
		if (light.Kind == RenderLight::LightKind::Sun)
		{
			if (!day) // An atmosphere has a sun of its own.
				suns.push_back(&light);
		}
		else if (seen.Touches(reach))
			lamps.push_back(light);
	}
	RenderLight fromSky; // The sun or the moon of the atmosphere.
	if (day)
	{
		fromSky.Direction = -day->ToLight;
		fromSky.Color = day->Light;
		fromSky.CastsShadows = scene.Air->CastsShadows;
		fromSky.ShadowSoftness = scene.Air->ShadowSoftness;
		fromSky.ShadowDistance = scene.Air->ShadowDistance;
		suns.push_back(&fromSky);
	}
	const auto brightness = [](const RenderLight* light)
	{ return glm::dot(light->Color, vec3(0.2126f, 0.7152f, 0.0722f)); };
	std::ranges::stable_sort(suns, std::greater(), brightness);
	suns.resize(std::min<size_t>(suns.size(), Shaders::MostSuns));
	// The nearest first: when there are too many shadows, these are missed most.
	std::ranges::stable_sort(
		lamps, {}, [&](const RenderLight& light) { return glm::distance(light.Position, eye.Position) - light.Range; });

	std::vector<Shaders::LightData> lights;
	std::vector<ShadowMap> maps(s_CascadeCount); // First the sun's.
	int shadowedSun = -1;
	for (const RenderLight* sun : suns)
	{
		if (sun->CastsShadows && shadowedSun < 0)
		{
			shadowedSun = static_cast<int>(lights.size());
			std::ranges::copy(
				FitCascades(eye, aspect, sun->Direction, sun->ShadowDistance, s_SunShadowSize), maps.begin());
		}
		Shaders::LightData data{};
		data.Color = sun->Color;
		data.Direction = sun->Direction;
		data.ShadowSoftness = sun->ShadowSoftness;
		data.FirstShadow = -1;
		lights.push_back(data);
	}
	for (const RenderLight& lamp : lamps)
	{
		const bool isSpot = lamp.Kind == RenderLight::LightKind::Spot;
		Shaders::LightData data{};
		data.Kind = isSpot ? Shaders::LightIsSpot : Shaders::LightIsPoint;
		data.Position = lamp.Position;
		data.InverseRangeSquared = 1 / (lamp.Range * lamp.Range);
		data.Color = lamp.Color;
		data.Direction = lamp.Direction;
		data.ShadowSoftness = lamp.ShadowSoftness;
		if (isSpot)
		{
			const float outer = std::cos(lamp.OuterAngle);
			data.ConeScale = 1 / std::max(std::cos(lamp.InnerAngle) - outer, 0.001f);
			data.ConeOffset = -outer * data.ConeScale;
		}
		data.FirstShadow = -1;
		if (lamp.CastsShadows && isPicture)
		{
			const int sides = isSpot ? 1 : 6;
			if (maps.size() - s_CascadeCount + static_cast<size_t>(sides) <= s_MostLampShadows)
			{
				data.FirstShadow = static_cast<int>(maps.size());
				for (int side = 0; side < sides; side++)
					maps.push_back(
						isSpot ? SpotShadow(lamp, s_LampShadowSize) : PointShadow(lamp, side, s_LampShadowSize));
			}
			else
				m_Statistics.LampsWithoutTheirShadow++;
		}
		lights.push_back(data);
	}
	const LightGrid grid =
		MakeLightGrid(lamps, viewFromWorld, vec2(clipFromView[0][0], clipFromView[1][1]), isOrthographic);

	// --- who sees what ---

	std::vector<uint32_t>& drawn = parts.DrawnPlaces;
	drawn.clear();
	// Those of all bodies that are particles, once for all that draw them. The card fills in where they are.
	for (uint32_t i = 0; i < parts.Particles.BodyCount(); i++)
		drawn.push_back(static_cast<uint32_t>(parts.Places.size()) + i);
	const auto collect = [&](std::span<const DrawItem* const> among, const Frustum& frustum)
	{
		std::vector<Batch> batches;
		for (const DrawItem* one : among)
		{
			const DrawItem& item = *one;
			if (!frustum.Touches(item.Box))
				continue;
			if (item.Skin >= 0)
				parts.Skins[static_cast<size_t>(item.Skin)].IsSeen = true;
			if (item.Particles > 0)
			{
				batches.push_back({&item, item.FirstDrawn, item.Particles});
				continue;
			}
			// The order alone has no room for every number.
			const DrawItem* last = batches.empty() ? nullptr : batches.back().Item;
			if (!last || last->Order != item.Order || last->Shader != item.Shader || last->Part != item.Part ||
				item.Skin >= 0 || last->Particles > 0)
				batches.push_back({&item, static_cast<uint32_t>(drawn.size()), 0});
			batches.back().Count++;
			drawn.push_back(item.Instance);
		}
		return batches;
	};
	std::vector<const DrawItem*>&shadowCasters = parts.ShadowCasters, &solidItems = parts.SolidItems,
					  &nearLamp = parts.NearLamp;
	shadowCasters.clear();
	solidItems.clear();
	for (const DrawItem& item : items)
	{
		if (item.CastsShadows)
			shadowCasters.push_back(&item);
		if (item.Mode != MaterialMode::Transparent)
			solidItems.push_back(&item);
	}
	std::vector<std::vector<Batch>> shadowBatches(maps.size());
	for (size_t i = 0; i < s_CascadeCount && shadowedSun >= 0 && isPicture; i++)
		shadowBatches[i] = collect(shadowCasters, FrustumOfSun(maps[i].ClipFromWorld));
	for (size_t lamp = 0; lamp < lamps.size(); lamp++)
	{
		const int first = lights[suns.size() + lamp].FirstShadow;
		if (first < 0)
			continue;
		// Most things are far from most lamps, so they are not asked again for each side of a point light.
		nearLamp.clear();
		const vec3 center = lamps[lamp].Position;
		const float range = lamps[lamp].Range;
		for (const DrawItem* item : shadowCasters)
		{
			const vec3 away = glm::clamp(center, item->Box.Min, item->Box.Max) - center;
			if (glm::dot(away, away) <= range * range)
				nearLamp.push_back(item);
		}
		const int sides = lamps[lamp].Kind == RenderLight::LightKind::Spot ? 1 : 6;
		for (auto i = static_cast<size_t>(first); i < static_cast<size_t>(first + sides); i++)
			shadowBatches[i] = collect(nearLamp, FrustumOf(maps[i].ClipFromWorld));
	}
	const std::vector<Batch> solid = collect(solidItems, seen);
	std::vector<const DrawItem*> outlinedItems;
	for (const DrawItem& item : items)
		if (item.Outline > 0)
			outlinedItems.push_back(&item);
	const std::vector<Batch> outlined = collect(outlinedItems, seen);
	// In the order of the outliner until something says otherwise: that is how they were gathered.
	struct SeeThrough
	{
		Batch Things;
		const ParticlePainter::Flat* Particles = nullptr; // Or these.
		FlatPainter::Other Place;
	};
	std::vector<SeeThrough> transparent;
	for (const DrawItem& item : parts.Unsorted)
		if (item.Mode == MaterialMode::Transparent && seen.Touches(item.Box))
		{
			if (item.Skin >= 0)
				parts.Skins[static_cast<size_t>(item.Skin)].IsSeen = true;
			const Batch batch = item.Particles > 0 ? Batch{&item, item.FirstDrawn, item.Particles}
												   : Batch{&item, static_cast<uint32_t>(drawn.size()), 1};
			transparent.push_back({batch, nullptr, {item.Box.Center(), item.Rank}});
			if (item.Particles == 0)
				drawn.push_back(item.Instance);
		}
	m_Statistics.Parts = static_cast<uint32_t>(transparent.size());
	for (const ParticlePainter::Flat& flat : parts.Particles.Flats())
		transparent.push_back({{}, &flat, {flat.Center, flat.Order, flat.Layer}});
	if (parts.Particles.Emitters() > 0)
		std::ranges::stable_sort(transparent, {}, [](const SeeThrough& one) { return one.Place.Order; });
	std::vector<FlatPainter::Other> others;
	for (const SeeThrough& one : transparent)
		others.push_back(one.Place);
	parts.Flats.Arrange(eye, others);
	m_Statistics.Particles = parts.Particles.Particles();
	m_Statistics.ParticleEmitters = parts.Particles.Emitters();
	for (const Batch& batch : solid)
		m_Statistics.Parts += batch.Count;
	m_Statistics.Sprites = parts.Flats.Sprites();
	m_Statistics.TileSquares = parts.Flats.TileSquares();
	m_Statistics.Skinned =
		static_cast<uint32_t>(std::ranges::count(parts.Skins, true, [](const Skin& skin) { return skin.IsSeen; }));
	m_Statistics.Lamps = static_cast<uint32_t>(lamps.size());
	m_Statistics.LampShadowMaps = static_cast<uint32_t>(maps.size() - s_CascadeCount);
	m_Statistics.HasMotion =
		std::ranges::any_of(items, [](const DrawItem& item) { return item.Shader && item.Shader->HasMotion; });

	// --- to the card ---

	const bool hasOcclusion = effects.Occlusion > 0 && view.Show != RenderShow::Normals && buffers.HasOcclusion();
	Shaders::FrameConstants frame{};
	frame.ClipFromWorld = clipFromWorld;
	frame.WorldFromClip = glm::inverse(clipFromWorld);
	frame.ViewFromWorld = viewFromWorld;
	frame.CameraPosition = eye.Position;
	frame.IsOrthographic = isOrthographic ? 1 : 0;
	frame.CameraForward = forward;
	frame.Near = lens.Near;
	frame.ScreenSize = vec2(size);
	frame.PixelSize = 1.0f / vec2(size);
	frame.ViewScale = 1.0f / vec2(clipFromView[0][0], clipFromView[1][1]);
	frame.Far = farthest * 1.001f;
	frame.SliceScale = grid.SliceScale;
	frame.SliceOffset = grid.SliceOffset;
	frame.SunCount = static_cast<uint32_t>(suns.size());
	frame.ShadowedSun = shadowedSun;
	frame.ShadowDistance = shadowedSun < 0 ? 1 : suns[static_cast<size_t>(shadowedSun)]->ShadowDistance;
	const float turn = day ? 0 : glm::radians(scene.Background.Turn);
	frame.SkyTurnX = vec3(std::cos(turn), 0, -std::sin(turn));
	frame.SkyTurnZ = vec3(std::sin(turn), 0, std::cos(turn));
	frame.SkyLight = day ? day->Dimming : scene.Background.Intensity;
	frame.SkyLastMip = SkyMaps::ReflectionMips - 1;
	frame.Occlusion = hasOcclusion ? effects.Occlusion : 0;
	frame.SunShadowTexel = 1.0f / s_SunShadowSize;
	frame.LampShadowTexel = 1.0f / s_LampShadowSize;
	frame.Show = static_cast<uint32_t>(view.Show);
	frame.AirPerMetre = day && isPicture ? scene.Air->Distance * 0.001f / Shaders::AirVolumeReach : 0;
	frame.Seconds = static_cast<float>(buffers.Seconds);
	frame.Clock = static_cast<float>(view.Clock);
	commands->writeBuffer(parts.Frame, &frame, sizeof(frame));

	std::vector<Shaders::ShadowView> shadowViews;
	for (const ShadowMap& map : maps)
		shadowViews.push_back({ToTexture(map.ClipFromWorld), map.TexelSize, 0, 0, 0});
	std::vector<uint32_t> clusterLights = grid.Lamps;
	for (uint32_t& lamp : clusterLights)
		lamp += frame.SunCount;
	parts.Instances.Write(device, commands, parts.Places.data(), parts.Places.size(), parts.Particles.BodyCount());
	parts.Drawn.Write(device, commands, drawn.data(), drawn.size());
	parts.Lights.Write(device, commands, lights.data(), lights.size());
	parts.Clusters.Write(device, commands, grid.Cells.data(), grid.Cells.size());
	parts.ClusterLights.Write(device, commands, clusterLights.data(), clusterLights.size());
	parts.ShadowViews.Write(device, commands, shadowViews.data(), shadowViews.size());
	parts.Flats.Write(device, commands);

	buffers.Timer.Begin(commands, "Skins");
	parts.MoveSeenSkins(commands);
	buffers.Timer.End(commands);

	// --- shadows ---

	nvrhi::IBindingSet* sceneSet = parts.SceneSet.Get(device, parts.SceneLayout, parts.SceneResources(false));
	nvrhi::IBindingSet* shadowSet = parts.ShadowSet.Get(device, parts.ShadowLayout, parts.SceneResources(true));
	nvrhi::IBindingSet* lightingSet = nullptr;
	const auto maskSet = [&]
	{
		return buffers.MaskDepth.Get(
			device, parts.MaskLayout, nvrhi::BindingSetDesc().addItem(BindingSetItem::Texture_SRV(20, buffers.Depth)));
	};
	const auto draw = [&](DrawPass pass, nvrhi::IFramebuffer* into, std::span<const Batch> batches,
						  const Shaders::ShadowPush* push = nullptr)
	{
		const nvrhi::IGraphicsPipeline* lastPipeline = nullptr;
		const MeshOnCard* lastMesh = nullptr;
		bool wasSkin = false;
		for (const Batch& batch : batches)
		{
			const DrawItem& item = *batch.Item;
			if (item.Particles > 0 && parts.Particles.Emitters() == 0) // There was no memory for them.
				continue;
			const bool isShaded =
				pass == DrawPass::Surface || pass == DrawPass::Transparent || pass == DrawPass::TransparentBack;
			// Of a depth nodes only say something where it has holes.
			const GraphOnCard* shader = isShaded || item.Mode == MaterialMode::Cutout ? item.Shader : nullptr;
			PipelineKey key{pass};
			if (pass != DrawPass::Mask)
				key = {pass, !isShaded && item.Mode == MaterialMode::Cutout, item.IsTwoSided, item.IsMirrored};
			key.Shader = shader ? shader->Number : 0;
			nvrhi::IGraphicsPipeline* pipeline = parts.Pipeline(key, into, shader);
			const bool isSkin = item.Skin >= 0;
			if (pipeline != lastPipeline || item.Mesh != lastMesh || isSkin != wasSkin)
			{
				nvrhi::GraphicsState state;
				state.setPipeline(pipeline).setFramebuffer(into);
				state.addBindingSet(push ? shadowSet : sceneSet).addBindingSet(parts.Assets.Textures());
				if (isShaded)
					state.addBindingSet(lightingSet);
				if (pass == DrawPass::Mask)
					state.addBindingSet(maskSet());
				state.addVertexBuffer(nvrhi::VertexBufferBinding()
						.setBuffer(isSkin ? parts.MovedPositions : item.Mesh->Positions)
						.setSlot(0));
				if (!push || item.Mode == MaterialMode::Cutout)
					state.addVertexBuffer(nvrhi::VertexBufferBinding()
							.setBuffer(isSkin ? parts.MovedAttributes : item.Mesh->Attributes)
							.setSlot(1));
				state.setIndexBuffer(
					nvrhi::IndexBufferBinding().setBuffer(item.Mesh->Indices).setFormat(Format::R32_UINT));
				state.viewport.addViewportAndScissorRect(into->getFramebufferInfo().getViewport());
				commands->setGraphicsState(state);
				if (push)
					commands->setPushConstants(push, sizeof(*push));
				lastPipeline = pipeline;
				lastMesh = item.Mesh;
				wasSkin = isSkin;
			}
			const MeshPart& part = item.Mesh->Parts[item.Part];
			commands->drawIndexed(nvrhi::DrawArguments()
					.setVertexCount(part.IndexCount)
					.setInstanceCount(batch.Count)
					.setStartIndexLocation(part.FirstIndex)
					.setStartVertexLocation(isSkin ? parts.Skins[static_cast<size_t>(item.Skin)].FirstVertex : 0)
					.setStartInstanceLocation(batch.First));
			m_Statistics.DrawCalls++;
			m_Statistics.Triangles += uint64_t(part.IndexCount) / 3 * batch.Count;
		}
	};
	const auto drawFlat = [&](DrawPass pass, nvrhi::IFramebuffer* into, const FlatPainter::Run& run)
	{
		nvrhi::GraphicsState state;
		state.setPipeline(parts.Pipeline({pass}, into)).setFramebuffer(into);
		state.addBindingSet(sceneSet).addBindingSet(parts.Assets.Textures());
		state.addBindingSet(pass == DrawPass::Flat ? lightingSet : maskSet());
		state.addBindingSet(parts.Flats.Resources(device, parts.Assets));
		state.viewport.addViewportAndScissorRect(into->getFramebufferInfo().getViewport());
		commands->setGraphicsState(state);
		commands->draw(nvrhi::DrawArguments().setVertexCount(run.Count * 6).setStartVertexLocation(run.First * 6));
		m_Statistics.DrawCalls++;
		m_Statistics.Triangles += uint64_t(run.Count) * 2;
	};
	const auto drawParticles = [&](const ParticlePainter::Flat& flat)
	{
		if (parts.Particles.Emitters() == 0) // There was no memory for them.
			return;
		nvrhi::GraphicsState state;
		state.setPipeline(parts.Pipeline({DrawPass::Particles}, buffers.SurfaceTarget));
		state.setFramebuffer(buffers.SurfaceTarget);
		state.addBindingSet(sceneSet).addBindingSet(parts.Assets.Textures()).addBindingSet(lightingSet);
		state.addBindingSet(parts.Particles.Resources(parts.Assets, buffers.Distances));
		state.viewport.addViewportAndScissorRect(buffers.SurfaceTarget->getFramebufferInfo().getViewport());
		commands->setGraphicsState(state);
		commands->draw(nvrhi::DrawArguments()
				.setVertexCount(6)
				.setInstanceCount(flat.Count)
				.setStartVertexLocation(flat.Emitter * 6));
		m_Statistics.DrawCalls++;
		m_Statistics.Triangles += uint64_t(flat.Count) * 2;
	};
	const auto lampMaps = static_cast<uint32_t>(maps.size() - s_CascadeCount);
	if (lampMaps > parts.LampTargets.size())
		parts.MakeShadowMaps(parts.LampShadows, parts.LampTargets, s_LampShadowSize,
			std::min((lampMaps + 5) / 6 * 6, s_MostLampShadows));
	const auto drawShadows = [&](size_t map)
	{
		const bool isSun = map < s_CascadeCount;
		const auto slice = static_cast<uint32_t>(isSun ? map : map - s_CascadeCount);
		nvrhi::IFramebuffer* into = (isSun ? parts.SunTargets : parts.LampTargets)[slice];
		commands->clearDepthStencilTexture(
			isSun ? parts.SunShadows : parts.LampShadows, TextureSubresourceSet(0, 1, slice, 1), true, 1, false, 0);
		const Shaders::ShadowPush push{maps[map].ClipFromWorld, eye.Position, frame.Clock};
		draw(isSun ? DrawPass::SunShadow : DrawPass::LampShadow, into, shadowBatches[map], &push);
	};
	// Before the shadows, because particles bounce off what is seen here, and some of them throw shadows.
	std::vector<Batch> solidThings, solidParticles;
	for (const Batch& batch : solid)
		(batch.Item->Particles > 0 ? solidParticles : solidThings).push_back(batch);
	buffers.Timer.Begin(commands, "Prepass");
	commands->clearDepthStencilTexture(buffers.Depth, nvrhi::AllSubresources, true, 0, false, 0);
	commands->clearTextureFloat(buffers.Normals, nvrhi::AllSubresources, nvrhi::Color(0));
	draw(DrawPass::Prepass, buffers.PrepassTarget, solidThings);
	buffers.Timer.End(commands);
	if (parts.Particles.Emitters() > 0)
	{
		buffers.Timer.Begin(commands, "Particles");
		parts.Particles.Simulate(commands, parts.Frame, buffers.Depth, buffers.Normals);
		parts.Particles.Sort(commands, parts.Frame);
		parts.Particles.PlaceBodies(commands, parts.Instances.Get(), static_cast<uint32_t>(parts.Places.size()));
		buffers.Timer.End(commands);
	}
	if (!solidParticles.empty())
	{
		buffers.Timer.Begin(commands, "PrepassParticles");
		draw(DrawPass::Prepass, buffers.PrepassTarget, solidParticles);
		buffers.Timer.End(commands);
	}

	buffers.Timer.Begin(commands, "SunShadows");
	for (size_t map = 0; map < s_CascadeCount && shadowedSun >= 0 && isPicture; map++)
		drawShadows(map);
	buffers.Timer.End(commands);
	buffers.Timer.Begin(commands, "LampShadows");
	for (size_t map = s_CascadeCount; map < maps.size(); map++)
		drawShadows(map);
	buffers.Timer.End(commands);

	// --- occlusion ---

	const uint32_t groupsX = GroupsOf8(size.x), groupsY = GroupsOf8(size.y);
	const auto constants = BindingSetItem::ConstantBuffer(0, parts.Frame);
	const auto makeDistances = [&]
	{
		parts.MakeDistances.Run(commands,
			buffers.MakeDistances.Get(
				parts.MakeDistances, nvrhi::BindingSetDesc()
										 .addItem(constants)
										 .addItem(BindingSetItem::Texture_SRV(0, buffers.Depth))
										 .addItem(Mip(BindingSetItem::Texture_UAV(0, buffers.Distances), 0))),
			groupsX, groupsY);
	};
	if (hasOcclusion)
	{
		buffers.Timer.Begin(commands, "Occlusion");
		makeDistances();
		const auto pushed = BindingSetItem::PushConstants(1, sizeof(Shaders::OcclusionPush));
		Shaders::OcclusionPush push{effects.OcclusionRadius, 0, 0, 0};
		for (uint32_t mip = 1; mip < s_OcclusionMips; mip++)
		{
			push.Mip = mip;
			parts.ShrinkDistances.Run(commands,
				buffers.ShrinkDistances[mip].Get(
					parts.ShrinkDistances, nvrhi::BindingSetDesc()
											   .addItem(pushed)
											   .addItem(Mip(BindingSetItem::Texture_SRV(2, buffers.Distances), mip - 1))
											   .addItem(Mip(BindingSetItem::Texture_UAV(0, buffers.Distances), mip))),
				push, GroupsOf8(size.x >> mip), GroupsOf8(size.y >> mip));
		}
		parts.ComputeOcclusion.Run(commands,
			buffers.ComputeOcclusion.Get(
				parts.ComputeOcclusion, nvrhi::BindingSetDesc()
											.addItem(constants)
											.addItem(pushed)
											.addItem(BindingSetItem::Texture_SRV(1, buffers.Normals))
											.addItem(BindingSetItem::Texture_SRV(2, buffers.Distances))
											.addItem(BindingSetItem::Texture_UAV(1, buffers.NoisyOcclusion))),
			push, groupsX, groupsY);
		parts.BlurOcclusion.Run(commands,
			buffers.BlurOcclusion.Get(
				parts.BlurOcclusion, nvrhi::BindingSetDesc()
										 .addItem(constants)
										 .addItem(BindingSetItem::Texture_SRV(1, buffers.Normals))
										 .addItem(BindingSetItem::Texture_SRV(2, buffers.Distances))
										 .addItem(BindingSetItem::Texture_SRV(3, buffers.NoisyOcclusion))
										 .addItem(BindingSetItem::Texture_UAV(1, buffers.Occlusion))),
			groupsX, groupsY);
		buffers.Timer.End(commands);
	}
	else if (parts.Particles.IsSoft())
		makeDistances();

	// --- light ---

	const bool isAutomatic = effects.AutoExposure && isPicture;
	Shaders::ExposurePush exposure{};
	exposure.Compensation = isPicture ? std::exp2(effects.Exposure) : 1;
	exposure.Darkest = std::exp2(effects.DarkestExposure);
	exposure.Brightest = std::exp2(effects.BrightestExposure);
	exposure.Adaptation = buffers.IsNew ? 1 : 1 - std::exp(-view.Seconds * effects.AdaptationSpeed);
	exposure.IsAutomatic = isAutomatic ? 1 : 0;
	exposure.Size = size;
	const auto exposurePushed = BindingSetItem::PushConstants(0, sizeof(exposure));
	const auto exposureOut = BindingSetItem::StructuredBuffer_UAV(0, buffers.Exposure);
	const auto countsOut = BindingSetItem::StructuredBuffer_UAV(1, buffers.Counts);
	if (buffers.IsNew)
	{
		const Shaders::ExposureState first{1, 1};
		commands->writeBuffer(buffers.Exposure, &first, sizeof(first));
	}
	parts.BeginExposure.Run(commands,
		buffers.BeginExposure.Get(parts.BeginExposure,
			nvrhi::BindingSetDesc().addItem(exposurePushed).addItem(exposureOut).addItem(countsOut)),
		exposure, 1);

	if (day)
	{
		buffers.Timer.Begin(commands, "Haze");
		parts.Air.FillVolume(commands, parts.Frame, buffers.Haze);
		buffers.Timer.End(commands);
	}
	const AirVolume& haze = day && buffers.Haze.Left ? buffers.Haze : parts.Air.NoHaze(commands);
	lightingSet = buffers.Lighting.Get(device, parts.LightingLayout,
		nvrhi::BindingSetDesc()
			.addItem(BindingSetItem::StructuredBuffer_SRV(3, parts.Lights.Get()))
			.addItem(BindingSetItem::StructuredBuffer_SRV(4, parts.Clusters.Get()))
			.addItem(BindingSetItem::StructuredBuffer_SRV(5, parts.ClusterLights.Get()))
			.addItem(BindingSetItem::StructuredBuffer_SRV(6, parts.ShadowViews.Get()))
			.addItem(BindingSetItem::Texture_SRV(7, parts.SunShadows))
			.addItem(BindingSetItem::Texture_SRV(
				8, parts.LampShadows, Format::UNKNOWN, nvrhi::AllSubresources, nvrhi::TextureDimension::Texture2DArray))
			.addItem(BindingSetItem::Texture_SRV(9, buffers.Occlusion))
			.addItem(BindingSetItem::Texture_SRV(10, parts.Sky.Reflection()))
			.addItem(BindingSetItem::Texture_SRV(11, parts.Sky.Diffuse()))
			.addItem(BindingSetItem::Texture_SRV(12, parts.Sky.Table()))
			.addItem(BindingSetItem::StructuredBuffer_SRV(13, buffers.Exposure))
			.addItem(BindingSetItem::Texture_SRV(14, parts.Sky.Picture()))
			.addItem(BindingSetItem::Texture_SRV(15, haze.Light))
			.addItem(BindingSetItem::Texture_SRV(16, haze.Left))
			.addItem(BindingSetItem::Sampler(18, parts.Compare))
			.addItem(BindingSetItem::Sampler(19, parts.Smooth)));
	buffers.Timer.Begin(commands, "Surfaces");
	commands->clearTextureFloat(buffers.Light, nvrhi::AllSubresources, nvrhi::Color(0, 0, 0, 1));
	draw(DrawPass::Surface, buffers.SurfaceTarget, solid);
	buffers.Timer.End(commands);
	if (isPicture && (day || scene.Background.IsVisible))
	{
		buffers.Timer.Begin(commands, "Sky");
		nvrhi::GraphicsState state;
		state.setPipeline(parts.Pipeline(
			{day ? DrawPass::Atmosphere : DrawPass::Background, false, false, false}, buffers.SurfaceTarget));
		state.setFramebuffer(buffers.SurfaceTarget).addBindingSet(sceneSet);
		if (day)
			state.addBindingSet(
				buffers.Atmosphere.Get(device, parts.Air.SkyLayout(), parts.Air.SkyResources(buffers.Exposure)));
		else
			state.addBindingSet(parts.Assets.Textures()).addBindingSet(lightingSet);
		state.viewport.addViewportAndScissorRect(buffers.SurfaceTarget->getFramebufferInfo().getViewport());
		commands->setGraphicsState(state);
		commands->draw(nvrhi::DrawArguments().setVertexCount(3));
		buffers.Timer.End(commands);
	}
	if (isPicture)
	{
		buffers.Timer.Begin(commands, "Transparent");
		for (const FlatPainter::Run& run : parts.Flats.Runs())
		{
			if (run.Other < 0)
			{
				drawFlat(DrawPass::Flat, buffers.SurfaceTarget, run);
				continue;
			}
			const SeeThrough& one = transparent[static_cast<size_t>(run.Other)];
			if (one.Particles)
			{
				drawParticles(*one.Particles);
				continue;
			}
			const Batch& batch = one.Things;
			if (batch.Item->IsTwoSided)
				draw(DrawPass::TransparentBack, buffers.SurfaceTarget, {&batch, 1});
			draw(DrawPass::Transparent, buffers.SurfaceTarget, {&batch, 1});
		}
		buffers.Timer.End(commands);
	}

	// --- from light to a picture ---

	if (isAutomatic)
	{
		buffers.Timer.Begin(commands, "Exposure");
		parts.CountLight.Run(commands,
			buffers.CountLight.Get(parts.CountLight, nvrhi::BindingSetDesc()
														 .addItem(exposurePushed)
														 .addItem(BindingSetItem::Texture_SRV(0, buffers.Light))
														 .addItem(exposureOut)
														 .addItem(countsOut)),
			exposure, groupsX, groupsY);
		parts.ChooseExposure.Run(commands,
			buffers.ChooseExposure.Get(parts.ChooseExposure,
				nvrhi::BindingSetDesc().addItem(exposurePushed).addItem(exposureOut).addItem(countsOut)),
			exposure, 1);
		buffers.Timer.End(commands);
	}
	buffers.IsNew = false;

	const bool hasBloom = effects.Bloom > 0 && isPicture;
	const auto smooth = BindingSetItem::Sampler(0, parts.Smooth);
	if (hasBloom)
	{
		buffers.Timer.Begin(commands, "Bloom");
		const auto pushed = BindingSetItem::PushConstants(0, sizeof(Shaders::BloomPush));
		const uvec2 half = glm::max(size / 2u, uvec2(1));
		const auto sizeOf = [&](uint32_t mip) { return glm::max(half >> mip, uvec2(1)); };
		const uint32_t last = buffers.BloomMips - 1;
		for (uint32_t mip = 0; mip <= last; mip++)
		{
			const uvec2 from = mip == 0 ? size : sizeOf(mip - 1), to = sizeOf(mip);
			const Shaders::BloomPush push{1.0f / vec2(from), to, mip == 0 ? 1u : 0u, 0, 0, 0};
			parts.BloomDown.Run(commands,
				buffers.BloomDownSets[mip].Get(parts.BloomDown,
					nvrhi::BindingSetDesc()
						.addItem(pushed)
						.addItem(mip == 0 ? BindingSetItem::Texture_SRV(0, buffers.Light)
										  : Mip(BindingSetItem::Texture_SRV(0, buffers.BloomDown), mip - 1))
						.addItem(smooth)
						// The smallest is where the way back up begins.
						.addItem(Mip(
							BindingSetItem::Texture_UAV(0, mip == last ? buffers.BloomUp : buffers.BloomDown), mip))),
				push, GroupsOf8(to.x), GroupsOf8(to.y));
		}
		for (uint32_t mip = last; mip-- > 0;)
		{
			const uvec2 from = sizeOf(mip + 1), to = sizeOf(mip);
			const Shaders::BloomPush push{1.0f / vec2(from), to, 0, s_BloomSpread, 0, 0};
			parts.BloomUp.Run(commands,
				buffers.BloomUpSets[mip].Get(
					parts.BloomUp, nvrhi::BindingSetDesc()
									   .addItem(pushed)
									   .addItem(Mip(BindingSetItem::Texture_SRV(0, buffers.BloomUp), mip + 1))
									   .addItem(Mip(BindingSetItem::Texture_SRV(1, buffers.BloomDown), mip))
									   .addItem(smooth)
									   .addItem(Mip(BindingSetItem::Texture_UAV(0, buffers.BloomUp), mip))),
				push, GroupsOf8(to.x), GroupsOf8(to.y));
		}
		buffers.Timer.End(commands);
	}

	buffers.Timer.Begin(commands, "Finish");
	Shaders::FinishPush finish{};
	finish.PixelSize = frame.PixelSize;
	finish.Bloom = hasBloom ? effects.Bloom : 0;
	finish.Tone = static_cast<uint32_t>(isPicture ? effects.Tone : Tonemapper::None);
	finish.IsTargetSrgb = nvrhi::getFormatInfo(info.colorFormats[0]).isSRGB ? 1 : 0;
	finish.Dither = view.Dither ? 1 : 0;
	const auto finishPushed = BindingSetItem::PushConstants(0, sizeof(finish));
	parts.Tone.Run(commands,
		buffers.Tone.Get(parts.Tone, nvrhi::BindingSetDesc()
										 .addItem(finishPushed)
										 .addItem(BindingSetItem::Texture_SRV(0, buffers.Light))
										 .addItem(Mip(BindingSetItem::Texture_SRV(1, buffers.BloomUp), 0))
										 .addItem(BindingSetItem::StructuredBuffer_SRV(2, buffers.Exposure))
										 .addItem(smooth)),
		buffers.TonedTarget, finish);
	const nvrhi::BindingSetDesc last = nvrhi::BindingSetDesc()
										   .addItem(finishPushed)
										   .addItem(BindingSetItem::Texture_SRV(0, buffers.Toned))
										   .addItem(smooth);
	if (effects.AntiAliasing && isPicture)
		parts.SmoothEdges.Run(commands, buffers.SmoothEdges.Get(parts.SmoothEdges, last), target, finish);
	else
		parts.Copy.Run(commands, buffers.Copy.Get(parts.Copy, last), target, finish);
	buffers.Timer.End(commands);

	if (hasInterface)
	{
		buffers.Timer.Begin(commands, "Interface");
		parts.Interface.Draw(commands, target, parts.Assets, view.Dither);
		buffers.Timer.End(commands);
		m_Statistics.InterfaceItems = parts.Interface.Items();
		m_Statistics.DrawCalls += parts.Interface.DrawCalls();
	}

	const RenderOverlay& overlay = view.Overlay;
	const bool hasOutlines = !outlined.empty() || !parts.Flats.Outlined().empty();
	Shaders::OverlayPush push{};
	push.Outline = overlay.OutlineColor;
	push.MainOutline = overlay.MainOutlineColor;
	push.GridColor = overlay.GridColor;
	push.AxisX = overlay.AxisX;
	push.GridStep = overlay.HasGrid ? overlay.GridStep : 0;
	push.AxisZ = overlay.AxisZ;
	push.OutlineWidth = hasOutlines ? overlay.OutlineWidth : 0;
	push.IsTargetSrgb = finish.IsTargetSrgb;
	push.OutlineRun = overlay.OutlineRun;
	push.OutlineTurn = ShareOf(overlay.OutlineClock, s_OutlineTurn);
	push.GlowWidth = overlay.GlowWidth;
	push.Glow = 0.12f + 0.06f * std::cos(2 * std::numbers::pi_v<float> * ShareOf(overlay.OutlineClock, s_GlowPulse));
	const vec4 middle = frame.ClipFromWorld * vec4(overlay.OutlineMiddle, 1);
	push.OutlineMiddle = vec2(size) * 0.5f;
	if (middle.w > 1e-4f) // Behind the eye it would be anywhere.
		push.OutlineMiddle *= vec2(1 + middle.x / middle.w, 1 - middle.y / middle.w);
	const auto overlayFrame = BindingSetItem::ConstantBuffer(0, parts.Frame);
	const auto overlayPushed = BindingSetItem::PushConstants(1, sizeof(push));
	if ((overlay.HasGrid || hasOutlines) && buffers.MakeMask(device))
	{
		buffers.Timer.Begin(commands, "Overlay");
		if (hasOutlines)
		{
			commands->clearTextureFloat(buffers.Mask, nvrhi::AllSubresources, nvrhi::Color(0));
			draw(DrawPass::Mask, buffers.MaskTarget, outlined);
			for (const FlatPainter::Run& run : parts.Flats.Outlined())
				drawFlat(DrawPass::FlatMask, buffers.MaskTarget, run);
		}
		parts.Overlay.Run(commands,
			buffers.Overlay.Get(parts.Overlay, nvrhi::BindingSetDesc()
												   .addItem(overlayFrame)
												   .addItem(overlayPushed)
												   .addItem(BindingSetItem::Texture_SRV(0, buffers.Depth))
												   .addItem(BindingSetItem::Texture_SRV(1, buffers.Mask))),
			target, push);
		buffers.Timer.End(commands);
	}
	const auto drawInWorld =
		[&](const char* name, ScreenPass& pass, CachedBindings& bindings, GrowingBuffer& buffer, const auto& data)
	{
		if (data.empty())
			return;
		buffers.Timer.Begin(commands, name);
		buffer.Write(device, commands, data.data(), data.size());
		pass.Run(commands,
			bindings.Get(pass, nvrhi::BindingSetDesc()
								   .addItem(overlayFrame)
								   .addItem(overlayPushed)
								   .addItem(BindingSetItem::Texture_SRV(0, buffers.Depth))
								   .addItem(BindingSetItem::StructuredBuffer_SRV(1, buffer.Get()))),
			target, push, static_cast<uint32_t>(data.size() * 6));
		buffers.Timer.End(commands);
	};
	parts.FaceData.clear();
	for (const RenderFace& face : overlay.Faces)
	{
		const auto& [a, b, c, d] = face.Corners;
		parts.FaceData.push_back({face.Color, {vec4(a, face.Behind), vec4(b, 0), vec4(c, 0), vec4(d, 0)}});
	}
	parts.LineData.clear();
	for (const RenderLine& line : overlay.Lines)
		parts.LineData.push_back(
			{line.Color, line.From, line.Width > 0 ? line.Width : overlay.LineWidth, line.To, line.Behind});
	drawInWorld("Faces", parts.Faces, buffers.Faces, parts.OverlayFaces, parts.FaceData);
	drawInWorld("Lines", parts.Lines, buffers.Lines, parts.OverlayLines, parts.LineData);
	m_Statistics.Passes = buffers.Timer.Passes();
}

Result<Image> SceneRenderer::Picture(const RenderScene& scene, const RenderView& view, uvec2 size)
{
	nvrhi::IDevice* device = m_Device.Nvrhi();
	const nvrhi::TextureHandle picture = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("Picture")
			.setWidth(size.x)
			.setHeight(size.y)
			.setFormat(Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(ResourceStates::RenderTarget));
	const std::shared_ptr<ViewBuffers> buffers = MakeBuffers();
	if (!picture || !buffers->Resize(device, size))
		return Error{std::format("the graphics card has no memory left for a picture of {} x {}", size.x, size.y)};
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(picture));
	// How bright a scene is only shows once it was drawn; and how exactly depends on that as well.
	const int rounds = scene.Effects.AutoExposure ? 3 : 1;
	for (int i = 0; i < rounds; i++)
	{
		const nvrhi::CommandListHandle commands = device->createCommandList();
		commands->open();
		Render(commands, target, scene, view, *buffers);
		commands->close();
		device->executeCommandList(commands);
	}
	Result<Image> image = m_Device.ReadBack(picture);
	device->runGarbageCollection();
	return image;
}

} // namespace Engine
