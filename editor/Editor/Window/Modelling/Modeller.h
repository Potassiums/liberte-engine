#pragma once
// The Modelling Mode's tool that is in use, if one is: how it begins and ends, how its own steps and those of the scene
// are undone in one order, and what of it is asked for by the viewport, the keys, the panel and the status bar.
#include "Editor/Window/Modelling/ModelTool.h"

namespace Engine::Editor::Ui
{

class Modeller
{
public:
	explicit Modeller(Workspace& workspace);

	ToolId InUse() const { return m_Tool ? m_Which : ToolId::None; }
	const ToolText& Text() const { return TextOf(InUse()); }
	const char* Help() const { return m_Tool ? m_Tool->Help() : ""; }
	bool IsReady() const { return m_Tool && m_Tool->IsReady(); } // There is something to accept.
	// It has something, or works on something in the scene.
	bool HoldsSomething() const { return IsReady() || m_WorksOnThing; }

	// Why not now (Revolve Spline needs a line that is selected); empty: it can.
	std::string WhyNot(ToolId tool) const;
	void Begin(ToolId tool); // Accepts first what is ready. None: only that, and no tool is in use then.
	void Accept();
	void Cancel(bool canComeBack = true); // With Ctrl+Z, until something else is done.

	bool CanUndo() const;
	bool CanRedo() const { return m_Tool && m_Tool->CanRedo(); }
	bool Undo(); // False: it is the scene's turn.
	bool Redo();

	// --- for the viewport ---
	struct Look
	{
		ViewPicture Seen;
		ImVec2 Low, High;
		const RenderScene* Scene = nullptr; // See ModelWork.
		bool IsOver = false;
		bool IsFree = false;
	};
	void Use(const Look& look);
	// `corner`: of what stands at the picture's lower right.
	void DrawOver(const Look& look, ImVec2 corner);
	ToolHandle* Handle();
	const ToolPreview* Preview() const; // Null: the scene is seen as it is.

	// --- for the rest of the window ---
	void Update();  // In every picture.
	bool UseKeys(); // Before the window's own. True: there is nothing left for those.
	void DrawSettings(SettingRows& rows);

private:
	struct Basis // What a tool was begun with. When it changes, the tool has nothing to work on any more.
	{
		EntityId Id;
		Shared<EditMesh> Mesh;
		std::vector<Spline> Lines;
		std::vector<AssetId> Materials; // Only for the CubeGrid, which writes them too.
		mat4 Place{1.0f};
		bool operator==(const Basis&) const = default;
	};
	struct Order // Of the steps of the tool: how many steps the scene had when each was made.
	{
		size_t Done = 0;
		std::vector<size_t> At;
	};
	struct Gone // A tool that can come back: a cancelled one, or one whose basis was changed.
	{
		std::unique_ptr<ModelTool> Tool;
		ToolId Which = ToolId::None;
		bool WorksOnThing = false;
		std::vector<Basis> Bases;
		Order Steps;
		size_t Below = 0;
		uint64_t State = 0; // Of the scene. In another one a cancelled one cannot.
	};

	ModelWork Work();
	Basis BasisOf(ToolId tool, EntityId id) const;
	bool AreAsBefore(ToolId tool, const std::vector<Basis>& bases) const;
	bool Commit(const ToolOutcome& outcome); // False: a command failed, and nothing has changed.
	Gone TakeAway();
	void BringBack(Gone gone);
	void Leave();
	void NoteSteps();
	void Watch(); // Puts the tool aside when what it works on has changed, until that is again as it was.
	void PutAside();
	void Unselect();
	bool IsScenesTurn() const; // To undo something: it has gone on since the tool's newest step.
	bool CanComeBack() const;
	void DrawButtons(const Look& look, ImVec2 corner);

	Workspace& m_Workspace;
	NewShape m_Made;
	ToolMemory m_Memory;
	std::unique_ptr<ModelTool> m_Tool;
	ToolId m_Which = ToolId::None;
	Look m_Look;
	bool m_HasButton = false;    // The left one is held, and is the tool's.
	bool m_WorksOnThing = false; // In the scene.
	std::vector<Basis> m_Bases;
	uint64_t m_SeenState = 0;         // Of the scene, when they were last compared.
	uint64_t m_FirstState = 0;        // Of the scene, by which one is told from another.
	std::vector<EntityId> m_Selected; // Before something new was begun.

	Order m_Order;
	size_t m_Level = 0; // How many steps the scene had done when it was last looked at,
	size_t m_Below = 0; // and how many of them were undone since the tool's newest one.
	Gone m_Gone;
	std::vector<Gone> m_Aside;
};

} // namespace Engine::Editor::Ui
