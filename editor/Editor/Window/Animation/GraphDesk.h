#pragma once
// What the Animation Graph and the State Machine work on together: the graph that is open, and a character that plays
// it. The graph is a copy that runs ahead of the asset while something is dragged. Whatever was done to it, Commit
// finds out what became different and has the commands of the session do the same to the asset.
//
// Where no graph is open it is a draft: an empty one that has no file. The first thing that is done to it, beside
// moving what lies there, makes the file in the same step of the history, and the character plays it from then on. A
// graph without a state machine has an empty one to show in the same way.
//
// While a game is played it is the game's character that is shown, as it is now. Else it is one that belongs to the
// panels alone: its parameters can be tried out without changing anything.
#include "Editor/Window/Animation/AnimationDesk.h"
#include "Editor/Window/NodeCanvas.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Animation/Animator.h"

#include <map>

namespace Engine::Editor::Ui
{

// Beside the states of a machine lie the two places where transitions begin.
inline constexpr uint32_t s_EntryId = 0xffffffff, s_AnyId = 0xfffffffe;

class GraphDesk
{
public:
	struct PathStep
	{
		uint32_t Id = 0; // Of a machine or a state. 0: the graph.
		bool IsMachine = false;
		std::string Name;
	};

	GraphDesk(Workspace& workspace, AnimationDesk& characters)
		: m_Workspace(workspace),
		  m_Characters(characters)
	{
	}

	// By each of the panels in every picture. The time goes on only once.
	void Follow();
	void Stay() { m_InGame = FindInGame(); } // Or this, to show the same graph as before: its character may be gone.

	// --- which graph ---

	AssetId Id() const { return m_Id; } // Null: a draft.
	bool IsDraft() const { return !m_Id; }
	bool HasGraph() const { return m_Loaded != nullptr; } // Or a draft. Else its file cannot be read.
	std::string Name() const;
	void Open(AssetId graph);
	// A new one, which the character of the scene plays from now on. `isFromMotions`: it does what that did before.
	void Create(bool isFromMotions);
	bool HasMotions() const; // The character: something to begin with.
	bool CanBeGiven() const; // There is a character in the scene, and it plays something else.
	void GiveToCharacter();
	// Another number whenever the graph became another one without a panel having done it.
	uint64_t Revision() const { return m_Revision; }

	AnimationGraph Graph;
	const std::vector<GraphProblem>& Problems() const { return m_Problems; }
	const std::string* ProblemOf(uint32_t id) const;

	// --- which part of it ---

	uint32_t Sheet() const { return m_Sheet; }     // The state whose nodes are shown. 0: those of the graph itself.
	uint32_t Machine() const { return m_Machine; } // Whose states are shown. 0: one that is not in the graph yet,
	GraphNode& ShownMachine() { return m_Machine ? *Graph.Find(m_Machine) : m_NextMachine; }
	const GraphNode& ShownMachine() const { return m_Machine ? *Graph.Find(m_Machine) : m_NextMachine; }
	void NeedMachine(); // and this puts it there, for the first state. It goes to the Output if nothing does so far.
	// In the panel that shows it, from the next picture on: what is in a state or a machine, or with 0 in the graph.
	void OpenPart(uint32_t id);
	void ShowPart(uint32_t id); // A node, a state or a transition, and picks it.
	CanvasView& NodesView() { return m_Views[{m_Id, m_Sheet}]; }
	CanvasView& StatesView() { return m_Views[{m_Id, m_Machine ? m_Machine : s_NextMachineId}]; }
	std::vector<PathStep> PathTo(uint32_t id) const; // From the graph down to a state or a machine.
	std::string NameOfPart(uint32_t id) const;       // Of a transition: "Idle > Walk".

	// --- what is done to it ---

	// Has the commands do what was done to the graph, as one step. `isDone`: false while something is still dragged;
	// all of a drag is one step as well. False: it could not be done, was said and is taken back.
	bool Commit(const std::string& label, bool isDone = true);
	void TakeBack();
	void Raise(uint32_t node);
	// Beside the ones they are copied from. Returns the copies, that are committed when they lie where they belong.
	std::vector<uint32_t> Duplicate(const std::vector<uint32_t>& ids);
	void Copy(const std::vector<uint32_t>& ids) const;
	bool CanPaste() const;
	// Nodes among those that are shown, or states. Returns them; none if there are none.
	std::vector<uint32_t> Paste(vec2 at, bool isOfStates);
	// `label`: of the step. Empty: what it connects.
	bool Connect(
		uint32_t from, const NodeEnd& input, const std::optional<GraphWire>& instead, const std::string& label = {});
	// Another pose for a blend or a sequence. None: it has as many as there can be.
	std::optional<size_t> AddInput(uint32_t node);

	// `name`: a wish. Returns what it is called, or nothing if it could not be made.
	std::string AddParameter(ParameterKind kind, const std::string& name);
	bool SetParameter(const std::string& name, Json changes, const std::string& label, bool isDone = true);
	void RemoveParameter(const std::string& name);
	size_t CountUses(std::string_view parameter) const;

	// --- how it is played ---

	bool IsInGame() const { return m_InGame != nullptr; }
	const GraphPlay& Live() const { return m_InGame ? m_InGame->InGraph : m_Own.InGraph; }
	float ValueOf(const GraphParameter& parameter) const;
	void SetValue(const GraphParameter& parameter, float value); // No step of the history.
	vec3 Vec3Of(const GraphParameter& parameter) const;          // The same of one of that kind.
	void SetVec3(const GraphParameter& parameter, vec3 value);
	quat QuatOf(const GraphParameter& parameter) const;
	void SetQuat(const GraphParameter& parameter, quat value);
	bool WasFired(const std::string& trigger) const; // Just now.
	// What a formula of the graph gives now. `seconds`: in the state, for a condition.
	Result<float> Work(const std::string& formula, std::optional<float> seconds = {}) const;
	const std::vector<mat4>& Places() const { return m_Places; } // Of the character's joints.

	bool IsRunning() const { return m_IsRunning; }
	void Run(bool isRunning) { m_IsRunning = isRunning; }
	void StepOnce();
	void Restart(); // With the parameters as they are from the start.
	void Ask(uint32_t stateOrTransition);
	float Speed = 1;

	// --- clips ---

	std::string NameOfClip(AssetId clip) const;            // "" for none.
	std::shared_ptr<const Animation> ClipOf(AssetId clip); // Null: it cannot be read.

private:
	static constexpr uint32_t s_NextMachineId = 0xfffffffd; // For its view: 0 is the graph's own.

	void Load();
	void Take(std::shared_ptr<const AnimationGraph> graph);
	AssetId MakeFile(bool isFromMotions);
	bool CommitDraft(const std::string& label);
	bool IsBegunAnew() const; // Its first step was undone, and something is in it again.
	const Animator* FindInGame() const;
	void Play();
	void TurnToWanted();
	bool RunForGraph(const char* command, const char* what, Json list, const RunOptions& options = {});

	Workspace& m_Workspace;
	AnimationDesk& m_Characters;
	AssetId m_Id;
	std::shared_ptr<const AnimationGraph> m_Loaded; // The asset or the draft as Graph began, or as it was committed.
	GraphNode m_NextMachine = MakeGraphNode(GraphNodeKind::StateMachine);
	AssetId m_Begun; // The last one whose file was made of a draft.
	std::vector<GraphProblem> m_Problems;
	std::vector<uint32_t> m_Order; // Of the nodes: the last one lies on top.
	uint32_t m_Sheet = 0, m_Machine = 0;
	std::map<std::pair<AssetId, uint32_t>, CanvasView> m_Views;
	uint64_t m_Revision = 1;
	std::optional<uint32_t> m_Wanted; // To be opened,
	bool m_IsWantedPicked = false;    // or to be picked where it lies.
	bool m_IsDragging = false;        // Something was committed that is not done.

	AssetId m_LastAsset; // What was clicked when it was looked the last time.
	EntityId m_LastObject;
	AssetId m_LastOwn; // The graph that the character plays.

	const Animator* m_InGame = nullptr; // Looked up for each picture, and good until it is drawn.
	Animator m_Own;
	bool m_IsRunning = true, m_IsStale = true;
	float m_ToGo = 0; // Seconds, beside those that go by.
	uint64_t m_Step = 0;
	int m_PlayedAt = -1; // Which picture.
	std::vector<mat4> m_Places;
	std::map<std::string, double> m_FiredAt; // Of triggers, by ImGui::GetTime().

	std::map<AssetId, std::shared_ptr<const Animation>> m_Clips; // Held, so that they are not read anew.
	uint64_t m_ClipsOf = 0;
};

} // namespace Engine::Editor::Ui
