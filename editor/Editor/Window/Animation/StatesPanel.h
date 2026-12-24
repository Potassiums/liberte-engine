#pragma once
// The State Machine: the states of one of the machines in the graph that is open, and the arrows that lead from one to
// the other, while the character beside them goes through them. docs/ANIMATION.md tells how it is used. Its parts are
// in files of their own: StatesPanel.cpp has the menus and what is done to states, StatesCanvas.cpp what the mouse
// takes hold of, StatesLook.cpp how it looks, StatesSide.cpp what is chosen, at the side. What stands around the canvas
// is GraphFrame's, where the arrows run is worked out by StateArrows.
#include "Editor/Animation/StateArrows.h"
#include "Editor/Window/Animation/GraphFrame.h"
#include "Editor/Window/Canvas.h"

namespace Engine::Editor::Ui
{

class StatesPanel : public GraphFrame, Canvas
{
public:
	explicit StatesPanel(const Parts& parts);

private:
	enum class Menu : uint8_t
	{
		None,
		Add,
		State,
		Transition,
		Clips,   // For a state that is there,
		NewClip, // and for one that is to be made.
	};
	struct Spot // What the pointer would take hold of.
	{
		enum class Part : uint8_t
		{
			Middle, // Of a box, to move it,
			Edge,   // and where a new arrow comes out of it.
			Line,
			Head,
		};
		uint32_t Id = 0; // Of a box or a transition. The arrow of the Entry has the Id of its box. 0: nothing.
		Part At = Part::Middle;
		bool operator==(const Spot&) const = default;
	};
	struct Playing // What a state has in it.
	{
		size_t Clips = 0;
		const GraphNode* Only = nullptr; // There is nothing but this one clip.
		bool IsNothing = true;
	};
	struct Landing // What comes of the thing that is dragged onto the canvas.
	{
		uint32_t On = 0; // What takes it. 0: a new state, whose outline follows.
		vec2 At{0.0f}, Size{0.0f};
	};

	// --- StatesPanel.cpp ---
	void Restart() override;
	bool HasSheet() const override { return m_Desk.HasGraph() && m_Desk.Machine(); }
	void DrawSheet(ImVec2 size) override { DrawCanvas(size); }
	void DrawNoSheet() override;
	uint32_t ShownPart() const override { return m_Desk.Machine(); }
	std::optional<uint32_t> Above() const override;
	void AddFromHeader(ImVec2 at) override;
	void DrawViewItems() override { DrawCanvasMenu(!View().Picked.empty()); }
	void ArrangeSheet() override;
	float WidthOfTools(bool hasSizes, bool hasStep) const override { return ToolsWidth(hasSizes, hasStep); }
	void DrawTools(float& x, float y, bool hasSizes, bool hasStep) override
	{
		DrawCanvasTools(x, y, hasSizes, hasStep);
	}
	void DrawPopups() override;
	void DrawAddMenu();
	void DrawStateMenu();
	void DrawTransitionMenu();
	void Open(Menu menu, ImVec2 at);

	GraphNode& Machine() { return *m_Desk.Graph.Find(m_Desk.Machine()); }
	const GraphNode& Machine() const { return *m_Desk.Graph.Find(m_Desk.Machine()); }
	std::vector<uint32_t> PickedStates() const;
	Playing PlayingOf(uint32_t state) const;
	uint32_t MakeState(AssetId clip, vec2 middle); // About there. It is picked and seen, but not committed yet.
	void AddState(vec2 middle);                    // With a field for its name.
	void AddStateOf(AssetId clip, vec2 middle);
	void GiveClip(uint32_t state, AssetId clip);
	void PutClip(uint32_t state, AssetId clip); // The same, not committed yet.
	void RenameState(uint32_t state, const std::string& name);
	void AskForParameter(uint32_t transition, const std::string& parameter);
	void TurnRound(uint32_t transition);
	void TurnOff(); // Those that are picked, or on again.

	// --- StatesCanvas.cpp ---
	CanvasView& View() override { return m_Desk.StatesView(); }
	const CanvasView& View() const { return m_Desk.StatesView(); }
	void Measure() override;
	void Frame(bool isAll) override;
	std::optional<vec2> PositionOf(uint32_t id) const override;
	void Place(uint32_t id, vec2 at) override;
	void Aim(bool isFree) override;
	Act Press(ImVec2 at) override;
	bool BeginsWire() override;
	void EndMove(std::span<const uint32_t> ids, bool hasMoved, bool isCopied, bool isTakenBack) override;
	void DropWire() override;
	void PickInBox(vec2 low, vec2 high) override;
	void CutAlong(std::span<const ImVec2> line) override;
	void AcceptDrop() override;
	void PickAll() override;
	bool CanDuplicate() const override { return !PickedStates().empty(); }
	void Duplicate() override;
	void Remove(bool joinsWires) override;
	void Copy() const override { m_Desk.Copy(PickedStates()); }
	void Paste(vec2 at) override;
	void OpenAddMenu(ImVec2 at) override { Open(Menu::Add, at); }
	void OpenMenuFor(ImVec2 at) override;
	void OpenRename() override;
	bool IsMenuOpening() const override { return m_ToOpen != Menu::None || m_Renamed != 0; }
	void UseOwnKeys() override;

	static vec2 SizeOfState(const std::string& name);
	void Join(uint32_t from, uint32_t to, const std::string& label); // `label`: empty for what it joins.
	const StateBox* FindBox(uint32_t id) const;                      // On the paper,
	StateBox Shown(const StateBox& box) const;                       // and on the screen, in whole pixels.
	std::vector<ImVec2> LineOf(const StateArrow& arrow) const;       // One of m_Seen.
	ImVec2 SignOf(const StateArrow& arrow) const;
	float SignRadius() const;                                              // Pixels.
	bool IsDistant() const { return m_Paper.Unit < 0.65f * ThemeScale(); } // Then there is only a name in a box.
	float BesideName() const;                                              // In a state's box, pixels.
	Spot BoxAt(ImVec2 point, float reach) const;
	Spot SpotAt(ImVec2 point) const;
	uint32_t ArrowUnder(ImVec2 point) const; // That something let go there is for.
	vec2 FreePlace(vec2 middle, vec2 size) const;
	std::optional<Landing> LandingOf(AssetId clip, const std::string& parameter, std::string& note) const;

	// --- StatesLook.cpp ---
	void DrawThings() override;
	void DrawOnTop() override;
	void DrawHint() override;
	std::vector<MapBox> BoxesOnMap() override;
	std::optional<ImVec4> CoveredAtLeft() const override { return PlaceOfParameters(m_Paper.Low, m_Paper.High); }
	void DrawArrow(const StateArrow& arrow);
	void DrawLooseArrow();
	void DrawSign(ImVec2 at, float radius, const GraphTransition& transition, bool isPicked, bool isHot) const;
	void DrawSource(const StateBox& box); // Entry and Any state.
	void DrawState(const StateBox& box);
	void DrawEdge(const StateBox& shown) const; // From which an arrow can be drawn.
	void NameBox(const StateBox& shown, const std::string& name) const;
	void DrawBubble(const StateBox& box);
	void DrawNameField();
	void DrawLanding();
	bool IsNameCut(const std::string& name, const StateBox& shown) const;
	const GraphMachinePlay* Live() const { return m_Desk.Live().FindMachine(m_Desk.Machine()); }
	float WeightOfMachine() const;
	float ShareOf(uint32_t state) const;                    // Of the machine. 0 while nothing of that is seen.
	const GraphStay* StayNow() const;                       // In the state it is in. Null: it is not played.
	bool Holds(const GraphTransition& transition) const;    // Its condition, just now.
	ImU32 WrongOf(const GraphTransition& transition) const; // The colour that says that it can't be taken. 0: it can.

	// --- StatesSide.cpp ---
	void DrawDetails(float width) override;
	bool DrawHeadWithPlay(Icon icon, const std::string& name, const char* id, const char* note, float width);
	void DrawStateDetails(uint32_t id, float width);
	void DrawTransitionDetails(uint32_t id, float width);
	void TakeParameterForCondition(uint32_t id, ImVec2 low, ImVec2 high); // Dropped between these corners.
	void DrawAnyDetails(float width);
	void DrawEntryDetails(float width);
	void DrawHelpDetails(float width);
	void DrawLeads(uint32_t from, const char* none, float width); // The transitions, those that are asked first on top.

	Menu m_ToOpen = Menu::None;
	ImVec2 m_MenuAt{}; // On the screen.
	uint32_t m_MenuState = 0;
	std::string m_Words; // Searched for in the menu that is open.

	std::vector<StateBox> m_Boxes;    // The last one lies on top.
	std::vector<StateArrow> m_Arrows; // On the paper,
	std::vector<StateArrow> m_Seen;   // and the same on the screen.
	float m_LaidFor = 0;              // Which size of signs m_Arrows were laid for.
	float m_NameSize = 1;             // Of the states' names, against the usual lettering.
	Spot m_Over, m_Loose;             // The arrow that hangs on the pointer comes from there,
	uint32_t m_Taken = 0;             // and was this one's before.
	float m_Rested = 0;               // Seconds that the pointer has been on m_Over.
	std::optional<Landing> m_Landing;

	uint32_t m_Renamed = 0; // Has a field for its name.
	bool m_StartsName = false;
	int m_NamePictures = 0; // Since it began.
	std::string m_NewName;

	FormulaField m_Condition;
	uint32_t m_AtSide = 0; // Whose details are shown.
};

} // namespace Engine::Editor::Ui
