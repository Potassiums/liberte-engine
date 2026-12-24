#include "Editor/Window/Animation/AnimationDesk.h"

#include "Engine/Animation/Animator.h"
#include "Engine/Assets/Model.h"
#include "Engine/Core/File.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

AssetId MadeBy(const std::optional<Json>& answer)
{
	return answer ? FromJson<AssetId>(*answer->Find("Asset"), "Asset").Take() : AssetId();
}

// Null: it is not there, or has none.
const Animator* AnimatorOf(const World& world, EntityId entity)
{
	const Entity at = entity ? world.Find(entity) : Entity::None;
	return at == Entity::None ? nullptr : world.TryGet<Animator>(at);
}

} // namespace

// --- what is selected ---

Entity AnimationDesk::FindCharacter(EntityId from) const
{
	const World& world = m_Workspace.Edited.Shown();
	const Entity entity = world.Find(from);
	if (entity == Entity::None)
		return Entity::None;
	for (Entity at = entity; at != Entity::None; at = world.ParentOf(at))
		if (world.Has<Animator>(at))
			return at;
	const std::vector<Entity> below = world.InOrder(entity);
	const auto found = std::ranges::find_if(below, [&](Entity at) { return world.Has<Animator>(at); });
	return found == below.end() ? Entity::None : *found;
}

void AnimationDesk::Follow()
{
	Session& session = m_Workspace.Edited;
	AssetDatabase& assets = session.Assets();
	const World& world = session.Shown();
	// What is not there any more.
	if (m_Object)
	{
		const Animator* animator = AnimatorOf(world, m_Object);
		if (!animator)
			m_Object = {};
		else if (animator->Skeleton != m_BonesId)
			TakeBones(animator->Skeleton);
	}
	if (m_Model && !assets.Find(m_Model))
		m_Model = {};
	if (m_BonesId && !assets.Find(m_BonesId))
		TakeBones({});
	if (m_Clip && !assets.Find(m_Clip))
		Open({});

	const AssetId asset = m_Workspace.IsAssetInDetails && !m_Workspace.SelectedAssets.empty()
							  ? m_Workspace.SelectedAssets.back()
							  : AssetId();
	const std::vector<EntityId> selected = m_Workspace.Selected();
	const EntityId object = asset || selected.empty() ? EntityId() : selected.back();
	if (asset != m_LastAsset || object != m_LastObject || !m_HasLooked)
	{
		m_LastAsset = asset;
		m_LastObject = object;
		// What has nothing to do with animation changes nothing here.
		if (const AssetEntry* entry = assets.Find(asset))
		{
			if (entry->Kind == Animation::s_AssetKind)
				Open(asset);
			else if (entry->Kind == Model::s_AssetKind)
				TakeModel(asset);
			else if (entry->Kind == Skeleton::s_AssetKind && ModelWith(asset))
				TakeModel(ModelWith(asset));
		}
		else if (const Entity character = FindCharacter(object); character != Entity::None)
			TakeEntity(world.IdOf(character));
	}
	if (!m_HasLooked && !m_BonesId && !m_Clip) // Nobody said which: the first there is.
		for (const World::OutlineEntry& entry : world.Outline())
			if (world.Has<Animator>(entry.At))
			{
				TakeEntity(world.IdOf(entry.At));
				break;
			}
	m_HasLooked = true;
	if (m_BonesId)
	{
		const auto bones = assets.Load<Skeleton>(m_BonesId);
		const std::shared_ptr<const Skeleton> now = bones ? *bones : nullptr;
		if (now != m_Bones)
		{
			m_Bones = now;
			Bind();
		}
	}
	Load();
}

// --- the character ---

std::string AnimationDesk::NameOfCharacter() const
{
	const World& world = m_Workspace.Edited.Shown();
	if (const Entity entity = m_Object ? world.Find(m_Object) : Entity::None; entity != Entity::None)
		return world.NameOf(entity);
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(m_Model ? m_Model : m_BonesId);
	return entry ? entry->Name : "";
}

const Animator* AnimationDesk::AnimatorNow() const
{
	return AnimatorOf(m_Workspace.Edited.Shown(), m_Object);
}

std::vector<AnimationDesk::Listed> AnimationDesk::Characters() const
{
	std::vector<Listed> out;
	const World& world = m_Workspace.Edited.Shown();
	for (const World::OutlineEntry& entry : world.Outline())
		if (world.Has<Animator>(entry.At))
			out.push_back({.Entity = world.IdOf(entry.At), .Name = world.NameOf(entry.At)});
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	for (const AssetEntry* entry : assets.All())
		if (const AssetEntry* model = entry->Kind == Skeleton::s_AssetKind ? assets.Find(entry->Whole) : nullptr)
			out.push_back({.Asset = model->Id, .Name = model->Name});
	return out;
}

AssetId AnimationDesk::ModelWith(AssetId skeleton) const
{
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(skeleton);
	return entry && entry->Kind == Skeleton::s_AssetKind ? entry->Whole : AssetId();
}

void AnimationDesk::TakeBones(AssetId skeleton)
{
	if (skeleton == m_BonesId)
		return;
	m_BonesId = skeleton;
	const auto bones = skeleton ? m_Workspace.Edited.Assets().Load<Skeleton>(skeleton)
								: Result<std::shared_ptr<const Skeleton>>(nullptr);
	m_Bones = bones ? *bones : nullptr;
	Bind();
}

void AnimationDesk::TakeEntity(EntityId entity)
{
	const World& world = m_Workspace.Edited.Shown();
	const Animator* animator = AnimatorOf(world, entity);
	if (!animator || (entity == m_Object && animator->Skeleton == m_BonesId))
		return;
	m_Object = entity;
	m_Model = {};
	TakeBones(animator->Skeleton);
	OpenFirst();
}

void AnimationDesk::TakeModel(AssetId model)
{
	const auto loaded = m_Workspace.Edited.Assets().Load<Model>(model);
	if (!loaded || !(*loaded)->Skeleton || (model == m_Model && (*loaded)->Skeleton == m_BonesId))
		return;
	m_Object = {};
	m_Model = model;
	TakeBones((*loaded)->Skeleton);
	OpenFirst();
}

// Whether it moves joints that the character has.
bool AnimationDesk::Fits(const Animation& clip) const
{
	return m_Bones && (clip.Skeleton == m_BonesId || std::ranges::any_of(clip.Tracks, [&](const AnimationTrack& track)
														 { return m_Bones->Find(track.Joint) >= 0; }));
}

// Of a character that was just taken: what it does, unless what is open is for it as well.
void AnimationDesk::OpenFirst()
{
	if (m_Played && Fits(*m_Played))
		return;
	const World& world = m_Workspace.Edited.Shown();
	if (const Animator* animator = AnimatorOf(world, m_Object))
		if (const Motion* motion = animator->Find(animator->Playing); motion && !motion->Clips.empty())
			return Open(motion->Clips.front().Clip);
	const std::vector<ClipGroup>& groups = Clips();
	Open(groups.empty() || groups.front().Clips.empty() ? AssetId() : groups.front().Clips.front().Asset);
}

// --- the clip ---

std::string AnimationDesk::NameOfClip() const
{
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(m_Clip);
	return entry ? entry->Name : "";
}

bool AnimationDesk::CanChange() const
{
	return m_IsLoaded && m_Workspace.IsEditing() && m_Workspace.Edited.Assets().EditableTypeOf(m_Clip) != nullptr;
}

const std::vector<AnimationDesk::ClipGroup>& AnimationDesk::Clips()
{
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	const World& world = m_Workspace.Edited.Shown();
	const Animator* animator = AnimatorOf(world, m_Object);
	// Of all that the lists are made of.
	size_t stamp = assets.Revision() * 31 + m_BonesId.Value;
	if (animator)
		for (const Motion& motion : animator->Motions)
			for (const MotionClip& clip : motion.Clips)
				stamp = stamp * 31 + clip.Clip.Value;
	if (stamp == m_GroupsOf && !m_Groups.empty())
		return m_Groups;
	m_GroupsOf = stamp;
	m_Groups = {{"Character", {}}, {"Project", {}}, {"Other Models", {}}};
	std::vector<AssetId> taken;
	const auto put = [&](size_t group, const AssetEntry& entry)
	{
		if (std::ranges::find(taken, entry.Id) != taken.end())
			return;
		taken.push_back(entry.Id);
		m_Groups[group].Clips.push_back(
			{.Asset = entry.Id, .Name = entry.Name, .IsOwn = assets.EditableTypeOf(entry.Id) != nullptr});
	};
	if (animator)
		for (const Motion& motion : animator->Motions)
			for (const MotionClip& clip : motion.Clips)
				if (const AssetEntry* entry = assets.Find(clip.Clip))
					put(0, *entry);
	const AssetEntry* bones = assets.Find(m_BonesId);
	const std::vector<const AssetEntry*> all = assets.All();
	for (const AssetEntry* entry : all)
		if (entry->Kind == Animation::s_AssetKind && entry->Whole && bones && entry->Whole == bones->Whole)
			put(0, *entry);
	for (const AssetEntry* entry : all)
		if (entry->Kind == Animation::s_AssetKind)
			put(entry->Whole ? 2 : 1, *entry);
	std::erase_if(m_Groups, [](const ClipGroup& group) { return group.Clips.empty(); });
	return m_Groups;
}

void AnimationDesk::Open(AssetId clip)
{
	if (clip == m_Clip)
		return;
	m_Clip = clip;
	m_Version = 0;
	m_IsLoaded = false;
	m_IsOwnChange = false;
	m_Problem.clear();
	m_Played = nullptr;
	Load();
	// It is for another character: that one is shown.
	if (m_Played && !Fits(*m_Played) && m_Played->Skeleton)
	{
		m_Object = {};
		m_Model = ModelWith(m_Played->Skeleton);
		TakeBones(m_Played->Skeleton);
	}
}

void AnimationDesk::Load()
{
	AssetDatabase& assets = m_Workspace.Edited.Assets();
	const AssetEntry* entry = assets.Find(m_Clip);
	if (!entry)
	{
		if (m_IsLoaded)
			m_Revision++;
		m_IsLoaded = false;
		m_Played = nullptr;
		m_Doc = m_Saved = ClipDoc();
		return;
	}
	if (entry->Version == m_Version)
		return;
	m_Version = entry->Version;
	if (!std::exchange(m_IsOwnChange, false))
		m_Revision++;
	const auto fail = [&](const Error& error)
	{
		m_IsLoaded = false;
		m_Problem = error.Describe();
		m_Doc = m_Saved = ClipDoc();
	};
	const auto played = assets.Load<Animation>(m_Clip);
	m_Played = played ? *played : nullptr;
	if (!played)
		return fail(played.GetError());
	AnimationCurves curves;
	if (assets.EditableTypeOf(m_Clip))
	{
		const Result<AnyValue> values = assets.ReadValues(m_Clip);
		if (!values)
			return fail(values.GetError());
		curves = *static_cast<const AnimationCurves*>(values->Data());
	}
	else
		curves = ToCurves(*m_Played);
	const AssetId skeleton = curves.Skeleton ? curves.Skeleton : m_BonesId;
	const auto bones = skeleton ? assets.Load<Skeleton>(skeleton) : Result<std::shared_ptr<const Skeleton>>(nullptr);
	m_ClipBones = bones ? *bones : nullptr;
	m_Saved = ClipDoc(std::move(curves), m_ClipBones.get());
	m_Doc = m_Saved;
	m_IsLoaded = true;
	m_Problem.clear();
	Bind();
}

std::string AnimationDesk::FreePath(const std::string& name, const char* ending) const
{
	for (int number = 1;; number++)
	{
		const std::string path =
			std::format("Animations/{}{}{}", name, number > 1 ? std::format(" {}", number) : "", ending);
		std::error_code code;
		if (!std::filesystem::exists(m_Workspace.Edited.ProjectFolder() / PathFromUtf8(path), code))
			return path;
	}
}

void AnimationDesk::Create()
{
	const AssetId made =
		MadeBy(m_Workspace.Run("Asset.Create", Json::MakeObject({{"Path", FreePath("New Clip", ".animation")},
												   {"Values", Json::MakeObject({{"Skeleton", ToJson(m_BonesId)}})}})));
	if (made)
		Open(made);
}

bool AnimationDesk::SetMotions(const std::vector<Motion>& motions, const std::string& label)
{
	Session& session = m_Workspace.Edited;
	session.BeginGroup(label);
	const bool isGood = m_Workspace
							.Run("Component.Set", Json::MakeObject({{"Entities", Json::MakeArray({m_Object.ToText()})},
													  {"Component", "Animator"},
													  {"Values", Json::MakeObject({{"Motions", ToJson(motions)}})}}))
							.has_value();
	static_cast<void>(isGood ? session.EndGroup() : session.CancelGroup());
	return isGood;
}

void AnimationDesk::MakeOwn()
{
	const AssetId old = m_Clip;
	const AssetId made = MadeBy(m_Workspace.Run(
		"Asset.Create", Json::MakeObject({{"Path", FreePath(NameOfClip(), ".animation")}, {"From", old.ToText()}})));
	if (!made)
		return;
	std::string text = std::format("{} is a file of the project now", m_Workspace.Edited.Assets().Find(made)->Path);
	if (IsPlayedByCharacter(old))
	{
		const World& world = m_Workspace.Edited.Scene();
		std::vector<Motion> motions = AnimatorOf(world, m_Object)->Motions;
		for (Motion& motion : motions)
			for (MotionClip& clip : motion.Clips)
				if (clip.Clip == old)
					clip.Clip = made;
		if (SetMotions(motions, "Play its own clip"))
			text += std::format(", and {} plays it", NameOfCharacter());
	}
	Open(made);
	m_Workspace.Say(std::move(text));
}

bool AnimationDesk::IsPlayedByCharacter(AssetId clip) const
{
	const World& world = m_Workspace.Edited.Shown();
	const Animator* animator = AnimatorOf(world, m_Object);
	return animator && std::ranges::any_of(animator->Motions, [&](const Motion& motion)
						   { return std::ranges::find(motion.Clips, clip, &MotionClip::Clip) != motion.Clips.end(); });
}

void AnimationDesk::AddToCharacter(AssetId clip)
{
	const World& world = m_Workspace.Edited.Scene();
	const Animator* animator = AnimatorOf(world, m_Object);
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(clip);
	if (!animator || !entry)
		return;
	std::vector<Motion> motions = animator->Motions;
	std::string name = entry->Name;
	for (int number = 2; animator->Find(name); number++)
		name = std::format("{} {}", entry->Name, number);
	motions.push_back({.Name = name, .Clips = {{clip}}});
	if (SetMotions(motions, std::format("Give {} the motion {}", NameOfCharacter(), name)))
		m_Workspace.Say(std::format("{} can do {} now: Playing of its Animator says when", NameOfCharacter(), name));
}

bool AnimationDesk::Commit(const std::string& label)
{
	const Json curves = CurvesBetween(m_Saved, m_Doc);
	if (curves.AsArray().empty())
		return true;
	Session& session = m_Workspace.Edited;
	session.BeginGroup(label);
	bool isGood = true;
	if (!m_Doc.Curves().Skeleton && m_BonesId) // New joints are asked for there.
		isGood = m_Workspace
					 .Run("Asset.Set", Json::MakeObject({{"Asset", m_Clip.ToText()},
										   {"Values", Json::MakeObject({{"Skeleton", m_BonesId.ToText()}})}}))
					 .has_value();
	isGood =
		isGood &&
		m_Workspace.Run("Animation.SetCurves", Json::MakeObject({{"Animation", m_Clip.ToText()}, {"Curves", curves}}))
			.has_value();
	static_cast<void>(isGood ? session.EndGroup() : session.CancelGroup());
	m_IsOwnChange = isGood;
	if (!isGood)
		TakeBack();
	Load();
	m_IsOwnChange = false;
	return isGood;
}

void AnimationDesk::SetLength(float seconds, float framesPerSecond)
{
	m_Workspace.Run(
		"Asset.Set", Json::MakeObject({{"Asset", m_Clip.ToText()},
						 {"Values", Json::MakeObject({{"Seconds", seconds}, {"FramesPerSecond", framesPerSecond}})}}));
	Load();
}

// --- the pose ---

void AnimationDesk::Bind()
{
	const size_t bones = m_Bones ? m_Bones->Joints.size() : 0, joints = m_Saved.Joints().size();
	m_InClip.assign(bones, -1);
	m_InCharacter.assign(joints, -1);
	std::map<std::string_view, int> names;
	for (size_t i = 0; i < joints; i++)
		names[m_Saved.Joints()[i].Name] = static_cast<int>(i);
	for (size_t i = 0; i < bones; i++)
		if (const auto found = names.find(m_Bones->Joints[i].Name); found != names.end())
		{
			m_InClip[i] = found->second;
			m_InCharacter[static_cast<size_t>(found->second)] = static_cast<int>(i);
		}
}

int AnimationDesk::InClip(int bone) const
{
	return bone >= 0 && static_cast<size_t>(bone) < m_InClip.size() ? m_InClip[static_cast<size_t>(bone)] : -1;
}

int AnimationDesk::InCharacter(int joint) const
{
	return joint >= 0 && static_cast<size_t>(joint) < m_InCharacter.size() ? m_InCharacter[static_cast<size_t>(joint)]
																		   : -1;
}

std::vector<mat4> AnimationDesk::PoseAt(float seconds, const Loose& loose) const
{
	std::vector<mat4> places;
	if (!m_Bones)
		return places;
	places.reserve(m_Bones->Joints.size());
	for (size_t i = 0; i < m_Bones->Joints.size(); i++)
	{
		const SkeletonJoint& bone = m_Bones->Joints[i];
		Placement place = bone.Rest;
		if (const int joint = m_IsLoaded ? InClip(static_cast<int>(i)) : -1; joint >= 0)
		{
			std::array<std::optional<vec3>, 3> values;
			for (const JointPart part : s_JointParts)
				if (const auto found = loose.find({joint, part}); found != loose.end())
					values[static_cast<size_t>(part)] = found->second;
			place = m_Doc.PlaceOf(joint, bone.Rest, seconds, values);
		}
		const mat4 own = ToMatrix(place);
		places.push_back(bone.Parent < 0 ? own : MultiplyPlaces(places[static_cast<size_t>(bone.Parent)], own));
	}
	return places;
}

} // namespace Engine::Editor::Ui
