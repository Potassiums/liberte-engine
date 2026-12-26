#pragma once
// Moves animators on, and says where their joints are. That follows from the Animator and the assets alone, so the
// renderer and the game can each have a player of their own.
#include "Engine/Animation/Animation.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Animation/GraphPlayer.h"
#include "Engine/Animation/LookAt.h"
#include "Engine/Animation/TwoBoneIK.h"
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/World/Entity.h"

#include <unordered_set>
#include <variant>

namespace Engine
{

class World;

class AnimationPlayer
{
public:
	explicit AnimationPlayer(AssetDatabase& assets)
		: m_Assets(assets)
	{
	}

	// `step` is noted with the events.
	void Advance(Animator& animator, float seconds, uint64_t step);
	// Where each joint is, seen from the animator's entity. Null, and no places: its skeleton cannot be read.
	// `worldFromModel`: where the entity is, for a graph that has joints look or reach to a place in the world.
	std::shared_ptr<const Skeleton> PlaceJoints(
		const Animator& animator, std::vector<mat4>& places, const mat4& worldFromModel = mat4(1.0f));

	// How long a round of the motion takes at its Speed of 1, as it is blended now. 0: it has no clip that can be read.
	float SecondsOf(const Animator& animator, const Motion& motion);

	// The entity whose Animator an entity with a JointAttachment is to hang on. None: there is none that is possible.
	Entity AnimatorOf(const World& world, Entity attached);
	// Which joint of that skeleton the entity with a JointAttachment names. -1: none.
	int JointOf(const World& world, Entity attached, const Skeleton& skeleton);

	// All animators of a world, and what hangs on their joints.
	void Advance(World& world, float seconds, uint64_t step);
	// Where the joint is that the entity hangs on, seen from the entity with the Animator, which is returned as well.
	// None: it hangs on nothing that is there.
	Entity FindJoint(const World& world, Entity attached, mat4& place);

private:
	struct BoundClip
	{
		std::shared_ptr<const Animation> Clip; // Null: it cannot be read.
		std::vector<int> Tracks;               // For each joint of the skeleton.
	};
	struct Mix // The one or two clips of a motion that are played.
	{
		const BoundClip* First = nullptr;
		const BoundClip* Second = nullptr;
		float Share = 0; // Of the second.
		float Seconds = 0;
	};
	struct Layer // All that is played at the same time. The weights add up to 1.
	{
		const BoundClip* Clip = nullptr; // Null: as the skeleton rests.
		float Seconds = 0;
		float Weight = 0;
		int Aim = -1; // In m_Aims: it is mixed before that one turns its joint. -1: with all that is left in the end.
	};
	struct Aim
	{
		std::variant<JointAim, LimbReach> How; // Its places and rotations still in the world.
		const std::vector<GraphShare>* Into = nullptr;
	};
	struct Sum // Of what is mixed, before joints of it are turned.
	{
		std::vector<Placement> Pose;
		float Weight = 0;
	};
	struct ClipKey
	{
		AssetId Clip;
		AssetId Skeleton;
		bool operator==(const ClipKey&) const = default;
	};
	struct HashKey
	{
		size_t operator()(const ClipKey& key) const { return key.Clip.Value * 31 + key.Skeleton.Value; }
	};

	void DropWhatChanged();
	void SayOnce(const std::string& message);
	const std::shared_ptr<const Skeleton>& GetSkeleton(AssetId id);
	const BoundClip& GetClip(AssetId clip, AssetId skeleton);
	Mix MixOf(const Animator& animator, const Motion& motion);
	float FirstPhase(const Animator& animator, const Motion& motion);
	std::shared_ptr<const GraphProgram> GetGraph(AssetId id); // Null: it cannot be read.
	void AdvanceGraph(Animator& animator, float seconds, uint64_t step);
	void FindLayers(const Animator& animator);
	void FindLayersOfGraph(const Animator& animator);
	void FindAims(const Animator& animator, const GraphPlay& play);
	std::variant<JointAim, LimbReach> HowOf(
		const GraphAimPlay& aim, const GraphProgram::Node* node, const Skeleton* skeleton);
	Placement SampleOf(const Layer& layer, const SkeletonJoint& joint, size_t number) const;
	// With m_Aims: mixes and turns, one after the other, and leaves in m_Sums[0] how all joints stand.
	void FindPose(const Skeleton& skeleton, const mat4& worldFromModel);
	Placement PlaceOfJoint(const SkeletonJoint& joint, size_t number) const; // Relative to its parent.
	mat4 PlaceInModel(const Skeleton& skeleton, int joint) const;            // Only moves those that lead there.

	AssetDatabase& m_Assets;
	uint64_t m_Revision = 0;
	std::unordered_map<AssetId, std::shared_ptr<const Skeleton>> m_Skeletons;
	std::unordered_map<ClipKey, BoundClip, HashKey> m_Clips;
	std::unordered_map<AssetId, std::shared_ptr<const GraphProgram>> m_Graphs;
	GraphPlayer m_GraphPlayer;
	GraphPlay m_BeforeTheGame;
	std::unordered_set<std::string> m_Said;
	std::vector<Layer> m_Layers; // Of the animator that is being looked at. Kept for its memory.
	std::vector<Aim> m_Aims;     // As GraphPlay::Aims. Mostly there are none, and each joint can be asked for alone.
	std::vector<Sum> m_Sums;     // What is mixed for no aim, then for each of them.
};

// As WorldMatrix, but what hangs on a joint is where the joint is, also in a scene that is not played. With
// SkipRotation that is its position only.
mat4 WorldMatrix(const World& world, Entity entity, AnimationPlayer& player);

} // namespace Engine
