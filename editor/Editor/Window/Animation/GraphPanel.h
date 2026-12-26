#pragma once
// The Animation Graph: the nodes of the graph that is open, or of one of its states, while the character beside them
// plays it. docs/ANIMATION.md tells how it is used. Its parts are in files of their own: GraphPanel.cpp has the menus
// and what is done to nodes, GraphCanvas.cpp what lies on the canvas, GraphNodeLook.cpp a single node, GraphSide.cpp
// the one that is chosen, at the side. What stands around the canvas is GraphFrame's.
#include "Editor/Animation/GraphShape.h"
#include "Editor/Window/Animation/GraphFrame.h"
#include "Editor/Window/Animation/GraphLook.h"
#include "Editor/Window/NodeCanvas.h"
#include "Engine/Animation/GraphNodes.h"

namespace Engine::Editor::Ui
{

class GraphPanel : public GraphFrame, NodeCanvas
{
public:
	explicit GraphPanel(const Parts& parts);

private:
	enum class Menu : uint8_t
	{
		None,
		Add,
		Node,
		Rename,
		Choices,
		Joints,
		Clips,   // For a node that is there,
		NewClip, // and for one that is to be made.
	};
	struct Drawn // A node of this sheet.
	{
		uint32_t Id = 0;
		GraphShape Shape;
		std::vector<GraphSocket> Inputs;
		std::optional<GraphSort> Gives;
	};
	struct Landing // Where what is dragged onto the canvas would go.
	{
		NodeEnd On;                // The node that takes it, or the input it goes into. None: nothing that is there.
		vec2 At{0.0f}, Size{0.0f}; // Of the new node.
	};

	// --- GraphPanel.cpp ---
	void Restart() override;
	void DrawSheet(ImVec2 size) override;
	uint32_t ShownPart() const override { return m_Desk.Sheet(); }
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
	void DrawFoundNodes(bool hasParameters, bool hasClips);
	void DrawParameterChoices(bool hasNew);
	void DrawNodeMenu();
	void DrawRenameField();
	void DrawChoices();
	void Open(Menu menu, ImVec2 at);
	bool FitsPut(GraphNodeKind kind) const; // On the wire that was let go in the open.
	// Where m_PutAt and m_PutFor say.
	void AddNode(GraphNode node, const std::string& label);
	void AddNode(GraphNodeKind kind);
	void AddClip(AssetId clip);
	void AddParameterNode(const std::string& parameter);
	void AddNewParameter(); // For the input the wire hangs on: with its name, its value and its limits.
	void SetClip(uint32_t node, AssetId clip);

	// --- GraphCanvas.cpp ---
	CanvasView& View() override { return m_Desk.NodesView(); }
	const CanvasView& View() const { return m_Desk.NodesView(); }
	void Gather(std::vector<Node>& nodes, std::vector<Wire>& wires) override;
	ImU32 ColorOfEnd(const NodeEnd& end) const override { return ColorOf(SortOfEnd(end)); }
	std::string NameOfEnd(const NodeEnd& end) const override;
	ImU32 ColorOnMap(uint32_t node) const override;
	std::optional<ImVec4> CoveredAtLeft() const override { return PlaceOfParameters(m_Paper.Low, m_Paper.High); }
	void DrawWireOf(const Wire& wire, std::span<const ImVec2> line, bool isBright) override;
	void DrawOnTop() override;
	void DrawSocketHint(const NodeEnd& end) const override;
	void AcceptDrop() override;
	bool Commit(const std::string& label) override { return m_Desk.Commit(label); }
	void CommitFields() override;
	void Place(uint32_t node, vec2 at) override;
	void Raise(uint32_t node) override { m_Desk.Raise(node); }
	bool CanGoBetween(uint32_t node, const Wire& wire) const override;
	void PutBetween(uint32_t node, const Wire& wire) override;
	bool CanJoin(const NodeEnd& output, const NodeEnd& input) const override;
	std::optional<size_t> FindFit(uint32_t node, const NodeEnd& loose) const override;
	void Join(const NodeEnd& output, const NodeEnd& input, const std::optional<Wire>& instead) override;
	void Separate(const Wire& wire) override;
	bool CanDuplicate() const override;
	void Duplicate() override { View().PickAll(m_Desk.Duplicate(View().Picked)); }
	void Remove(bool joinsWires) override;
	void Copy() const override { m_Desk.Copy(View().Picked); }
	void Paste(vec2 at) override;
	void Fold() override;
	void OpenNodesMenu(ImVec2 at) override { Open(Menu::Add, at); }
	void OpenNodeMenu(ImVec2 at) override { Open(Menu::Node, at); }
	void OpenRename() override { Open(Menu::Rename, {}); }
	bool OpenNode(uint32_t node) override;
	bool IsMenuOpening() const override { return m_ToOpen != Menu::None; }

	const Drawn* FindDrawn(uint32_t node) const;
	GraphSort SortOfEnd(const NodeEnd& end) const;
	GraphWire OfGraph(const Wire& wire) const;
	std::optional<size_t> FitOf(const GraphNode& node, GraphSort sort) const; // An input that is free for it.
	vec2 PlaceOfNew(const GraphNode& node) const;                             // As m_PutAt and m_PutFor have it.
	void FindLanding(AssetId clip, const std::string& parameter);

	// --- GraphNodeLook.cpp ---
	struct RowPlace // Of a row, in pixels.
	{
		float Left, Width, Top, Height, FieldTop;
	};
	void DrawNode(size_t index) override;
	void DrawTitle(GraphNode& node, ImVec2 low, ImVec2 high);
	void DrawRow(GraphNode& node, const Drawn& drawn, const GraphRow& row, const RowPlace& place);
	void DrawClipField(const GraphNode& node, const std::string& name, const RowPlace& place);
	void DrawJointField(const GraphNode& node, const std::string& name, const RowPlace& place);
	void DrawTime(const GraphNode& node, const RowPlace& place);
	void DrawState(const GraphNode& node, const RowPlace& place);
	void DrawBlend(GraphNode& node, const RowPlace& place); // Its points, and the mark that says where it is.
	void DrawInput(GraphNode& node, const std::vector<GraphSocket>& inputs, size_t index, const std::string& name,
		const RowPlace& place);
	void DrawPose(GraphNode& node, const std::vector<GraphSocket>& inputs, size_t index, const std::string& name,
		const RowPlace& place);
	void DrawMore(GraphNode& node, const RowPlace& place);
	void DrawChoice(const GraphNode& node, size_t index, const std::string& name, const RowPlace& place);
	void DrawParameter(const GraphNode& node, const std::string& name, const RowPlace& place);
	void DrawCode(GraphNode& node, const std::string& name, const RowPlace& place);
	void DrawResult(const GraphNode& node, const RowPlace& place);
	void DrawSockets(const GraphNode& node, const Drawn& drawn, ImVec2 low, ImVec2 high);
	// What a field has put into a node is committed when all of them are drawn.
	void Note(const GraphNode& node, std::string_view what, const Edit& edit);

	std::string NameOf(const GraphNode& node) const;                             // A clip's is that of its clip.
	std::string NameOfPose(const GraphNode& node, std::string_view input) const; // What comes in there.
	const GraphNode* Into(const GraphNode& node, std::string_view input) const;
	float WeightOf(uint32_t node) const; // In how the character stands now.
	float ShareOf(const GraphNode& node, const std::vector<GraphSocket>& inputs, size_t index) const;
	float Now(const GraphNode& node, std::string_view input) const; // Of a number or a switch.
	vec3 Vec3Now(const GraphNode& node, std::string_view input) const;
	quat QuatNow(const GraphNode& node, std::string_view input) const;
	bool CanAim(const GraphNode& node, std::string_view input) const; // By hand: it is its own, or a parameter's.
	void Aim(GraphNode& node, std::string_view input, float value, bool isDone);

	// --- GraphSide.cpp ---
	void DrawDetails(float width) override;
	std::string LimbOf(const GraphNode& node) const; // Which joints a Two Bone IK moves, in words.

	std::vector<Drawn> m_Drawn; // In the order in which they lie on each other.
	Menu m_ToOpen = Menu::None;
	ImVec2 m_MenuAt{}; // On the screen.
	uint32_t m_MenuNode = 0;
	size_t m_MenuChoice = 0;
	std::string m_Words; // Searched for in the menu that is open.
	std::string m_NewName;

	std::optional<std::string> m_Changed; // By a field of a node: the step's label.
	bool m_IsChangeDone = false;
	std::optional<std::pair<uint32_t, size_t>> m_InputToRemove;
	FormulaField m_Formula;
	struct
	{
		std::optional<size_t> Point; // Of a blend. None: the mark that says where it is.
		bool IsLost = false;         // With Esc.
		vec2 Before{0.0f};
		vec2 Least{0.0f}, Most{1.0f}; // What is seen, as it was when it began: it follows the points.
	} m_Dragged;
	std::optional<Landing> m_Landing;
	uint32_t m_AtSide = 0; // The node whose details are shown.
};

} // namespace Engine::Editor::Ui
