#pragma once
// Thin clouds, 9 km up: streaks of ice drawn out by the wind.
#include "Air.hlsli"
#include "Common.hlsli"

struct CloudCover
{
	float3 Light; // That they add.
	float Veil;	  // How dense they are, 0 to 1.
};

// `through`: how much light comes from there through the air before them, where nearly all haze is.
// `blur`: how many steps smaller the picture of the noise is that is read.
CloudCover CloudsIn(
	SkyMoment moment, Texture2D<float4> noise, SamplerState wrap, float3 direction, float3 through, float blur)
{
	CloudCover cover;
	cover.Light = 0;
	cover.Veil = 0;
	if (moment.Clouds <= 0.001 || direction.y <= 0.01)
		return cover;
	const float2 at = direction.xz / (direction.y + 0.12); // The layer bends down to the horizon.
	float2 along = float2(at.x * 0.84 + at.y * 0.54, -at.x * 0.54 + at.y * 0.84); // The way the wind goes.
	along.x += moment.CloudDrift;
	const float mip = blur + saturate(0.6 - direction.y) * 2;
	const float3 bend = noise.SampleLevel(wrap, along * 0.045, 0).xyz;
	const float2 place = along * float2(0.06, 0.24) + (bend.xy - 0.5) * 0.30;
	const float wide = noise.SampleLevel(wrap, place, mip).x;
	const float middle = noise.SampleLevel(wrap, place * float2(2.7, 3.4) + bend.zx, mip).y;
	const float fine = noise.SampleLevel(wrap, place * float2(9, 13), mip + 1).x;
	const float streaks = wide * 0.55 + middle * 0.30 + fine * 0.15 + 0.25 * (bend.z - 0.5);
	const float much = moment.Clouds;
	cover.Veil = smoothstep(0.66 - 0.36 * much, 1.02 - 0.20 * much, streaks) * (0.25 + 0.6 * much) * min(1, 10 * much) *
				 smoothstep(0.01, 0.16, direction.y);
	const float cosine = dot(direction, moment.ToSun.y > -0.08 ? moment.ToSun : moment.ToMoon);
	cover.Light =
		through * moment.CloudLight * (0.24 + 1.55 * HazePhase(cosine, 0.72)) * (0.75 + 0.5 * middle) * cover.Veil;
	return cover;
}

// How much of the sky is seen in a direction; the rest is the ground beyond the scene, which fades into it.
float BlendAtHorizon(float up)
{
	return exp(min(up, 0) * 12);
}
