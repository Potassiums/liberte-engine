#pragma once

// The direction to a place on a side of a cube, in the order and orientation every graphics card uses.
float3 DirectionOf(uint3 at, uint size)
{
	const float2 uv = (at.xy + 0.5) / size * 2 - 1;
	switch (at.z)
	{
	case 0:
		return normalize(float3(1, -uv.y, -uv.x));
	case 1:
		return normalize(float3(-1, -uv.y, uv.x));
	case 2:
		return normalize(float3(uv.x, 1, uv.y));
	case 3:
		return normalize(float3(uv.x, -1, -uv.y));
	case 4:
		return normalize(float3(uv.x, -uv.y, 1));
	default:
		return normalize(float3(-uv.x, -uv.y, -1));
	}
}
