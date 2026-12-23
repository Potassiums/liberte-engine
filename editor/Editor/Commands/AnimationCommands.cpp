#include "Editor/Commands/AnimationCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <array>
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
		{.Note = "How it goes on to the next key: Linear, Constant, Curve (smooth) or Turn (all of a Rotation the "
				 "shortest way round). Empty: as the key that is there, or else as the one before it"});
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

struct CurveName
{
	const char* Text;
	CurvesXyz JointCurves::* Part;
	int Axis;
};
constexpr std::array<CurveName, 9> s_Curves{{
	{"Position.X", &JointCurves::Position, 0},
	{"Position.Y", &JointCurves::Position, 1},
	{"Position.Z", &JointCurves::Position, 2},
	{"Rotation.X", &JointCurves::Rotation, 0},
	{"Rotation.Y", &JointCurves::Rotation, 1},
	{"Rotation.Z", &JointCurves::Rotation, 2},
	{"Scale.X", &JointCurves::Scale, 0},
	{"Scale.Y", &JointCurves::Scale, 1},
	{"Scale.Z", &JointCurves::Scale, 2},
}};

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
	return Json::MakeObject({{"CanBeChanged", canBeChanged}, {"Seconds", curves.Seconds},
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

Result<void> SetOne(AnimationCurves& curves, const KeyToSet& key, AssetDatabase& assets)
{
	const auto curve = std::ranges::find(s_Curves, key.Curve, &CurveName::Text);
	if (curve == s_Curves.end())
		return Error{std::format("there is no curve '{}'. There are Position, Rotation and Scale, each with .X, .Y "
								 "and .Z",
			key.Curve)};
	if (key.Seconds > curves.Seconds + SameKeySeconds)
		return Error{std::format("a key at {} s would come after the end of the animation at {} s. Asset.Set changes "
								 "its Seconds",
			key.Seconds, curves.Seconds)};
	std::optional<KeyWay> way;
	if (!key.Way.empty())
	{
		const Result<KeyWay> read = FromJson<KeyWay>(Json(key.Way), "Way");
		if (!read)
			return read.GetError();
		way = *read;
	}
	if (way == KeyWay::Turn && curve->Part != &JointCurves::Rotation)
		return Error{std::format("{} cannot go on by Turn, only a Rotation can", key.Curve)};
	const Result<JointCurves*> joint = CurvesOf(curves, key.Joint, assets);
	if (!joint)
		return joint.GetError();
	SetKey((*joint)->*curve->Part, curve->Axis, key.Seconds, key.Value, way);
	return {};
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

Result<Json> TakeKeys(EditContext& edit, const RemoveKeysArguments& arguments)
{
	size_t removed = 0;
	const Result<void> good = edit.ChangeAsset(arguments.Animation, Animation::s_AssetKind,
		[&](const Type&, void* content) -> Result<void>
		{
			std::vector<JointCurves>& joints = static_cast<AnimationCurves*>(content)->Joints;
			for (JointCurves& joint : joints)
				if (MatchesPattern(joint.Joint, arguments.Joint))
					for (const CurveName& curve : s_Curves)
						if (MatchesPattern(curve.Text, arguments.Curve))
							removed += RemoveKeys((joint.*curve.Part)[curve.Axis], arguments.From, arguments.To);
			std::erase_if(joints, [](const JointCurves& joint)
				{ return joint.Position.IsEmpty() && joint.Rotation.IsEmpty() && joint.Scale.IsEmpty(); });
			return {};
		});
	if (!good)
		return good.GetError();
	return Json::MakeObject({{"Removed", removed}});
}

// ---------------------------------------------------------------------------------------------------------------------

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
	const std::shared_ptr<const Skeleton> skeleton = player.PlaceJoints(*animator, places);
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
		const mat4 own = WorldMatrix(world, entity, player);
		for (size_t i = 0; i < places.size(); i++)
			if (MatchesPattern(skeleton->Joints[i].Name, arguments.Joints))
			{
				const Placement place = FromMatrix(own * places[i]);
				joints.Append(Json::MakeObject({{"Name", skeleton->Joints[i].Name},
					{"Position", ToJson(place.Position)}, {"Degrees", ToJson(ToEulerDegrees(place.Rotation))}}));
			}
	}
	session.Assets().CloseFiles();
	return Json::MakeObject({{"Playing", animator->Playing}, {"Tracks", std::move(tracks)},
		{"Events", std::move(events)}, {"Joints", std::move(joints)}});
}

} // namespace

void AddAnimationCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<ReadArguments>(
		{"Animation.Read", "Read animation",
			"The keys of an animation, joint by joint, also of one that is a part of a model's file. A key is a row: "
			"[Seconds, Value, Way], where Way says how it goes on to the next one and is left out if it is Linear. "
			"Count says how many joints there are. Only a file of its own can be changed (CanBeChanged): Asset.Create "
			"makes one, Walk.animation, From the part."},
		[&](const ReadArguments& arguments) { return ReadAnimation(session.Assets(), arguments); });
	commands.AddEdit<SetKeysArguments>(
		{"Animation.SetKeys", "Set keys",
			"Gives keys of an animation new values, or adds them. A joint that had none gets curves. Whole curves with "
			"their handles, the length and the Events are set by Asset.Set, as in {\"Seconds\": 2, \"Events\": "
			"[{\"Seconds\": 0.4, \"Name\": \"Step\"}]}."},
		SetKeys);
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
			"without playing."},
		[&](const AnimatorArguments& arguments) { return ReadAnimator(session, arguments); });
}

} // namespace Engine::Editor
