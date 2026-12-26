#include "Editor/Commands/AnimationCommands.h"

#include "Editor/Animation/ClipDoc.h"
#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

struct ReadArguments
{
	AssetId Animation;
	std::string Joint = "*";
	int Most = 10;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadArguments");
	type.Field("Animation", &ReadArguments::Animation, {.IsRequired = true, .AssetKind = Animation::s_AssetKind});
	type.Field("Joint", &ReadArguments::Joint, {.Note = "Only the keys of these. * stands for any text: Left*"});
	type.Field("Most", &ReadArguments::Most, {.Note = "At most so many joints are returned", .Min = 0});
}

struct KeyToSet
{
	std::string Joint;
	std::string Curve;
	float Seconds = 0;
	float Value = 0;
	std::string Way;
	std::string Ease;
};
void Describe(StructBuilder<KeyToSet>& type)
{
	type.Name("KeyToSet").Note("As in [\"LeftHand\", \"Rotation.X\", 0.5, 30] or [..., 30, \"Curve\"]").Row();
	type.Field("Joint", &KeyToSet::Joint, {.IsRequired = true});
	type.Field("Curve", &KeyToSet::Curve,
		{.Note = "Position, Rotation or Scale, each with .X, .Y or .Z. Position is in metres from the joint above, "
				 "Rotation in degrees from how the joint rests",
			.IsRequired = true});
	type.Field("Seconds", &KeyToSet::Seconds, {.Unit = "s", .Min = 0, .IsRequired = true});
	type.Field("Value", &KeyToSet::Value, {.IsRequired = true});
	type.Field("Way", &KeyToSet::Way,
		{.Note =
				"How it goes on to the next key: Linear, Constant, Curve (smooth), Turn (all of a Rotation the "
				"shortest way round), or eased: Sinusoidal, Quadratic, Cubic, Quartic, Quintic, Exponential, Circular, "
				"Back, Bounce, Elastic. Empty: as the key that is there, or else as the one before it"});
	type.Field("Ease", &KeyToSet::Ease,
		{.Note = "Of an eased Way: Automatic, In (slow at this key), Out (slow at the next one) or InOut. Empty: as "
				 "Way"});
}

struct SetKeysArguments
{
	AssetId Animation;
	std::vector<KeyToSet> Keys;
};
void Describe(StructBuilder<SetKeysArguments>& type)
{
	type.Name("SetKeysArguments");
	type.Field("Animation", &SetKeysArguments::Animation, {.IsRequired = true, .AssetKind = Animation::s_AssetKind});
	type.Field("Keys", &SetKeysArguments::Keys, {.IsRequired = true});
}

struct CurveToSet
{
	std::string Joint;
	std::string Curve;
	Engine::Curve Keys;
};
void Describe(StructBuilder<CurveToSet>& type)
{
	type.Name("CurveToSet");
	type.Field("Joint", &CurveToSet::Joint, {.IsRequired = true});
	type.Field("Curve", &CurveToSet::Curve, {.Note = "As for Animation.SetKeys: Rotation.X", .IsRequired = true});
	type.Field("Keys", &CurveToSet::Keys,
		{.Note = "All it is to have, by time. A row is [Seconds, Value, Way, In, Out, InSeconds, InValue, OutSeconds, "
				 "OutValue, Ease], of which only the first two are needed. None: the joint is not moved this way any "
				 "more. "
				 "Those after the end are kept but not played",
			.IsRequired = true});
}

struct SetCurvesArguments
{
	AssetId Animation;
	std::vector<CurveToSet> Curves;
};
void Describe(StructBuilder<SetCurvesArguments>& type)
{
	type.Name("SetCurvesArguments");
	type.Field("Animation", &SetCurvesArguments::Animation, {.IsRequired = true, .AssetKind = Animation::s_AssetKind});
	type.Field("Curves", &SetCurvesArguments::Curves, {.IsRequired = true});
}

struct RemoveKeysArguments
{
	AssetId Animation;
	std::string Joint;
	std::string Curve = "*";
	float From = 0;
	float To = 1e6f;
};
void Describe(StructBuilder<RemoveKeysArguments>& type)
{
	type.Name("RemoveKeysArguments");
	type.Field("Animation", &RemoveKeysArguments::Animation, {.IsRequired = true, .AssetKind = Animation::s_AssetKind});
	type.Field("Joint", &RemoveKeysArguments::Joint, {.Note = "* stands for any text", .IsRequired = true});
	type.Field("Curve", &RemoveKeysArguments::Curve, {.Note = "Rotation.X, or Rotation.* for all three"});
	type.Field("From", &RemoveKeysArguments::From, {.Unit = "s"});
	type.Field("To", &RemoveKeysArguments::To, {.Note = "Keys at this time are removed as well", .Unit = "s"});
}

struct AnimatorArguments
{
	EntityId Entity;
	std::string Joints;
};
void Describe(StructBuilder<AnimatorArguments>& type)
{
	type.Name("AnimatorArguments");
	type.Field("Entity", &AnimatorArguments::Entity, {.IsRequired = true});
	type.Field("Joints", &AnimatorArguments::Joints,
		{.Note = "Also tells where these are in the world. * stands for any text: *Foot. Empty: none"});
}

// ---------------------------------------------------------------------------------------------------------------------

Result<Json> ReadAnimation(AssetDatabase& assets, const ReadArguments& arguments)
{
	const Result<std::shared_ptr<const Animation>> clip = assets.Load<Animation>(arguments.Animation);
	if (!clip)
		return clip.GetError();
	AnimationCurves curves;
	const bool canBeChanged = assets.EditableTypeOf(arguments.Animation) != nullptr;
	if (canBeChanged)
	{
		Result<AnyValue> values = assets.ReadValues(arguments.Animation);
		if (!values)
			return values.GetError();
		curves = *static_cast<const AnimationCurves*>(values->Data());
	}
	else
		curves = ToCurves(**clip);

	Json joints = Json::MakeArray();
	int count = 0;
	for (const JointCurves& joint : curves.Joints)
		if (MatchesPattern(joint.Joint, arguments.Joint) && ++count <= arguments.Most)
			joints.Append(ToJson(joint));
	Json events = Json::MakeArray();
	for (const AnimationEvent& event : curves.Events)
		events.Append(ToJson(event));
	assets.CloseFiles();
	return Json::MakeObject({{"CanBeChanged", canBeChanged}, {"IsLocked", curves.IsLocked}, {"Seconds", curves.Seconds},
		{"FramesPerSecond", curves.FramesPerSecond}, {"Skeleton", ToJson(curves.Skeleton)},
		{"Events", std::move(events)}, {"Joints", std::move(joints)}, {"Count", count}});
}

// The curves of a joint in the clip, which it gets if the skeleton has the joint.
Result<JointCurves*> CurvesOf(AnimationCurves& curves, const std::string& joint, AssetDatabase& assets)
{
	if (JointCurves* there = curves.Find(joint))
		return there;
	std::vector<std::string> known;
	if (curves.Skeleton)
	{
		const Result<std::shared_ptr<const Skeleton>> skeleton = assets.Load<Skeleton>(curves.Skeleton);
		if (!skeleton)
			return skeleton.GetError();
		if (const int found = (*skeleton)->Find(joint); found >= 0)
		{
			const Placement& rest = (*skeleton)->Joints[static_cast<size_t>(found)].Rest;
			return &curves.Joints.emplace_back(JointCurves{
				.Joint = joint, .RestPosition = rest.Position, .RestRotation = rest.Rotation, .RestScale = rest.Scale});
		}
		for (const SkeletonJoint& one : (*skeleton)->Joints)
			known.push_back(one.Name);
	}
	else
		for (const JointCurves& one : curves.Joints)
			known.push_back(one.Joint);
	return Error{std::format("there is no joint '{}'.{}{}", joint, Suggest(joint, known),
		curves.Skeleton ? " Asset.Read lists those of a Skeleton"
						: " The animation has no Skeleton that could name others than its own")};
}

Result<int> FindChannel(const std::string& curve)
{
	if (const std::optional<int> channel = ChannelOfCurve(curve))
		return *channel;
	return Error{
		std::format("there is no curve '{}'. There are Position, Rotation and Scale, each with .X, .Y and .Z", curve)};
}

Result<void> CheckWay(int channel, std::optional<KeyWay> way)
{
	if (way == KeyWay::Turn && PartOf(channel) != JointPart::Rotation)
		return Error{std::format("{} cannot go on by Turn, only a Rotation can", CurveOfChannel(channel))};
	return {};
}

Result<void> SetOne(AnimationCurves& curves, const KeyToSet& key, AssetDatabase& assets)
{
	const Result<int> channel = FindChannel(key.Curve);
	if (!channel)
		return channel.GetError();
	std::optional<KeyWay> way;
	std::optional<KeyEase> ease;
	if (!key.Way.empty())
	{
		const Result<KeyWay> read = FromJson<KeyWay>(Json(key.Way), "Way");
		if (!read)
			return read.GetError();
		way = *read;
	}
	if (!key.Ease.empty())
	{
		const Result<KeyEase> read = FromJson<KeyEase>(Json(key.Ease), "Ease");
		if (!read)
			return read.GetError();
		ease = *read;
	}
	if (const Result<void> good = CheckWay(*channel, way); !good)
		return good;
	if (key.Seconds > curves.Seconds + SameKeySeconds)
		return Error{std::format("a key at {} s would come after the end of the animation at {} s. Asset.Set changes "
								 "its Seconds",
			key.Seconds, curves.Seconds)};
	const Result<JointCurves*> joint = CurvesOf(curves, key.Joint, assets);
	if (!joint)
		return joint.GetError();
	SetKey(PartOf(**joint, PartOf(*channel)), *channel % 3, key.Seconds, key.Value, way, ease);
	return {};
}

Result<void> SetWhole(AnimationCurves& curves, const CurveToSet& set, AssetDatabase& assets)
{
	const Result<int> channel = FindChannel(set.Curve);
	if (!channel)
		return channel.GetError();
	for (size_t i = 0; i < set.Keys.size(); i++)
	{
		const CurveKey& key = set.Keys[i];
		if (const Result<void> good = CheckWay(*channel, key.Way); !good)
			return Error{std::format("Keys[{}]: {}", i, good.GetError().Message)};
		if (i > 0 && key.Seconds - set.Keys[i - 1].Seconds < SameKeySeconds)
			return Error{std::format("Keys[{}] at {} s has to come after the one before it, by {} s at least", i,
				key.Seconds, SameKeySeconds)};
	}
	const Result<JointCurves*> joint = CurvesOf(curves, set.Joint, assets);
	if (!joint)
		return joint.GetError();
	PartOf(**joint, PartOf(*channel))[*channel % 3] = set.Keys;
	return {};
}

void DropStill(AnimationCurves& curves) // Joints without a key.
{
	std::erase_if(curves.Joints, [](const JointCurves& joint)
		{ return joint.Position.IsEmpty() && joint.Rotation.IsEmpty() && joint.Scale.IsEmpty(); });
}

Result<Json> SetKeys(EditContext& edit, const SetKeysArguments& arguments)
{
	return EmptyOr(edit.ChangeAsset(arguments.Animation, Animation::s_AssetKind,
		[&](const Type&, void* content) -> Result<void>
		{
			for (size_t i = 0; i < arguments.Keys.size(); i++)
				if (const Result<void> good =
						SetOne(*static_cast<AnimationCurves*>(content), arguments.Keys[i], edit.Assets());
					!good)
					return Error{std::format("Keys[{}]: {}", i, good.GetError().Message)};
			return {};
		}));
}

Result<Json> SetCurves(EditContext& edit, const SetCurvesArguments& arguments)
{
	return EmptyOr(edit.ChangeAsset(arguments.Animation, Animation::s_AssetKind,
		[&](const Type&, void* content) -> Result<void>
		{
			AnimationCurves& curves = *static_cast<AnimationCurves*>(content);
			for (size_t i = 0; i < arguments.Curves.size(); i++)
				if (const Result<void> good = SetWhole(curves, arguments.Curves[i], edit.Assets()); !good)
					return Error{std::format("Curves[{}]: {}", i, good.GetError().Message)};
			DropStill(curves);
			return {};
		}));
}

Result<Json> TakeKeys(EditContext& edit, const RemoveKeysArguments& arguments)
{
	size_t removed = 0;
	const Result<void> good = edit.ChangeAsset(arguments.Animation, Animation::s_AssetKind,
		[&](const Type&, void* content) -> Result<void>
		{
			AnimationCurves& curves = *static_cast<AnimationCurves*>(content);
			for (JointCurves& joint : curves.Joints)
				if (MatchesPattern(joint.Joint, arguments.Joint))
					for (int channel = 0; channel < s_ChannelCount; channel++)
						if (MatchesPattern(CurveOfChannel(channel), arguments.Curve))
							removed +=
								RemoveKeys(PartOf(joint, PartOf(channel))[channel % 3], arguments.From, arguments.To);
			DropStill(curves);
			return {};
		});
	if (!good)
		return good.GetError();
	return Json::MakeObject({{"Removed", removed}});
}

// ---------------------------------------------------------------------------------------------------------------------

// How an animation graph stands: the states its machines are in, and what is to be seen because of that.
Json DescribeGraph(const Animator& animator, const AnimationGraph& graph)
{
	const GraphPlay& play = animator.InGraph;
	Json parameters = Json::MakeObject(), states = Json::MakeArray(), clips = Json::MakeArray(),
		 aims = Json::MakeArray(), reaches = Json::MakeArray();
	for (const GraphParameter& parameter : graph.Parameters)
	{
		if (parameter.Kind == ParameterKind::Vec3 || parameter.Kind == ParameterKind::Quat)
		{
			vec3 vector = parameter.StartVec3;
			quat turn = parameter.StartQuat;
			for (const AnimatorParameter& set : animator.Parameters)
				if (IsSameName(set.Name, parameter.Name))
				{
					vector = set.AsVec3();
					turn = set.AsQuat();
				}
			parameters.Set(parameter.Name, parameter.Kind == ParameterKind::Vec3 ? ToJson(vector) : ToJson(turn));
			continue;
		}
		float value = parameter.Start;
		for (const AnimatorParameter& set : animator.Parameters)
			if (IsSameName(set.Name, parameter.Name))
				value = set.Value;
		parameters.Set(parameter.Name, parameter.Kind == ParameterKind::Number ? Json(value) : Json(value > 0.5f));
	}
	for (const GraphMachinePlay& machine : play.Machines)
	{
		const GraphNodePlay* node = play.Find(machine.Node);
		if (!node || node->Weight <= 0)
			continue; // Nothing of it is to be seen.
		for (const GraphStay& stay : machine.Stays)
			if (const GraphState* state = graph.FindState(stay.State))
				states.Append(Json::MakeObject({{"Machine", machine.Node}, {"State", state->Name}, {"Id", state->Id},
					{"Transition", stay.Transition}, {"Seconds", stay.Seconds}, {"Share", stay.Share}}));
	}
	for (const GraphAimPlay& aim : play.Aims)
	{
		float weight = 0; // Of one that goes into another as well: each of them is a part of the whole.
		for (const GraphShare& share : aim.Into)
			weight += share.Weight;
		const GraphNode* node = graph.Find(aim.Node);
		if (node && node->Kind == GraphNodeKind::TwoBoneIK)
			reaches.Append(Json::MakeObject({{"Node", aim.Node}, {"TargetPosition", ToJson(aim.Target)},
				{"TargetRotation", ToJson(aim.Turn)}, {"PoleTarget", ToJson(aim.Pole)},
				{"PositionWeight", aim.Strength}, {"RotationWeight", aim.TurnStrength}, {"Weight", weight}}));
		else
			aims.Append(Json::MakeObject(
				{{"Node", aim.Node}, {"Target", ToJson(aim.Target)}, {"Strength", aim.Strength}, {"Weight", weight}}));
	}
	for (const GraphClipPlay& clip : play.Clips)
		clips.Append(
			Json::MakeObject({{"Clip", ToJson(clip.Clip)}, {"Seconds", clip.Seconds}, {"Weight", clip.Weight}}));
	return Json::MakeObject({{"Parameters", std::move(parameters)}, {"States", std::move(states)},
		{"Clips", std::move(clips)}, {"LooksAt", std::move(aims)}, {"Reaches", std::move(reaches)}});
}

Result<Json> ReadAnimator(Session& session, const AnimatorArguments& arguments)
{
	const World& world = session.Shown();
	const Entity entity = world.Find(arguments.Entity);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", arguments.Entity.ToText())};
	const Animator* animator = world.TryGet<Animator>(entity);
	if (!animator)
		return Error{std::format("\"{}\" has no Animator", world.NameOf(entity))};

	AnimationPlayer player(session.Assets());
	std::vector<mat4> places;
	const mat4 own = WorldMatrix(world, entity, player);
	const std::shared_ptr<const Skeleton> skeleton = player.PlaceJoints(*animator, places, own);
	Json tracks = Json::MakeArray(), events = Json::MakeArray(), joints = Json::MakeArray();
	for (const MotionTrack& track : animator->Tracks)
	{
		const Motion* motion = animator->Find(track.Name);
		const float length = motion ? player.SecondsOf(*animator, *motion) : 0;
		tracks.Append(Json::MakeObject(
			{{"Motion", track.Name}, {"Seconds", track.Phase * length}, {"Length", length}, {"Faded", track.Faded}}));
	}
	for (const MotionEvent& event : animator->Events)
		events.Append(Json::MakeObject({{"Name", event.Name}, {"Motion", event.Motion}, {"Step", event.Step}}));
	if (skeleton && !arguments.Joints.empty())
	{
		for (size_t i = 0; i < places.size(); i++)
			if (MatchesPattern(skeleton->Joints[i].Name, arguments.Joints))
			{
				const Placement place = FromMatrix(own * places[i]);
				joints.Append(Json::MakeObject({{"Name", skeleton->Joints[i].Name},
					{"Position", ToJson(place.Position)}, {"Degrees", ToJson(ToEulerDegrees(place.Rotation))}}));
			}
	}
	Json out = Json::MakeObject({{"Playing", animator->Playing}, {"Tracks", std::move(tracks)},
		{"Events", std::move(events)}, {"Joints", std::move(joints)}});
	if (animator->Graph)
	{
		const Result<std::shared_ptr<const AnimationGraph>> graph =
			session.Assets().Load<AnimationGraph>(animator->Graph);
		if (!graph)
			return graph.GetError();
		out.Set("Graph", DescribeGraph(*animator, **graph));
	}
	session.Assets().CloseFiles();
	return out;
}

} // namespace

void AddAnimationCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<ReadArguments>(
		{"Animation.Read", "Read animation",
			"The keys of an animation, joint by joint, also of one that is a part of a model's file. A key is a row: "
			"[Seconds, Value, Way], where Way says how it goes on to the next one and is left out if it is Linear; the "
			"rest of the row is as Animation.SetCurves says. "
			"Count says how many joints there are. Only a file of its own can be changed (CanBeChanged): Asset.Create "
			"makes one, Walk.animation, From the part. One that IsLocked refuses every change until Asset.Set sets "
			"that to false: somebody wants it to stay as it is."},
		[&](const ReadArguments& arguments) { return ReadAnimation(session.Assets(), arguments); });
	commands.AddEdit<SetKeysArguments>(
		{"Animation.SetKeys", "Set keys",
			"Gives keys of an animation new values, or adds them. A joint that had none gets curves. "
			"Animation.SetCurves "
			"sets whole curves with their handles; the length and the Events are set by Asset.Set, as in {\"Seconds\": "
			"2, \"Events\": [{\"Seconds\": 0.4, \"Name\": \"Step\"}]}."},
		SetKeys);
	commands.AddEdit<SetCurvesArguments>(
		{"Animation.SetCurves", "Set curves",
			"Puts whole curves in place of those an animation has: what moving, scaling, thinning out or bending many "
			"keys comes to. Animation.Read gives them in the same rows. Curves that are not named stay as they are. "
			"Rotations turn evenly the shortest way with \"Turn\", for which X, Y and Z need their keys at the same "
			"times."},
		SetCurves);
	commands.AddEdit<RemoveKeysArguments>(
		{"Animation.RemoveKeys", "Remove keys",
			"Takes keys out of an animation. A joint without any is moved by it no longer. Removed says how many it "
			"were."},
		TakeKeys);
	commands.AddQuery<AnimatorArguments>(
		{"Animator.Read", "Read animator",
			"What a character does at the moment: Tracks, the motions that are being played, the newest last, with the "
			"time each is at and how far it is Faded in (0 to 1); and Events, the latest that its clips told, with the "
			"step of the game. Both are empty until the game is played. Render.Screenshot with Seconds shows it "
			"without playing. One that plays an animation graph has no Tracks but Graph: its Parameters as they are "
			"now, the States its machines are in, the newest last, with how much of each is to be seen, and the Clips "
			"that come of it; LooksAt are the LookAt nodes that turn a joint, with their Target in the world, the "
			"Strength they do it with and how much of that is to be seen; Reaches are the TwoBoneIK nodes that bend a "
			"limb, with what comes into them and, as Weight, how much of that is to be seen."},
		[&](const AnimatorArguments& arguments) { return ReadAnimator(session, arguments); });
}

} // namespace Engine::Editor
