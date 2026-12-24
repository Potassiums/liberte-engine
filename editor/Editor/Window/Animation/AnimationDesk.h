#pragma once
// What the panels of the Animation page have in common: the character that is shown, and the clip that is open in the
// Timeline. The clip is a copy that runs ahead of the asset while its keys are dragged; Commit has the commands of the
// session do the same to the asset.
#include "Editor/Animation/ClipDoc.h"
#include "Editor/Window/Workspace.h"
#include "Engine/Animation/Animation.h"
#include "Engine/Animation/Skeleton.h"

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
		bool IsOwn = false; // A file of the project that can be changed.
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
	const struct Animator* AnimatorNow() const; // Of the entity: in the game, while one is played. Null: it has none.
	std::vector<Listed> Characters() const;     // Those of the scene, then the models that have a skeleton.
	void TakeEntity(EntityId entity);
	void TakeModel(AssetId model);

	// --- the clip ---

	AssetId Clip() const { return m_Clip; }
	std::string NameOfClip() const;
	bool HasClip() const { return m_IsLoaded; }
	const std::string& Problem() const { return m_Problem; } // Why it has not, if there is one.
	bool CanChange() const;
	const ClipDoc& Doc() const { return m_Doc; }
	// Another number whenever the clip became another one without the Timeline having done it.
	uint64_t Revision() const { return m_Revision; }
	const std::vector<ClipGroup>& Clips();
	void Open(AssetId clip);
	void Create(); // An empty one for the character, and opens it.
	// A file of the project with what the clip has, for one that cannot be changed. It is opened, and the character
	// plays it from now on wherever it played the other.
	void MakeOwn();
	void AddToCharacter(AssetId clip); // As something it can do.
	bool IsPlayedByCharacter(AssetId clip) const;

	void Show(ClipDoc doc) { m_Doc = std::move(doc); } // Ahead of the asset, while something is dragged.
	void TakeBack() { m_Doc = m_Saved; }
	// Has the commands do what was done to the clip, as one step. False: it could not be done, was said and is taken
	// back.
	bool Commit(const std::string& label);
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
	Entity FindCharacter(EntityId from) const; // With an Animator: itself, above it or below it.
	AssetId ModelWith(AssetId skeleton) const;
	bool Fits(const Animation& clip) const;
	void TakeBones(AssetId skeleton);
	void OpenFirst();
	void Load();
	void Bind();
	bool SetMotions(const std::vector<struct Motion>& motions, const std::string& label);

	Workspace& m_Workspace;
	EntityId m_Object;
	AssetId m_Model;
	AssetId m_BonesId;
	std::shared_ptr<const Skeleton> m_Bones;
	AssetId m_LastAsset; // What was selected when it was looked the last time.
	EntityId m_LastObject;
	bool m_HasLooked = false;

	AssetId m_Clip;
	uint32_t m_Version = 0; // Of the asset, as it was read.
	bool m_IsLoaded = false;
	bool m_IsOwnChange = false;
	std::string m_Problem;
	std::shared_ptr<const Animation> m_Played; // Held, so that it is not read anew for every question.
	std::shared_ptr<const Skeleton> m_ClipBones;
	ClipDoc m_Doc, m_Saved;
	std::vector<int> m_InClip, m_InCharacter;
	uint64_t m_Revision = 1;

	std::vector<ClipGroup> m_Groups;
	uint64_t m_GroupsOf = 0; // What they were gathered of.
};

} // namespace Engine::Editor::Ui
