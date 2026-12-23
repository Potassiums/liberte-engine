#include "Engine/Animation/Animation.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <unordered_map>

namespace Engine
{

static vec3 Mix(const vec3& a, const vec3& b, float share)
{
	return glm::mix(a, b, share);
}
static quat Mix(const quat& a, const quat& b, float share)
{
	return MixRotations(a, b, share);
}

template <class T>
void AnimationChannel<T>::Finish()
{
	assert(Times.size() == Values.size());
	Rate = 0;
	if (Times.empty())
		return;
	if (std::ranges::all_of(Values, [&](const T& value) { return value == Values[0]; }))
	{
		Times.resize(1);
		Values.resize(1);
		return;
	}
	const float step = (Times.back() - Times.front()) / static_cast<float>(Times.size() - 1);
	bool isEven = step > 0;
	for (size_t i = 0; i < Times.size() && isEven; i++)
		isEven = std::abs(Times[i] - (Times[0] + step * static_cast<float>(i))) < step * 0.1f;
	Rate = isEven ? 1 / step : 0;
}

template <class T>
T AnimationChannel<T>::At(float seconds) const
{
	const size_t last = Times.size() - 1;
	if (seconds >= Times[last])
		return Values[last];
	if (!(seconds >= Times[0]))
		return Values[0];
	size_t next = 0; // The first that comes after.
	if (Rate > 0)
	{
		next = std::min(static_cast<size_t>((seconds - Times[0]) * Rate) + 1, last);
		while (Times[next] <= seconds)
			next++;
		while (Times[next - 1] > seconds)
			next--;
	}
	else
		next = static_cast<size_t>(std::ranges::upper_bound(Times, seconds) - Times.begin());
	const float from = Times[next - 1];
	return Mix(Values[next - 1], Values[next], (seconds - from) / (Times[next] - from));
}

template struct AnimationChannel<vec3>;
template struct AnimationChannel<quat>;

std::vector<int> BindTracks(const Animation& animation, const Skeleton& skeleton)
{
	std::unordered_map<std::string_view, int> byName;
	for (size_t i = 0; i < animation.Tracks.size(); i++)
		byName.emplace(animation.Tracks[i].Joint, static_cast<int>(i));
	std::vector<int> tracks;
	for (const SkeletonJoint& joint : skeleton.Joints)
	{
		const auto found = byName.find(joint.Name);
		tracks.push_back(found == byName.end() ? -1 : found->second);
	}
	return tracks;
}

void Sample(
	const Animation& animation, const Skeleton& skeleton, std::span<const int> tracks, float seconds, Pose& pose)
{
	assert(tracks.size() == skeleton.Joints.size() && pose.size() == tracks.size());
	for (size_t i = 0; i < tracks.size(); i++)
	{
		pose[i] = skeleton.Joints[i].Rest;
		if (tracks[i] < 0)
			continue;
		const AnimationTrack& track = animation.Tracks[static_cast<size_t>(tracks[i])];
		if (!track.Position.IsEmpty())
			pose[i].Position = track.Position.At(seconds);
		if (!track.Rotation.IsEmpty())
			pose[i].Rotation = track.Rotation.At(seconds);
		if (!track.Scale.IsEmpty())
			pose[i].Scale = track.Scale.At(seconds);
	}
}

} // namespace Engine
