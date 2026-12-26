#include "Editor/Window/Animation/AnimationDesk.h"

#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Assets/Model.h"
#include "Engine/Core/File.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr const char *s_OfCharacter = "Character", *s_OfProject = "Project"; // Names of groups of clips.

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

std::string FreeMotionName(const Animator& animator, const std::string& wanted)
{
	std::string name = wanted;
	for (int number = 2; animator.Find(name); number++)
		name = std::format("{} {}", wanted, number);
	return name;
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
	if (m_Model && !m_BonesId && std::exchange(m_ModelReadAt, assets.Revision()) != assets.Revision())
		TakeModel(m_Model); // Its file may be good again.
	FollowHistory();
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
	// An empty page is for a character that has nothing. This one may have got something since it was looked at.
	if (!m_Clip && m_Bones)
		if (const size_t now = StampOfCharacter(); std::exchange(m_SearchedAt, now) != now)
			if (const AssetId first = FirstClip())
				Open(first);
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

std::string AnimationDesk::WhyNoBones() const
{
	AssetDatabase& assets = m_Workspace.Edited.Assets();
	if (const AssetEntry* model = assets.Find(m_Model))
		return model->Problem.empty() ? "It has no skeleton" : model->Problem;
	const Animator* animator = AnimatorNow();
	if (!animator || !animator->Skeleton)
		return "Its Animator has no Skeleton";
	const auto bones = assets.Load<Skeleton>(animator->Skeleton);
	return bones ? "" : bones.GetError().Describe();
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

// Of a character that was just taken: what it does, unless what is open is for it as well. What was made for another
// one is not, although joints may have the same names: its keys would go into that.
void AnimationDesk::OpenFirst()
{
	if (m_Played && Fits(*m_Played) &&
		(!m_Played->Skeleton || m_Played->Skeleton == m_BonesId || IsPlayedByCharacter(m_Clip)))
		return;
	const AssetId first = FirstClip();
	if (first != m_Clip)
		return Open(first);
	if (first)
		return;
	m_Opened++; // The empty page of another character is another one, although neither has a file.
	m_Revision++;
}

// What the character plays, else what it has besides, else what was made for its skeleton. Null: it has nothing.
AssetId AnimationDesk::FirstClip()
{
	AssetDatabase& assets = m_Workspace.Edited.Assets();
	if (!m_Bones)
		return {};
	const auto suits = [&](AssetId clip)
	{
		if (!assets.Find(clip))
			return false;
		const auto read = assets.Load<Animation>(clip);
		return !read || Fits(**read); // One that cannot be read is shown as that.
	};
	if (const Animator* animator = AnimatorNow())
	{
		const auto graph = assets.Find(animator->Graph) ? assets.Load<AnimationGraph>(animator->Graph)
														: Result<std::shared_ptr<const AnimationGraph>>(nullptr);
		if (graph && *graph)
			for (const GraphNode& node : (*graph)->Nodes)
				if (suits(node.Clip))
					return node.Clip;
		if (const Motion* motion = animator->Find(animator->Playing))
			for (const MotionClip& clip : motion->Clips)
				if (suits(clip.Clip))
					return clip.Clip;
	}
	for (const ClipGroup& group : Clips())
	{
		const std::string_view name = group.Name;
		for (const Listed& clip : group.Clips)
			if (name == s_OfCharacter ? suits(clip.Asset)
									  : name == s_OfProject && ReadFacts(clip.Asset).Skeleton == m_BonesId)
				return clip.Asset;
	}
	return {};
}

// --- the clip ---

std::string AnimationDesk::NameOfClip() const
{
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(m_Clip);
	return entry ? entry->Name : PathToUtf8(PathFromUtf8(FreePath("New Clip", ".animation")).stem());
}

bool AnimationDesk::CanChange() const
{
	return m_IsLoaded && m_Workspace.IsEditing() && !IsLocked(m_Clip);
}

bool AnimationDesk::IsPart(AssetId clip) const
{
	return m_Workspace.Edited.Assets().EditableTypeOf(clip) == nullptr;
}

LockedClip AnimationDesk::LockOf(AssetId clip) const
{
	return {PathToUtf8(m_Workspace.Edited.ProjectFolder()), clip};
}

bool AnimationDesk::IsLocked(AssetId clip) const
{
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	const AssetEntry* entry = assets.Find(clip);
	if (!entry)
		return false;
	if (IsPart(clip))
	{
		const std::vector<LockedClip>& locked = m_Workspace.Settings().LockedClips;
		return std::ranges::find(locked, LockOf(clip)) != locked.end();
	}
	if (clip == m_Clip && entry->Version == m_Version)
		return m_Saved.Curves().IsLocked;
	return ReadFacts(clip).IsLocked;
}

const AnimationDesk::ClipFacts& AnimationDesk::ReadFacts(AssetId clip) const
{
	AssetDatabase& assets = m_Workspace.Edited.Assets();
	const AssetEntry* entry = assets.Find(clip);
	ClipFacts& facts = m_Facts[clip];
	if (!entry || facts.Version == entry->Version)
		return facts;
	facts = {.Version = entry->Version};
	if (IsPart(clip)) // Also of what a plugin brings: that has no file to read values from.
	{
		if (const auto played = assets.Load<Animation>(clip))
			facts.Skeleton = (*played)->Skeleton;
	}
	else if (const Result<AnyValue> values = assets.ReadValues(clip))
	{
		const auto& curves = *static_cast<const AnimationCurves*>(values->Data());
		facts.IsLocked = curves.IsLocked;
		facts.Skeleton = curves.Skeleton;
	}
	return facts;
}

void AnimationDesk::SetLocked(AssetId clip, bool isLocked)
{
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(clip);
	if (!entry)
		return;
	if (IsPart(clip)) // Its file is the model's, and nothing is written into that.
	{
		std::vector<LockedClip>& locked = m_Workspace.Settings().LockedClips;
		std::erase(locked, LockOf(clip));
		if (isLocked)
			locked.push_back(LockOf(clip));
		return;
	}
	m_IsOwnChange =
		m_Workspace
			.Run("Asset.Set",
				Json::MakeObject({{"Asset", clip.ToText()}, {"Values", Json::MakeObject({{"IsLocked", isLocked}})}}),
				{.Label = std::format("{} {}", isLocked ? "Lock" : "Unlock", entry->Name)})
			.has_value() &&
		clip == m_Clip;
	Load();
	m_IsOwnChange = false;
}

size_t AnimationDesk::StampOfCharacter() const
{
	size_t stamp = m_Workspace.Edited.Assets().Revision() * 31 + m_BonesId.Value;
	if (const Animator* animator = AnimatorNow())
	{
		stamp = stamp * 31 + animator->Graph.Value;
		for (const Motion& motion : animator->Motions)
			for (const MotionClip& clip : motion.Clips)
				stamp = stamp * 31 + clip.Clip.Value;
	}
	return stamp;
}

const std::vector<AnimationDesk::ClipGroup>& AnimationDesk::Clips()
{
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	const Animator* animator = AnimatorNow();
	const size_t stamp = StampOfCharacter();
	if (stamp == m_GroupsOf && !m_Groups.empty())
		return m_Groups;
	m_GroupsOf = stamp;
	m_Groups = {{s_OfCharacter, {}}, {s_OfProject, {}}, {"Other Models", {}}};
	std::vector<AssetId> taken;
	const auto put = [&](size_t group, const AssetEntry& entry)
	{
		if (std::ranges::find(taken, entry.Id) != taken.end())
			return;
		taken.push_back(entry.Id);
		m_Groups[group].Clips.push_back({.Asset = entry.Id, .Name = entry.Name});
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
	// One that got its own file has the name of the model's, and so may clips of several models: those say whose they
	// are.
	std::map<std::string, int> names;
	for (const ClipGroup& group : m_Groups)
		for (const Listed& clip : group.Clips)
			names[clip.Name]++;
	for (ClipGroup& group : m_Groups)
		for (Listed& clip : group.Clips)
			if (const AssetEntry* model = assets.Find(assets.Find(clip.Asset)->Whole); model && names[clip.Name] > 1)
				clip.Name += std::format(" ({})", model->Name);
	return m_Groups;
}

void AnimationDesk::Open(AssetId clip)
{
	if (clip == m_Clip)
		return;
	m_Clip = clip;
	m_Opened++;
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
	if (!entry && m_Bones)
		return Draft();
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

void AnimationDesk::Draft()
{
	const bool isSame = m_Saved.Curves().Skeleton == m_BonesId;
	if (m_IsLoaded && m_ClipBones == m_Bones && isSame)
		return;
	if (m_IsLoaded && !isSame)
		m_Opened++; // That of another character is another one, although neither has a file.
	m_Revision++;
	m_Played = nullptr;
	m_ClipBones = m_Bones;
	m_Saved = m_Doc = ClipDoc({.Skeleton = m_BonesId}, m_ClipBones.get());
	m_IsLoaded = true;
	m_Problem.clear();
	Bind();
}

std::string AnimationDesk::FreePath(const std::string& name, const char* ending) const
{
	return Ui::FreePath(m_Workspace.Edited, "Animations", FileNameFrom(name, "Clip") + ending);
}

AssetId AnimationDesk::MakeEmpty(const std::string& name)
{
	return MadeBy(
		m_Workspace.Run("Asset.Create", Json::MakeObject({{"Path", FreePath(name, ".animation")},
											{"Values", Json::MakeObject({{"Skeleton", ToJson(m_BonesId)}})}})));
}

void AnimationDesk::Create()
{
	if (const AssetId made = MakeEmpty("New Clip"))
		Open(made);
}

bool AnimationDesk::SetMotions(const std::vector<Motion>& motions, const std::string& label)
{
	return m_Workspace
		.Run("Component.Set",
			Json::MakeObject({{"Entities", Json::MakeArray({m_Object.ToText()})}, {"Component", "Animator"},
				{"Values", Json::MakeObject({{"Motions", ToJson(motions)}})}}),
			{.Label = label})
		.has_value();
}

void AnimationDesk::Duplicate(AssetId clip)
{
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(clip);
	if (!entry)
		return;
	const std::string name = entry->Name, folder = PathToUtf8(PathFromUtf8(entry->Path).parent_path()),
					  path = IsPart(clip) ? FreePath(name, ".animation")
										  : Ui::FreePath(m_Workspace.Edited, folder, name + ".animation");
	const AssetId made =
		MadeBy(m_Workspace.Run("Asset.Create", Json::MakeObject({{"Path", path}, {"From", clip.ToText()},
												   {"Values", Json::MakeObject({{"IsLocked", false}})}})));
	if (!made)
		return;
	Open(made);
	m_Workspace.Say(std::format("{} is a copy of {}", m_Workspace.Edited.Assets().Find(made)->Path, name));
}

// --- changes ---

uint64_t AnimationDesk::LastStep() const
{
	const History& history = m_Workspace.Edited.GetHistory();
	return history.CanUndo() ? history.Steps()[history.Position() - 1].Number : 0;
}

void AnimationDesk::FollowHistory()
{
	if (m_LastStep == LastStep())
		return;
	m_LastStep = LastStep();
	const History& history = m_Workspace.Edited.GetHistory();
	const std::vector<History::Step>& steps = history.Steps();
	std::erase_if(m_MadeOwn,
		[&](MadeOwn& made)
		{
			const auto step = std::ranges::find(steps, made.Step, &History::Step::Number);
			if (step == steps.end()) // Something else was done in its place, or it is too long ago.
			{
				// Undone before, while nobody looked here.
				if (made.IsDone && m_Clip == made.Own && IsPlayedByCharacter(made.Part) &&
					!IsPlayedByCharacter(made.Own))
				{
					m_Clip = made.Part;
					m_Version = 0;
				}
				return true;
			}
			const bool isDone = static_cast<size_t>(step - steps.begin()) < history.Position();
			const AssetId from = isDone ? made.Part : made.Own, to = isDone ? made.Own : made.Part;
			// Not if it is undone and the file was opened anew since then, nor if the file was deleted.
			if (isDone != made.IsDone && m_Clip == from && m_Workspace.Edited.Assets().Find(to))
			{
				m_Clip = to;
				m_Version = 0;
			}
			made.IsDone = isDone;
			return false;
		});
}

// A file of the project with what the open clip has, which the character plays from now on wherever it played that one.
AssetId AnimationDesk::MakeOwn(const std::string& name)
{
	const AssetId made = MadeBy(m_Workspace.Run(
		"Asset.Create", Json::MakeObject({{"Path", FreePath(name, ".animation")}, {"From", m_Clip.ToText()}})));
	const Animator* animator = made ? AnimatorNow() : nullptr;
	if (!animator)
		return made;
	const AssetId graph = animator->Graph;
	bool isGood = true;
	if (IsMotionOfCharacter(m_Clip))
	{
		std::vector<Motion> motions = animator->Motions;
		for (Motion& motion : motions)
			for (MotionClip& clip : motion.Clips)
				if (clip.Clip == m_Clip)
					clip.Clip = made;
		isGood = SetMotions(motions, {});
	}
	return isGood && PutIntoGraph(graph, made) ? made : AssetId();
}

// In the place of the open one, wherever that is in it.
bool AnimationDesk::PutIntoGraph(AssetId graph, AssetId clip)
{
	const auto now = graph ? m_Workspace.Edited.Assets().Load<AnimationGraph>(graph)
						   : Result<std::shared_ptr<const AnimationGraph>>(nullptr);
	Json parts = Json::MakeArray();
	if (now && *now)
		for (const GraphNode& node : (*now)->Nodes)
			if (node.Clip == m_Clip)
				parts.Append(Json::MakeObject({{"Id", static_cast<int64_t>(node.Id)}, {"Clip", clip.ToText()}}));
	return parts.AsArray().empty() ||
		   m_Workspace
			   .Run("AnimationGraph.Set", Json::MakeObject({{"Graph", graph.ToText()}, {"Parts", std::move(parts)}}))
			   .has_value();
}

// All of it is one step of the history. `name`: of the file, for a clip that has none of its own yet.
bool AnimationDesk::Change(const std::string& label, const std::string& name,
	const std::function<bool(AssetId clip)>& change, const std::string& remark)
{
	Session& session = m_Workspace.Edited;
	const uint64_t before = LastStep();
	session.BeginGroup(label);
	const AssetId clip = !m_Clip ? MakeEmpty(name) : IsPart(m_Clip) ? MakeOwn(name) : m_Clip;
	if (!m_Clip && clip)
		m_Begun.insert(clip);
	const bool isFirst = m_Begun.contains(clip) && m_Saved.Curves().Joints.empty();
	const bool isGood = clip && change(clip) && (!isFirst || GiveFirst(clip));
	static_cast<void>(isGood ? session.EndGroup() : session.CancelGroup());
	std::string text = remark;
	if (isGood && clip != m_Clip)
	{
		if (LastStep() != before && m_Clip)
			m_MadeOwn.push_back({m_Clip, clip, LastStep()});
		m_LastStep = LastStep();
		m_Clip = clip;
		m_Version = 0;
		text += std::format("{}{} is a file of the project now{}", text.empty() ? "" : ". ",
			session.Assets().Find(clip)->Path,
			IsPlayedByCharacter(clip) ? std::format(", and {} plays it", NameOfCharacter()) : "");
	}
	m_IsOwnChange = isGood;
	Load();
	m_IsOwnChange = false;
	if (isGood && !text.empty())
		m_Workspace.Say(std::move(text));
	return isGood;
}

bool AnimationDesk::GiveFirst(AssetId clip)
{
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	const Animator* animator = AnimatorNow();
	const auto isThere = [&](const MotionClip& one) { return assets.Find(one.Clip) != nullptr; };
	if (!animator || assets.Find(animator->Graph) ||
		std::ranges::any_of(
			animator->Motions, [&](const Motion& motion) { return std::ranges::any_of(motion.Clips, isThere); }))
		return true;
	// What it names is all gone, but may only be missing for now: just the motion that it plays gets this one instead.
	std::vector<Motion> motions = animator->Motions;
	std::string playing = animator->Playing;
	if (const auto now = std::ranges::find(motions, playing, &Motion::Name); now != motions.end())
		now->Clips = {{clip}};
	else
	{
		playing = FreeMotionName(*animator, assets.Find(clip)->Name);
		motions.push_back({.Name = playing, .Clips = {{clip}}});
	}
	Json values = Json::MakeObject({{"Motions", ToJson(motions)}, {"Playing", playing}});
	if (animator->Graph) // With one, motions do not count.
		values.Set("Graph", ToJson(AssetId()));
	return m_Workspace
		.Run("Component.Set", Json::MakeObject({{"Entities", Json::MakeArray({m_Object.ToText()})},
								  {"Component", "Animator"}, {"Values", std::move(values)}}))
		.has_value();
}

bool AnimationDesk::IsPlayedByCharacter(AssetId clip) const
{
	const Animator* animator = AnimatorNow();
	if (!animator || !animator->Graph)
		return IsMotionOfCharacter(clip);
	const auto graph = m_Workspace.Edited.Assets().Load<AnimationGraph>(animator->Graph);
	return graph && *graph && std::ranges::find((*graph)->Nodes, clip, &GraphNode::Clip) != (*graph)->Nodes.end();
}

bool AnimationDesk::IsMotionOfCharacter(AssetId clip) const
{
	const Animator* animator = AnimatorNow();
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
	const std::string name = FreeMotionName(*animator, entry->Name);
	motions.push_back({.Name = name, .Clips = {{clip}}});
	if (SetMotions(motions, std::format("Give {} the motion {}", NameOfCharacter(), name)))
		m_Workspace.Say(std::format("{} can do {} now: Playing of its Animator says when", NameOfCharacter(), name));
}

bool AnimationDesk::Commit(const std::string& label, const std::string& remark)
{
	const Json curves = CurvesBetween(m_Saved, m_Doc);
	if (curves.AsArray().empty())
		return true;
	const bool needsSkeleton = !m_Doc.Curves().Skeleton && m_BonesId; // New joints are asked for there.
	const bool isGood = Change(
		label, NameOfClip(),
		[&](AssetId clip)
		{
			const auto run = [&](const char* command, Json arguments)
			{ return m_Workspace.Run(command, arguments).has_value(); };
			return (!needsSkeleton ||
					   run("Asset.Set", Json::MakeObject({{"Asset", clip.ToText()},
											{"Values", Json::MakeObject({{"Skeleton", m_BonesId.ToText()}})}}))) &&
				   run("Animation.SetCurves", Json::MakeObject({{"Animation", clip.ToText()}, {"Curves", curves}}));
		},
		remark);
	if (!isGood)
		TakeBack();
	return isGood;
}

void AnimationDesk::SetLength(float seconds, float framesPerSecond)
{
	const AnimationCurves& now = m_Saved.Curves();
	if (std::abs(seconds - now.Seconds) < 1e-4f && framesPerSecond == now.FramesPerSecond)
		return;
	const Json values = Json::MakeObject({{"Seconds", seconds}, {"FramesPerSecond", framesPerSecond}});
	if (Change(std::format("Length of {}", NameOfClip()), NameOfClip(),
			[&](AssetId clip)
			{
				return m_Workspace.Run("Asset.Set", Json::MakeObject({{"Asset", clip.ToText()}, {"Values", values}}))
					.has_value();
			}))
		m_Revision++; // Frames and what is seen of them are others now.
}

bool AnimationDesk::Rename(const std::string& name)
{
	const std::string now = NameOfClip();
	if (name == now || name.find_first_not_of(" .") == std::string::npos)
		return true;
	if (!IsFileName(m_Workspace, name))
		return false;
	if (IsPart(m_Clip))
		return Change(std::format("Rename {} to {}", now, name), name, [](AssetId) { return true; });
	const std::string path = m_Workspace.Edited.Assets().Find(m_Clip)->Path,
					  to = PathToUtf8(PathFromUtf8(path).replace_filename(PathFromUtf8(name + ".animation")));
	return m_Workspace.Run("File.Move", Json::MakeObject({{"Path", path}, {"To", to}})).has_value();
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
