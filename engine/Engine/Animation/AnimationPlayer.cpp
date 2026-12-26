#include "Engine/Animation/AnimationPlayer.h"

#include "Engine/Animation/GraphNodes.h"
#include "Engine/Animation/MotionEvents.h"
#include "Engine/Core/Log.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine
{

// Of motions that are faded into each other. When more are asked for within one fade, the oldest is let go.
static constexpr size_t s_MostTracks = 4;

void AnimationPlayer::DropWhatChanged()
{
	if (m_Revision == m_Assets.Revision())
		return;
	m_Revision = m_Assets.Revision();
	m_Skeletons.clear();
	m_Clips.clear();
	m_Graphs.clear();
	m_Said.clear();
}

void AnimationPlayer::SayOnce(const std::string& message)
{
	if (m_Said.insert(message).second)
		Log::Warning("Animation", "{}", message);
}

const std::shared_ptr<const Skeleton>& AnimationPlayer::GetSkeleton(AssetId id)
{
	const auto [found, isNew] = m_Skeletons.try_emplace(id);
	if (isNew && id)
	{
		if (const auto skeleton = m_Assets.Load<Skeleton>(id))
			found->second = *skeleton;
		else
			SayOnce(skeleton.GetError().Describe());
	}
	return found->second;
}

const AnimationPlayer::BoundClip& AnimationPlayer::GetClip(AssetId clip, AssetId skeletonId)
{
	const auto [found, isNew] = m_Clips.try_emplace({clip, skeletonId});
	const std::shared_ptr<const Skeleton> skeleton = isNew && clip ? GetSkeleton(skeletonId) : nullptr;
	if (!skeleton)
		return found->second;
	const auto loaded = m_Assets.Load<Animation>(clip);
	if (!loaded)
	{
		SayOnce(loaded.GetError().Describe());
		return found->second;
	}
	found->second = {*loaded, BindTracks(**loaded, *skeleton)};
	if (!(*loaded)->Tracks.empty() && std::ranges::all_of(found->second.Tracks, [](int track) { return track < 0; }))
		SayOnce(std::format("The animation '{}' moves none of the joints of a skeleton it is played on: it was made "
							"for one whose joints have other names",
			m_Assets.Find(clip)->Name));
	return found->second;
}

AnimationPlayer::Mix AnimationPlayer::MixOf(const Animator& animator, const Motion& motion)
{
	const MotionClip *below = nullptr, *above = nullptr;
	for (const MotionClip& clip : motion.Clips)
	{
		if (clip.At <= motion.Blend && (!below || clip.At > below->At))
			below = &clip;
		if (clip.At >= motion.Blend && (!above || clip.At < above->At))
			above = &clip;
	}
	if (!below && !above)
		return {};
	Mix mix;
	const auto secondsOf = [](const BoundClip* clip) { return clip->Clip ? clip->Clip->Seconds : 0.0f; };
	mix.First = &GetClip((below ? below : above)->Clip, animator.Skeleton);
	mix.Seconds = secondsOf(mix.First);
	if (below && above && above->At > below->At)
	{
		mix.Second = &GetClip(above->Clip, animator.Skeleton);
		mix.Share = (motion.Blend - below->At) / (above->At - below->At);
		mix.Seconds = glm::mix(mix.Seconds, secondsOf(mix.Second), mix.Share);
	}
	return mix;
}

float AnimationPlayer::SecondsOf(const Animator& animator, const Motion& motion)
{
	DropWhatChanged();
	return MixOf(animator, motion).Seconds;
}

float AnimationPlayer::FirstPhase(const Animator& animator, const Motion& motion)
{
	const float seconds = MixOf(animator, motion).Seconds;
	const float phase = seconds > 0 ? animator.Start * motion.Speed / seconds : 0;
	return motion.Loops ? phase - std::floor(phase) : std::min(phase, 1.0f);
}

void AnimationPlayer::Advance(Animator& animator, float seconds, uint64_t step)
{
	DropWhatChanged();
	if (animator.Graph)
		return AdvanceGraph(animator, seconds, step);
	const Motion* asked = animator.Find(animator.Playing);
	if (!asked)
	{
		if (!animator.Playing.empty())
			SayOnce(std::format("An Animator is to play '{}', but has no motion of that name", animator.Playing));
		animator.Tracks.clear();
		return;
	}
	std::vector<MotionTrack>& tracks = animator.Tracks;
	std::erase_if(tracks, [&](const MotionTrack& track) { return !animator.Find(track.Name); });
	if (tracks.empty())
	{
		// All of them are read when it begins: later the game would stand still for that.
		for (const Motion& motion : animator.Motions)
			for (const MotionClip& clip : motion.Clips)
				GetClip(clip.Clip, animator.Skeleton);
		tracks.push_back({asked->Name, FirstPhase(animator, *asked), 1});
	}
	else if (tracks.back().Name != asked->Name)
	{
		// One that is still fading out goes on where it is.
		const auto before = std::ranges::find(tracks, asked->Name, &MotionTrack::Name);
		const float phase = asked->Loops && before != tracks.end() ? before->Phase : 0.0f;
		tracks.push_back({asked->Name, phase, 0});
	}

	for (size_t i = 0; i < tracks.size(); i++)
	{
		MotionTrack& track = tracks[i];
		const Motion& motion = *animator.Find(track.Name);
		const Mix mix = MixOf(animator, motion);
		const float go = mix.Seconds > 0 ? seconds * animator.Speed * motion.Speed / mix.Seconds
						 : motion.Loops  ? 0.0f
										 : 1.0f;
		const float to = motion.Loops ? track.Phase + go : std::min(track.Phase + go, 1.0f);
		const BoundClip* heaviest = mix.Share > 0.5f ? mix.Second : mix.First;
		if (i + 1 == tracks.size() && heaviest && heaviest->Clip)
			TellEvents(animator, motion.Name, *heaviest->Clip, track.Phase, to, motion.Loops, step);
		track.Phase = motion.Loops ? to - std::floor(to) : to;
		track.Faded = animator.FadeSeconds > 0 ? std::min(track.Faded + seconds / animator.FadeSeconds, 1.0f) : 1.0f;
	}
	if (tracks.back().Faded >= 1)
		tracks.erase(tracks.begin(), tracks.end() - 1);
	else if (tracks.size() > s_MostTracks)
		tracks.erase(tracks.begin());
	if (!asked->Loops && tracks.back().Phase >= 1 && animator.Find(asked->Next))
		animator.Playing = std::string(asked->Next);
}

std::shared_ptr<const GraphProgram> AnimationPlayer::GetGraph(AssetId id)
{
	const auto [found, isNew] = m_Graphs.try_emplace(id);
	if (isNew)
	{
		if (const auto graph = m_Assets.Load<AnimationGraph>(id))
		{
			auto program = std::make_shared<GraphProgram>(*graph);
			for (GraphProgram::Node& node : program->Nodes)
				if (const AssetEntry* clip = node.Clip ? m_Assets.Find(node.Clip) : nullptr)
					node.ClipName = clip->Name;
			found->second = std::move(program);
		}
		else
			SayOnce(graph.GetError().Describe());
	}
	return found->second;
}

void AnimationPlayer::AdvanceGraph(Animator& animator, float seconds, uint64_t step)
{
	animator.Tracks.clear();
	const std::shared_ptr<const GraphProgram> program = GetGraph(animator.Graph);
	if (!program)
	{
		animator.InGraph = {};
		return;
	}
	const auto findClip = [&](AssetId clip) { return GetClip(clip, animator.Skeleton).Clip.get(); };
	if (!animator.InGraph.HasBegun)
	{
		// All of them are read when it begins: later the game would stand still for that.
		for (const GraphProgram::Node& node : program->Nodes)
			if (node.Clip)
				findClip(node.Clip);
		const AssetEntry* entry = m_Assets.Find(animator.Graph);
		const std::string name = entry ? entry->Name : animator.Graph.ToText();
		for (const GraphProblem& problem : ProblemsOf(*program->Source))
			SayOnce(std::format("In the animation graph '{}', {}: {}", name, problem.Id, problem.Message));
		for (const AnimatorParameter& each : animator.Parameters)
			if (const GraphParameter* parameter = program->Source->FindParameter(each.Name); !parameter)
				SayOnce(std::format("An Animator sets '{}', but its animation graph '{}' has no parameter of that name",
					each.Name, name));
			else if (parameter->Kind == ParameterKind::Quat && std::abs(glm::length(each.AsVec4()) - 1) > 0.01f)
				SayOnce(
					std::format("An Animator sets '{}' to {}, {}, {}, {}, which is no rotation: a Quat is x, y, z and "
								"w of the length 1, as in 0, 0.7071, 0, 0.7071 for 90 degrees to the left",
						each.Name, each.Value, each.Y, each.Z, each.W));
	}
	m_GraphPlayer.Advance(*program, animator, seconds, step, findClip);
}

void AnimationPlayer::FindAims(const Animator& animator, const GraphPlay& play)
{
	const std::shared_ptr<const Skeleton> skeleton = GetSkeleton(animator.Skeleton);
	const std::shared_ptr<const GraphProgram> program = GetGraph(animator.Graph);
	for (const GraphAimPlay& each : play.Aims)
	{
		// One that was still fading out may be gone from the graph by now.
		const auto node = program ? std::ranges::find(program->Source->Nodes, each.Node, &GraphNode::Id)
								  : std::vector<GraphNode>::const_iterator();
		const bool isThere = program && node != program->Source->Nodes.end();
		m_Aims.push_back(
			{HowOf(each,
				 isThere ? &program->Nodes[static_cast<size_t>(node - program->Source->Nodes.begin())] : nullptr,
				 skeleton.get()),
				&each.Into});
	}
}

// Without its node, its joint or a skeleton it is one that does nothing.
std::variant<JointAim, LimbReach> AnimationPlayer::HowOf(
	const GraphAimPlay& aim, const GraphProgram::Node* node, const Skeleton* skeleton)
{
	if (!node || !skeleton || node->Joint.empty())
		return JointAim();
	const int joint = skeleton->Find(node->Joint);
	const bool isLimb = node->Kind == GraphNodeKind::TwoBoneIK;
	if (joint < 0)
		SayOnce(std::format("A {} of an animation graph is to turn the joint '{}', which the skeleton it is played on "
							"has not",
			InfoOf(node->Kind).Title, node->Joint));
	if (!isLimb)
		return JointAim{
			.Joint = joint, .Axis = node->Axis, .Up = node->Up, .Target = aim.Target, .Strength = aim.Strength};
	LimbReach reach{.Target = aim.Target,
		.Turn = aim.Turn,
		.Pole = aim.Pole,
		.PositionWeight = aim.Strength,
		.RotationWeight = aim.TurnStrength};
	if (const std::optional<std::array<int, 3>> limb = joint < 0 ? std::nullopt : LimbFrom(*skeleton, joint))
		reach.Joints = *limb;
	else if (joint >= 0)
		SayOnce(
			std::format("A {} of an animation graph is to begin at the joint '{}', which has no two joints below it, "
						"one after the other: it takes the first of three, such as a thigh with its calf and foot",
				InfoOf(node->Kind).Title, node->Joint));
	return reach;
}

void AnimationPlayer::FindLayersOfGraph(const Animator& animator)
{
	const GraphPlay* play = &animator.InGraph;
	if (!play->HasBegun)
	{
		m_BeforeTheGame = {};
		play = &m_BeforeTheGame;
		if (const std::shared_ptr<const GraphProgram> program = GetGraph(animator.Graph))
			m_GraphPlayer.Begin(*program, animator, m_BeforeTheGame,
				[&](AssetId clip) { return GetClip(clip, animator.Skeleton).Clip.get(); });
	}
	for (const GraphClipPlay& each : play->Clips)
	{
		const BoundClip* clip = each.Clip ? &GetClip(each.Clip, animator.Skeleton) : nullptr;
		m_Layers.push_back({clip && clip->Clip ? clip : nullptr, each.Seconds, each.Weight, each.Aim});
	}
	if (!play->Aims.empty())
		FindAims(animator, *play);
	if (m_Layers.empty())
		m_Layers.push_back({nullptr, 0, 1});
}

void AnimationPlayer::FindLayers(const Animator& animator)
{
	m_Layers.clear();
	m_Aims.clear();
	if (animator.Graph)
		return FindLayersOfGraph(animator);
	const auto add = [&](const MotionTrack& track, float weight)
	{
		const Motion* motion = animator.Find(track.Name);
		const Mix mix = motion ? MixOf(animator, *motion) : Mix();
		const auto addClip = [&](const BoundClip* clip, float share)
		{
			const bool isThere = clip && clip->Clip;
			if (share > 0)
				m_Layers.push_back({isThere ? clip : nullptr, isThere ? track.Phase * clip->Clip->Seconds : 0, share});
		};
		addClip(mix.First, weight * (1 - mix.Share));
		addClip(mix.Second, weight * mix.Share);
	};
	if (animator.Tracks.empty())
	{
		const Motion* first = animator.Find(animator.Playing);
		add({animator.Playing, first ? FirstPhase(animator, *first) : 0, 1}, 1);
	}
	float left = 1; // For those below: each covers as much of them as it has come in.
	for (size_t i = animator.Tracks.size(); i-- > 0;)
	{
		const float faded = animator.Tracks[i].Faded;
		const float share = i == 0 ? 1 : faded * faded * (3 - 2 * faded); // Begins and ends softly.
		add(animator.Tracks[i], left * share);
		left *= 1 - share;
	}
}

namespace
{

constexpr Placement s_Nothing{vec3(0), quat(0, 0, 0, 0), vec3(0)};

void AddTo(Placement& sum, const Placement& place, float weight)
{
	sum.Position += place.Position * weight;
	sum.Scale += place.Scale * weight;
	// A rotation and its negative are the same: the one is taken that is nearer to the others.
	const bool isNear = glm::dot(sum.Rotation, place.Rotation) >= 0;
	sum.Rotation += place.Rotation * (isNear ? weight : -weight);
}

void Settle(Placement& sum, const SkeletonJoint& joint)
{
	const float length = glm::length(sum.Rotation);
	sum.Rotation = length > 1e-4f ? sum.Rotation / length : joint.Rest.Rotation;
}

} // namespace

void AnimationPlayer::FindPose(const Skeleton& skeleton, const mat4& worldFromModel)
{
	const size_t count = skeleton.Joints.size();
	m_Sums.resize(std::max(m_Sums.size(), m_Aims.size() + 1)); // Those that are not needed keep their memory.
	for (size_t i = 0; i <= m_Aims.size(); i++)
	{
		m_Sums[i].Pose.assign(count, s_Nothing);
		m_Sums[i].Weight = 0;
	}
	for (const Layer& layer : m_Layers)
	{
		Sum& sum = m_Sums[static_cast<size_t>(layer.Aim + 1)];
		sum.Weight += layer.Weight;
		for (size_t i = 0; i < count; i++)
			AddTo(sum.Pose[i], SampleOf(layer, skeleton.Joints[i], i), layer.Weight);
	}
	const mat4 modelFromWorld = glm::inverse(worldFromModel);
	const vec3 upwards = mat3(modelFromWorld) * vec3(0, 1, 0);
	const quat turnedBack = glm::inverse(FromMatrix(worldFromModel).Rotation);
	const auto toModel = [&](vec3 place) { return vec3(modelFromWorld * vec4(place, 1)); };
	for (size_t number = m_Aims.size() + 1; number-- > 0;) // What goes into one comes after it in the list.
	{
		Sum& sum = m_Sums[number];
		for (size_t i = 0; i < count; i++)
			if (sum.Weight > 0)
			{
				sum.Pose[i].Position /= sum.Weight;
				sum.Pose[i].Scale /= sum.Weight;
				Settle(sum.Pose[i], skeleton.Joints[i]);
			}
			else
				sum.Pose[i] = skeleton.Joints[i].Rest;
		if (number == 0)
			break;
		const Aim& aim = m_Aims[number - 1];
		if (const JointAim* look = std::get_if<JointAim>(&aim.How))
		{
			JointAim how = *look;
			how.Target = toModel(how.Target);
			how.Upwards = glm::length(upwards) > 0 ? glm::normalize(upwards) : vec3(0, 1, 0);
			AimJoint(skeleton, sum.Pose, how);
		}
		else
		{
			LimbReach how = std::get<LimbReach>(aim.How);
			how.Target = toModel(how.Target);
			how.Pole = toModel(how.Pole);
			how.Turn = turnedBack * how.Turn;
			ReachWithLimb(skeleton, sum.Pose, how);
		}
		for (const GraphShare& each : *aim.Into)
		{
			Sum& into = m_Sums[static_cast<size_t>(each.Aim + 1)];
			into.Weight += each.Weight;
			for (size_t i = 0; i < count; i++)
				AddTo(into.Pose[i], sum.Pose[i], each.Weight);
		}
	}
}

Placement AnimationPlayer::SampleOf(const Layer& layer, const SkeletonJoint& joint, size_t number) const
{
	return layer.Clip ? Sample(*layer.Clip->Clip, joint, layer.Clip->Tracks[number], layer.Seconds) : joint.Rest;
}

Placement AnimationPlayer::PlaceOfJoint(const SkeletonJoint& joint, size_t number) const
{
	if (!m_Aims.empty())
		return m_Sums[0].Pose[number];
	if (m_Layers.size() == 1)
		return SampleOf(m_Layers[0], joint, number);
	Placement sum = s_Nothing;
	for (const Layer& layer : m_Layers)
		AddTo(sum, SampleOf(layer, joint, number), layer.Weight);
	Settle(sum, joint);
	return sum;
}

// From the root on, as PlaceJoints does it: both have to give the same to the last digit.
mat4 AnimationPlayer::PlaceInModel(const Skeleton& skeleton, int joint) const
{
	std::vector<size_t> path;
	for (int at = joint; at >= 0; at = skeleton.Joints[path.back()].Parent)
		path.push_back(static_cast<size_t>(at));
	mat4 place(1.0f);
	for (size_t i = path.size(); i-- > 0;)
		place = MultiplyPlaces(place, ToMatrix(PlaceOfJoint(skeleton.Joints[path[i]], path[i])));
	return place;
}

std::shared_ptr<const Skeleton> AnimationPlayer::PlaceJoints(
	const Animator& animator, std::vector<mat4>& places, const mat4& worldFromModel)
{
	DropWhatChanged();
	const std::shared_ptr<const Skeleton> skeleton = GetSkeleton(animator.Skeleton);
	places.resize(skeleton ? skeleton->Joints.size() : 0);
	if (!skeleton)
		return nullptr;
	FindLayers(animator);
	if (!m_Aims.empty())
		FindPose(*skeleton, worldFromModel);
	for (size_t i = 0; i < places.size(); i++)
	{
		const SkeletonJoint& joint = skeleton->Joints[i];
		const mat4 local = ToMatrix(PlaceOfJoint(joint, i));
		places[i] = joint.Parent < 0 ? local : MultiplyPlaces(places[static_cast<size_t>(joint.Parent)], local);
	}
	return skeleton;
}

// ---------------------------------------------------------------------------------------------------------------------

// Whether where `entity` is may depend on where `on` is: by what is above it, and by what that is to hang on. It counts
// too much rather than too little, as attachments whose joint is not there, so that nobody is ever led in a circle.
static bool MayDependOn(const World& world, Entity entity, Entity on)
{
	std::vector<Entity> seen{entity};
	for (size_t i = 0; i < seen.size(); i++)
	{
		if (seen[i] == on)
			return true;
		const auto add = [&](Entity next)
		{
			if (next != Entity::None && std::ranges::find(seen, next) == seen.end())
				seen.push_back(next);
		};
		const Entity at = seen[i];
		add(world.ParentOf(at));
		if (const JointAttachment* attachment = world.TryGet<JointAttachment>(at); attachment && attachment->Target)
			add(world.Find(attachment->Target));
	}
	return false;
}

Entity AnimationPlayer::AnimatorOf(const World& world, Entity attached)
{
	const JointAttachment* attachment = world.TryGet<JointAttachment>(attached);
	if (!attachment)
		return Entity::None;
	if (!attachment->Target)
	{
		Entity above = world.ParentOf(attached);
		while (above != Entity::None && !world.Has<Animator>(above))
			above = world.ParentOf(above);
		return above;
	}
	const Entity target = world.Find(attachment->Target);
	const char* problem = target == Entity::None                 ? "which is not there"
						  : !world.Has<Animator>(target)         ? "which has no Animator"
						  : MayDependOn(world, target, attached) ? "which itself goes where this one is"
																 : nullptr;
	if (!problem)
		return target;
	if (!attachment->Joint.empty())
		SayOnce(std::format("\"{}\" is to hang on a joint of its Target {}, {}", world.NameOf(attached),
			target == Entity::None ? attachment->Target.ToText() : std::format("\"{}\"", world.NameOf(target)),
			problem));
	return Entity::None;
}

int AnimationPlayer::JointOf(const World& world, Entity attached, const Skeleton& skeleton)
{
	const JointAttachment* attachment = world.TryGet<JointAttachment>(attached);
	if (!attachment || attachment->Joint.empty())
		return -1;
	const int joint = skeleton.Find(attachment->Joint);
	if (joint < 0)
		SayOnce(std::format("\"{}\" is to hang on the joint '{}', which the skeleton of its Animator has not",
			world.NameOf(attached), attachment->Joint));
	return joint;
}

Entity AnimationPlayer::FindJoint(const World& world, Entity attached, mat4& place)
{
	if (!world.Has<JointAttachment>(attached))
		return Entity::None;
	DropWhatChanged();
	const Entity animated = AnimatorOf(world, attached);
	if (animated == Entity::None)
		return Entity::None;
	const Animator& animator = *world.TryGet<Animator>(animated);
	const std::shared_ptr<const Skeleton> skeleton = GetSkeleton(animator.Skeleton);
	const int joint = skeleton ? JointOf(world, attached, *skeleton) : -1;
	if (joint < 0)
		return Entity::None;
	FindLayers(animator);
	if (!m_Aims.empty())
	{
		// The character itself may hang on a joint of another, which is looked up in the same lists.
		const mat4 worldFromModel = WorldMatrix(world, animated, *this);
		FindLayers(animator);
		FindPose(*skeleton, worldFromModel);
	}
	place = PlaceInModel(*skeleton, joint);
	return animated;
}

void AnimationPlayer::Advance(World& world, float seconds, uint64_t step)
{
	world.Each<Animator>([&](Entity, Animator& animator) { Advance(animator, seconds, step); });
	m_Assets.CloseFiles();

	std::vector<std::pair<int, Entity>> attached; // Those higher up first: others may hang below them.
	world.Each<JointAttachment>(
		[&](Entity entity, JointAttachment&)
		{
			int depth = 0;
			for (Entity at = world.ParentOf(entity); at != Entity::None; at = world.ParentOf(at))
				depth++;
			attached.push_back({depth, entity});
		});
	std::ranges::sort(attached);
	for (const auto& [_, entity] : attached)
	{
		mat4 place(1.0f);
		const Entity animated = FindJoint(world, entity, place);
		if (animated == Entity::None)
			continue;
		const Entity parent = world.ParentOf(entity);
		mat4 between(1.0f);
		Entity at = parent;
		for (; at != animated && at != Entity::None; at = world.ParentOf(at))
			if (const Transform* transform = world.TryGet<Transform>(at))
				between = LocalMatrix(*transform) * between;
		if (at == Entity::None) // It hangs on something that is not above it, so their ways part only in the world.
		{
			between = parent == Entity::None ? mat4(1.0f) : WorldMatrix(world, parent, *this);
			place = WorldMatrix(world, animated, *this) * place;
		}
		const Placement local = FromMatrix(glm::inverse(between) * place);
		Transform* transform = world.TryGet<Transform>(entity);
		if (!transform)
			transform = &world.Add<Transform>(entity);
		transform->Position = local.Position;
		if (world.TryGet<JointAttachment>(entity)->SkipRotation)
			continue;
		transform->Rotation = local.Rotation;
		transform->Scale = local.Scale;
	}
}

mat4 WorldMatrix(const World& world, Entity entity, AnimationPlayer& player)
{
	mat4 matrix(1.0f);
	for (Entity at = entity; at != Entity::None;)
	{
		mat4 place(1.0f);
		if (const Entity animated = player.FindJoint(world, at, place); animated != Entity::None)
		{
			if (world.TryGet<JointAttachment>(at)->SkipRotation)
			{
				const Entity parent = world.ParentOf(at);
				const Transform* transform = world.TryGet<Transform>(at);
				mat4 own = (parent == Entity::None ? mat4(1.0f) : WorldMatrix(world, parent, player)) *
						   (transform ? LocalMatrix(*transform) : mat4(1.0f));
				own[3] = WorldMatrix(world, animated, player) * place[3];
				return own * matrix;
			}
			matrix = place * matrix;
			at = animated;
			continue;
		}
		if (const Transform* transform = world.TryGet<Transform>(at))
			matrix = LocalMatrix(*transform) * matrix;
		at = world.ParentOf(at);
	}
	return matrix;
}

} // namespace Engine
