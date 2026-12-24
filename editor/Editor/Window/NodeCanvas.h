#pragma once
// A canvas with nodes on it that are joined by wires: what the mouse and the keys do with them, whatever the nodes are
// for. The Shader Editor and the Animation Graph are made of it; each says what lies there and what is to become of it.
#include "Editor/Window/Canvas.h"

#include <optional>

namespace Engine::Editor::Ui
{

struct NodeEnd // Where a wire ends, or the body of a node.
{
	uint32_t Node = 0;            // 0: nowhere.
	std::optional<size_t> Socket; // None: the node itself.
	bool IsOutput = false;
	bool operator==(const NodeEnd&) const = default;
	explicit operator bool() const { return Node != 0; }
};

class NodeCanvas : protected Canvas
{
protected:
	static constexpr float s_TitleHeight = 26; // Points.

	struct Socket
	{
		size_t Index = 0;
		bool IsOutput = false;
		float Y = 0; // From the node's top.
	};
	struct Node
	{
		uint32_t Id = 0;
		vec2 Position{0.0f}, Size{0.0f};
		std::vector<Socket> Sockets; // Those one can take hold of: none of a folded node.
	};
	struct Wire
	{
		NodeEnd From, To;
		bool operator==(const Wire&) const = default;
	};
	enum class Act : uint8_t // What the mouse is in the middle of.
	{
		None,
		Press, // On a node: a click, or the beginning of a move.
		Move,
		Grab, // The same without a button held.
		Box,
		Wire,
		Pan,
		Cut,
	};

	// `panel`: whose keys these are.
	NodeCanvas(Workspace& workspace, PanelId panel)
		: Canvas(workspace),
		  m_Panel(panel)
	{
	}

	// --- what is there ---

	virtual void Gather(std::vector<Node>& nodes, std::vector<Wire>& wires) = 0; // The last node lies on top.
	virtual ImU32 ColorOfEnd(const NodeEnd& end) const = 0;
	virtual std::string NameOfEnd(const NodeEnd& end) const = 0; // "Mix: Factor", for the history.
	virtual ImU32 ColorOnMap(uint32_t node) const = 0;
	virtual void DrawNode(size_t index) = 0;
	virtual void DrawWireOf(const Wire& wire, std::span<const ImVec2> line, bool isBright);
	virtual void DrawOnTop() {} // Of nodes and wires. Adds to m_OnTop.
	virtual void DrawSocketHint(const NodeEnd& end) const = 0;
	virtual void AcceptDrop() {} // Between BeginDragDropTarget and its end.

	// --- what becomes of it: ahead of the asset, until Commit ---

	virtual bool Commit(const std::string& label) = 0;
	virtual void CommitFields() = 0; // What was typed or dragged in a node of this picture.
	virtual void Place(uint32_t node, vec2 at) = 0;
	virtual void Raise(uint32_t node) = 0;
	virtual bool CanGoBetween(uint32_t node) const = 0; // Into a wire.
	virtual void PutBetween(uint32_t node, const Wire& wire) = 0;
	// Which socket of a node takes a wire that hangs there: the first that is free and fits.
	virtual std::optional<size_t> FindFit(uint32_t node, const NodeEnd& loose) const = 0;
	virtual void Join(const NodeEnd& output, const NodeEnd& input, const std::optional<Wire>& instead) = 0;
	virtual void Separate(const Wire& wire) = 0;

	virtual bool CanDuplicate() const = 0;
	virtual void Duplicate() = 0; // What is picked; the copies are picked then.
	virtual void Remove(bool joinsWires) = 0;
	virtual void Copy() const = 0;
	virtual void Paste(vec2 at) = 0;
	virtual void Fold() = 0;

	// --- what it asks for ---

	virtual void OpenAddMenu(ImVec2 at) = 0; // m_PutAt and m_PutFor say for where and for what.
	virtual void OpenNodeMenu(ImVec2 at) = 0;
	virtual void OpenRename() = 0;
	virtual bool OpenNode(uint32_t) { return false; } // By a double click.
	virtual bool IsMenuOpening() const = 0;
	virtual void UseOwnKeys() {}

	// --- for those who have it ---

	void DrawCanvas(ImVec2 size, const std::string& key); // `key`: of the sheet, since numbers of nodes return.
	void Measure();
	void Frame(bool isAll) override;
	void Reset(); // The nodes became others: whatever the mouse was in the middle of is over.
	bool IsBusy() const { return m_Act != Act::None; }
	void BeginGrab(bool isCopied); // They hang on the pointer until a click.
	void PickAll();
	void PickOthers();
	void PickAlong(bool isForward); // All that the wires lead to, or come from.
	void DrawSelectMenu();
	ImVec2 PlaceOf(const NodeEnd& end) const;
	NodeEnd EndAt(ImVec2 point) const;      // What the pointer would take hold of.
	std::optional<NodeEnd> AimedAt() const; // Of a wire that is drawn: where it would go.

	std::vector<Node> m_Nodes;
	std::vector<Wire> m_Wires;
	Act m_Act = Act::None;
	NodeEnd m_Over;     // Under the pointer.
	NodeEnd m_Loose;    // Where the wire that is drawn hangs.
	vec2 m_PutAt{0.0f}; // Where a new node goes, on the paper,
	NodeEnd m_PutFor;   // and what it is for.

private:
	const Node* Find(uint32_t id) const;
	std::span<const ImVec2> LineOf(const Wire& wire) const;
	const Wire* WireInto(const NodeEnd& input) const;
	const Wire* WireUnder(ImVec2 low, ImVec2 high) const;
	void UseMouse(bool isPressed);
	void Press(ImVec2 at);
	void UseKeys();
	void BeginMove();
	void MoveBy(vec2 by);
	void EndMove(bool isTakenBack);
	void PickInBox(ImVec2 at);
	void DropWire();
	void Cut();
	void DrawWires();
	void DrawMap();

	PanelId m_Panel;
	ImVec2 m_From{};       // Where it began, on the paper,
	ImVec2 m_FromScreen{}; // and on the screen.
	bool m_IsMore = false; // With Shift or Ctrl.
	bool m_WasPicked = false;
	bool m_HasGone = false;  // The paper was moved, so the right button opens no menu.
	bool m_IsCopied = false; // What is moved was only just made.
	int m_Button = 0;
	std::vector<std::pair<uint32_t, vec2>> m_Starts; // The one that was taken hold of last.
	std::optional<Wire> m_Between;                   // It would go in there.
	std::optional<Wire> m_Taken;                     // The loose one was this before.
	std::vector<ImVec2> m_Cut;
};

} // namespace Engine::Editor::Ui
