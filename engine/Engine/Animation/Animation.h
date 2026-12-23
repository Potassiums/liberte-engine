#pragma once
// A clip as it is played: for each joint its place over time. How one is edited is another matter: AnimationCurves.h.
#include "Engine/Animation/Skeleton.h"

namespace Engine
{

// From each key straight to the next, before the first and after the last it stands still. Two keys at the same time:
// it jumps there, and has the later one's value at that time.
template <class T>
struct AnimationChannel
{
	std::vector<float> Times; // In seconds.
	std::vector<T> Values;
	float Rate = 0; // Keys in a second when all are equally far apart, so that none has to be searched. 0: they aren't.

	bool IsEmpty() const { return Times.empty(); }
	// Once it is filled: finds the rate, and lets go of keys that say nothing.
	void Finish();
	T At(float seconds) const; // It must not be empty.
};

struct AnimationTrack
{
	std::string Joint;
	Placement
		Rest; // How the joint stands in the file the clip came with: what its curves are counted from in the editor.
	AnimationChannel<vec3> Position; // An empty one leaves the joint as it stands in its skeleton.
	AnimationChannel<quat> Rotation;
	AnimationChannel<vec3> Scale;
};

struct AnimationEvent
{
	float Seconds = 0;
	std::string Name;
};

struct Animation
{
	static constexpr const char* s_AssetKind = "Animation";
	float Seconds = 0;
	std::vector<AnimationTrack> Tracks;
	std::vector<AnimationEvent> Events; // In the order in which they come.
	AssetId Skeleton;                   // It was made for this one.
};

// Which track moves each joint of a skeleton; -1: none.
std::vector<int> BindTracks(const Animation& animation, const Skeleton& skeleton);
// `tracks` as from BindTracks, `pose` with a place for each joint.
void Sample(
	const Animation& animation, const Skeleton& skeleton, std::span<const int> tracks, float seconds, Pose& pose);

} // namespace Engine
