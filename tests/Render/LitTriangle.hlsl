struct Constants
{
	float4x4 ToClip;
	float3 TowardLight;
	float Ambient;
	float3 LightColor;
	float Unused;
};
ConstantBuffer<Constants> g_Constants : register(b0);

struct VertexInput
{
	float3 Position : POSITION;
	float3 Normal : NORMAL;
	float3 Color : COLOR;
};

struct Interpolated
{
	float4 Position : SV_Position;
	float3 Normal : NORMAL;
	float3 Color : COLOR;
};

Interpolated VertexMain(VertexInput input)
{
	Interpolated output;
	output.Position = mul(g_Constants.ToClip, float4(input.Position, 1));
	output.Normal = input.Normal;
	output.Color = input.Color;
	return output;
}

float4 PixelMain(Interpolated input) : SV_Target
{
	const float facing = saturate(dot(normalize(input.Normal), g_Constants.TowardLight));
	return float4(input.Color * (g_Constants.Ambient + facing * g_Constants.LightColor), 1);
}
