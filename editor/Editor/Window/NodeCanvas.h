#pragma once
// A canvas with nodes on it that are joined by wires: how they are taken hold of, joined and cut, whatever the nodes
// are for. The Shader Editor and the Animation Graph are made of it; each says what lies there and what is to become of
// it.
#include "Editor/Window/Canvas.h"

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
	NodeCanvas(Workspace& workspace, PanelId panel)
		: Canvas(workspace, panel)
	{
	}

	// --- what is there ---

	virtual void Gather(std::vector<Node>& nodes, std::vector<Wire>& wires) = 0; // The last node lies on top.
	virtual ImU32 ColorOfEnd(const NodeEnd& end) const = 0;
	virtual std::string NameOfEnd(const NodeEnd& end) const = 0; // "Mix: Factor", for the history.
	virtual ImU32 ColorOnMap(uint32_t node) const = 0;
	virtual void DrawNode(size_t index) = 0;
	virtual void DrawWireOf(const Wire& wire, std::span<const ImVec2> line, bool isBright);
	virtual void DrawSocketHint(const NodeEnd& end) const = 0;

	// --- what becomes of it: ahead of the asset, until Commit ---

	virtual bool Commit(const std::string& label) = 0;
	virtual void CommitFields() = 0; // What was typed or dragged in a node of this picture.
	virtual void Raise(uint32_t node) = 0;
	virtual bool CanGoBetween(uint32_t node, const Wire& wire) const = 0; // Into it.
	virtual void PutBetween(uint32_t node, const Wire& wire) = 0;
	virtual bool CanJoin(const NodeEnd&, const NodeEnd&) const { return true; } // An output and an input.
	// Which socket of a node takes a wire that hangs there: the first that is free and fits.
	virtual std::optional<size_t> FindFit(uint32_t node, const NodeEnd& loose) const = 0;
	virtual void Join(const NodeEnd& output, const NodeEnd& input, const std::optional<Wire>& instead) = 0;
	virtual void Separate(const Wire& wire) = 0;

	// --- what it asks for ---

	virtual void OpenNodesMenu(ImVec2 at) = 0; // To add one: m_PutAt and m_PutFor say for where and for what.
	virtual void OpenNodeMenu(ImVec2 at) = 0;
	virtual bool OpenNode(uint32_t) { return false; } // By a double click.

	// --- for those who have it ---

	void DrawNodes(ImVec2 size, const std::string& key); // `key`: of the sheet, since numbers of nodes return.
	void Frame(bool isAll) override;
	void PickAll() override;
	void PickOthers();
	void PickAlong(bool isForward); // All that the wires lead to, or come from.
	void DrawSelectMenu();
	// Between the two that a wire joined: what comes after it goes on to the right, as far as it has to.
	void MakeRoom(uint32_t node, const Wire& wire);
	ImVec2 PlaceOf(const NodeEnd& end) const;
	NodeEnd EndAt(ImVec2 point) const;      // What the pointer would take hold of.
	std::optional<NodeEnd> AimedAt() const; // Of a wire that is drawn: where it would go.

	std::vector<Node> m_Nodes;
	std::vector<Wire> m_Wires;
	NodeEnd m_Over;   // Under the pointer.
	NodeEnd m_Loose;  // Where the wire that is drawn hangs.
	NodeEnd m_PutFor; // What a new node is for.

private:
	void Measure() override;
	std::optional<vec2> PositionOf(uint32_t id) const override;
	void DrawThings() override;
	void DrawHint() override;
	std::vector<MapBox> BoxesOnMap() override;
	void Aim(bool isFree) override;
	Act Press(ImVec2 at) override;
	void WhileMoved(vec2 by) override;
	void EndMove(std::span<const uint32_t> ids, bool hasMoved, bool isCopied, bool isTakenBack) override;
	void DropWire() override;
	void PickInBox(vec2 low, vec2 high) override;
	void CutAlong(std::span<const ImVec2> line) override;
	void OpenMenuFor(ImVec2 at) override;
	void OpenAddMenu(ImVec2 at) final
	{
		m_PutFor = {};
		OpenNodesMenu(at);
	}

	const Node* Find(uint32_t id) const;
	std::span<const ImVec2> LineOf(const Wire& wire) const;
	const Wire* WireInto(const NodeEnd& input) const;
	const Wire* WireFor(uint32_t node, ImVec2 low, ImVec2 high) const; // Under it, to go into.
	void DrawWires();

	std::string m_Key;
	std::optional<Wire> m_Between; // What is moved would go in there.
	std::optional<Wire> m_Taken;   // The loose one was this before.
};

} // namespace Engine::Editor::Ui
