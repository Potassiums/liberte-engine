// Brings the corners of things to the shaders that are made of nodes. Those are compiled in the editor, these here with
// the engine.
#include "Graph.hlsli"

[[vk::push_constant]] ConstantBuffer<ShadowPush> g_Push;

GraphDrawn PlaceIt(VertexInput input, uint index)
{
	const Instance instance = g_Instances[index];
	const MaterialData material = g_Materials[instance.Material];
	GraphDrawn output;
	output.Position = 0;
	output.World = ToWorld(instance, input.Position);
	output.Object = input.Position;
	output.Normal = normalize(TurnNormalToWorld(instance, input.Normal.xyz));
	output.Tangent.xyz = normalize(TurnToWorld(instance, input.Tangent.xyz));
	const bool isMirrored = dot(instance.WorldRow0.xyz, cross(instance.WorldRow1.xyz, instance.WorldRow2.xyz)) < 0;
	output.Tangent.w = (input.Tangent.w < 0) != isMirrored ? -1 : 1;
	output.Uv = PlaceUv(material, input.Uv);
	output.SecondUv = PlaceUv(material, input.SecondUv);
	output.Color = input.Color * TintOf(instance);
	output.Instance = index;
	return output;
}

GraphDrawn CameraVertex(VertexInput input, uint index : SV_InstanceID)
{
	GraphDrawn output = PlaceIt(input, g_Drawn[index]);
	// Just as in the prepass, or the depths would not be equal.
	output.Position = mul(g_Frame.ClipFromWorld, float4(ToWorld(g_Instances[g_Drawn[index]], input.Position), 1));
	return output;
}

GraphDrawn ShadowVertex(VertexInput input, uint index : SV_InstanceID)
{
	GraphDrawn output = PlaceIt(input, g_Drawn[index]);
	output.Position = mul(g_Push.ClipFromWorld, float4(ToWorld(g_Instances[g_Drawn[index]], input.Position), 1));
	return output;
}
