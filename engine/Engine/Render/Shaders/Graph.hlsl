// Draws things with the nodes of a shader. It is not compiled with the engine but in the editor, once for each shader
// of a project: Written.hlsli is the code that was written from its nodes.
#include "ShownSurface.hlsli"
#include "Graph.hlsli"
#include "Written.hlsli"

[[vk::push_constant]] ConstantBuffer<ShadowPush> g_Push;
Texture2D<float> g_SceneDepth : register(t20, space2);

ShaderPoint SeenPoint(GraphDrawn input, bool isFront)
{
	const float3 toEye = g_Frame.CameraPosition - input.World;
	return PointOf(input, isFront, g_Frame.IsOrthographic ? -g_Frame.CameraForward : normalize(toEye), length(toEye),
		g_Frame.Clock);
}

void CutOutBy(ShaderPoint at)
{
	Surface surface = PlainSurface(at);
	FillSurface(at, surface);
	if (surface.Opacity < at.Material.CutoutLevel)
		discard;
}

float4 SurfacePixel(GraphDrawn input, bool isFront : SV_IsFrontFace) : SV_Target
{
	const ShaderPoint at = SeenPoint(input, isFront);
	Surface surface = PlainSurface(at);
	FillSurface(at, surface);
	surface.Roughness = RoughnessAcrossPixel(surface);
	return ShowSurface(surface, at.Material, input.World, input.Position.xy);
}

// --- of a material that is cut out ---

float2 PrepassPixel(GraphDrawn input, bool isFront : SV_IsFrontFace) : SV_Target
{
	const ShaderPoint at = SeenPoint(input, isFront);
	CutOutBy(at);
	return PackNormal(at.Normal);
}

void ShadowPixel(GraphDrawn input, bool isFront : SV_IsFrontFace)
{
	const float3 toEye = g_Push.Eye - input.World;
	CutOutBy(PointOf(input, isFront, normalize(toEye), length(toEye), g_Push.Clock));
}

float2 MaskPixel(GraphDrawn input, bool isFront : SV_IsFrontFace) : SV_Target // As the one in Overlay.hlsl.
{
	CutOutBy(SeenPoint(input, isFront));
	const bool isSeen = input.Position.z >= g_SceneDepth.Load(int3(input.Position.xy, 0)) * 0.999;
	return float2(g_Instances[input.Instance].Outline * 0.5, isSeen ? 1 : 0);
}
