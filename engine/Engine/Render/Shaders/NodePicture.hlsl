// What comes out of a single node, on an upright square that is a metre wide and seen from straight ahead: the small
// picture under it in the editor. As Graph.hlsl it is only compiled there.
#include "Graph.hlsli"
#include "Written.hlsli"

[[vk::push_constant]] ConstantBuffer<NodePicturePush> g_Push;

float4 PicturePixel(float4 position : SV_Position) : SV_Target
{
	ShaderPoint at;
	at.Uv = at.SecondUv = (position.xy - g_Push.Corner) / g_Push.Size;
	at.World = at.Object = float3(at.Uv.x - 0.5, 0.5 - at.Uv.y, 0);
	at.Origin = 0;
	at.Color = 1;
	at.Normal = float3(0, 0, 1);
	at.Tangent = float4(1, 0, 0, 1);
	at.ToEye = float3(0, 0, 1);
	at.Distance = 1;
	at.Seconds = g_Push.Clock;
	at.IsFront = true;
	at.Material = g_Materials[g_Push.Material];
	at.FirstValue = g_Push.FirstValue;
	Surface surface = PlainSurface(at);
	FillSurface(at, surface);
	return float4(ToSrgb(saturate(surface.Color)), 1);
}
