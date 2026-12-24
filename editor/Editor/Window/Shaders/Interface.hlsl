// Draws the editor's interface: triangles with a colour and a texture, in the numbers of the screen, not of light.
struct InterfacePush
{
	float2 Scale; // From points to the picture's -1 to 1.
	float2 Move;
};
[[vk::push_constant]] ConstantBuffer<InterfacePush> g_Push;
Texture2D g_Picture : register(t0);
SamplerState g_Filter : register(s0);

struct Corner
{
	float4 Position : SV_Position;
	float2 Uv : TEXCOORD;
	float4 Color : COLOR;
};

Corner VertexMain(float2 position : POSITION, float2 uv : TEXCOORD, float4 color : COLOR)
{
	Corner corner;
	corner.Position = float4(position * g_Push.Scale + g_Push.Move, 0, 1);
	corner.Uv = uv;
	corner.Color = color;
	return corner;
}

float4 PixelMain(Corner corner) : SV_Target
{
	return corner.Color * g_Picture.Sample(g_Filter, corner.Uv);
}
