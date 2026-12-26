#pragma once
// What the panels of the Animation page have in common: the character that is shown, and the clip that is open in the
// Timeline. The clip is a copy that runs ahead of the asset while its keys are dragged; Commit has the commands of the
// session do the same to the asset.
#include "Editor/Animation/ClipDoc.h"
#include "Editor/Window/Workspace.h"
#include "Engine/Animation/Animation.h"
#include "Engine/Animation/Skeleton.h"

#include <map>
#include <set>

namespace Engine::Editor::Ui
{

class AnimationDesk
{
public:
	struct Listed // A clip or a character to choose.
	{
		AssetId Asset;
		EntityId Entity; // A character of the scene.
		std::string Name;
	};
	struct ClipGroup
	{
		const char* Name = "";
		std::vector<Listed> Clips;
	};

	explicit AnimationDesk(Workspace& workspace)
		: m_Workspace(workspace)
	{
	}

	// Once in a picture, by whichever of the panels comes first: to what was selected, and to what somebody else
	// changed.
	void Follow();

	// --- the character ---

	EntityId Object() const { return m_Object; }     // Null: it is a model of its own, or there is none.
	AssetId ShownModel() const { return m_Model; }   // Null: it is an entity, or only a skeleton.
	AssetId SkeletonId() const { return m_BonesId; } // Null: there is no character.
	const std::shared_ptr<const Skeleton>& Bones() const { return m_Bones; }
	std::string NameOfCharacter() const;
	std::string WhyNoBones() const;             // If there is a character, but no Bones.
	const struct Animator* AnimatorNow() const; // Of the entity: in the game, while one is played. Null: it has none.
	std::vector<Listed> Characters() const;     // Those of the scene, then the models that have a skeleton.
	void TakeEntity(EntityId entity);
	void TakeModel(AssetId model);

	// --- the clip ---

	// A character for whom none is open has an empty one without a file: HasClip, but this is null. The first thing
	// that is done to it makes the file, in the same step of the history.
	AssetId Clip() const { return m_Clip; }
	std::string NameOfClip() const; // Or what the file will be called.
	bool HasClip() const { return m_IsLoaded; }
	const std::string& Problem() const { return m_Problem; } // Why it has not, if there is one.
	// Now. A clip that is a part of a model's file gets a file of its own by the first change, in the same step of the
	// history, and the character plays that one from then on.
	bool CanChange() const;
	bool IsPart(AssetId clip) const; // Of a model's file or of what a plugin brings: neither is changed here.
	bool IsLocked(AssetId clip) const;
	void SetLocked(AssetId clip, bool isLocked);
	const ClipDoc& Doc() const { return m_Doc; }
	// Another number whenever the clip became another one without the Timeline having done it.
	uint64_t Revision() const { return m_Revision; }
	// Another number whenever another clip was opened, but not when this one got its own file or is the model's again.
	uint64_t Opened() const { return m_Opened; }
	const std::vector<ClipGroup>& Clips();
	void Open(AssetId clip);
	void Create();                        // An empty one for the character, and opens it.
	void Duplicate(AssetId clip);         // As a file of the project, and opens it. The character plays what it played.
	bool Rename(const std::string& name); // The open one. False: it could not be done, and was said.
	void AddToCharacter(AssetId clip);    // As something it can do.
	bool IsPlayedByCharacter(AssetId clip) const; // By its graph, or by its motions if it has none.
	bool IsMotionOfCharacter(AssetId clip) const;

	void Show(ClipDoc doc) { m_Doc = std::move(doc); } // Ahead of the asset, while something is dragged.
	void TakeBack() { m_Doc = m_Saved; }
	// Has the commands do what was done to the clip, as one step. False: it could not be done, was said and is taken
	// back. `remark` is said when it is done.
	bool Commit(const std::string& label, const std::string& remark = {});
	void SetLength(float seconds, float framesPerSecond);

	// Where the clip has each joint of the character, in the model. `loose`: numbers in place of what the curves say,
	// by the clip's joint and the part.
	using Loose = std::map<std::pair<int, JointPart>, vec3>;
	std::vector<mat4> PoseAt(float seconds, const Loose& loose = {}) const;
	int InClip(int bone) const; // The clip's number of a joint of the character. -1: the clip does not know it.
	int InCharacter(int joint) const;

	// For a new file in the folder Animations.
	std::string FreePath(const std::string& name, const char* ending) const;

private:
	LockedClip LockOf(AssetId clip) const;
	struct ClipFacts // As they were read, with the version of its file then.
	{
		uint32_t Version = 0;
		bool IsLocked = false;
		AssetId Skeleton; // That it was made for.
	};
	const ClipFacts& ReadFacts(AssetId clip) const;
	struct MadeOwn // By a step of the history: undoing that shows the model's clip again.
	{
		AssetId Part, Own;
		uint64_t Step = 0; // Its History::Step::Number.
		bool IsDone = true;
	};
	Entity FindCharacter(EntityId from) const; // With an Animator: itself, above it or below it.
	AssetId ModelWith(AssetId skeleton) const;
	bool Fits(const Animation& clip) const;
	void TakeBones(AssetId skeleton);
	void OpenFirst();
	AssetId FirstClip();
	size_t StampOfCharacter() const; // Another one when it may have other clips.
	void Load();
	void Draft();
	void Bind();
	uint64_t LastStep() const; // Of those that are done. 0: there is none.
	void FollowHistory();
	AssetId MakeEmpty(const std::string& name);
	AssetId MakeOwn(const std::string& name);
	bool PutIntoGraph(AssetId graph, AssetId clip);
	bool Change(const std::string& label, const std::string& name, const std::function<bool(AssetId clip)>& change,
		const std::string& remark = {});
	bool GiveFirst(AssetId clip); // To the character, if that does nothing yet. False: it could not be done.
	bool SetMotions(const std::vector<struct Motion>& motions, const std::string& label);

	Workspace& m_Workspace;
	EntityId m_Object;
	AssetId m_Model;
	AssetId m_BonesId;
	std::shared_ptr<const Skeleton> m_Bones;
	AssetId m_LastAsset; // What was selected when it was looked the last time.
	EntityId m_LastObject;
	bool m_HasLooked = false;
	uint64_t m_ModelReadAt = 0; // AssetDatabase::Revision, when m_Model had no skeleton.

	AssetId m_Clip;
	std::set<AssetId> m_Begun; // Those whose files were made of empty pages.
	size_t m_SearchedAt = 0;   // StampOfCharacter, when nothing was found for the empty page.
	uint32_t m_Version = 0;    // Of the asset, as it was read.
	bool m_IsLoaded = false;
	bool m_IsOwnChange = false;
	std::string m_Problem;
	std::shared_ptr<const Animation> m_Played; // Held, so that it is not read anew for every question.
	std::shared_ptr<const Skeleton> m_ClipBones;
	ClipDoc m_Doc, m_Saved;
	std::vector<int> m_InClip, m_InCharacter;
	uint64_t m_Revision = 1, m_Opened = 0;
	std::vector<MadeOwn> m_MadeOwn;
	uint64_t m_LastStep = 0; // When m_MadeOwn was compared with the history.
	mutable std::map<AssetId, ClipFacts> m_Facts;

	std::vector<ClipGroup> m_Groups;
	uint64_t m_GroupsOf = 0; // What they were gathered of.
};

} // namespace Engine::Editor::Ui
