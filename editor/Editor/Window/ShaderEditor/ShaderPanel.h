#pragma once
// The Shader Editor: the nodes of a material on a canvas, what they look like on a body, their parameters as a list,
// and the HLSL that is made of them. docs/SHADERS.md tells how it is used. Its parts are in files of their own:
// ShaderPanel.cpp has the frame and the menus, ShaderCanvas.cpp the canvas with the mouse and the keys,
// ShaderNodeLook.cpp a single node, ShaderSide.cpp what stands beside the canvas.
#include "Editor/ShaderGraph/ShaderMaker.h"
#include "Editor/Window/NodeCanvas.h"
#include "Editor/Window/Panel.h"
#include "Editor/Window/ShaderEditor/ShaderDesk.h"
#include "Editor/Window/ShaderEditor/ShaderPictures.h"
#include "Editor/Window/Widgets.h"

namespace Engine::Editor::Ui
{

ImU32 ColorOf(ShaderFamily family); // The title of a node.
ImU32 ColorOf(ShaderSort sort);     // A socket, a wire.
Icon IconOf(ShaderFamily family);

class ShaderPanel : public Panel, NodeCanvas
{
public:
	explicit ShaderPanel(Workspace& workspace);
	void Draw(Workspace& workspace) override;
	void DrawPictures(nvrhi::ICommandList* commands) { m_Pictures.Draw(m_Workspace, commands); }

private:
	enum class Menu : uint8_t
	{
		None,
		Add,
		Node,
		Rename,
		Choices,
		Images,
		Code,
	};

	// --- ShaderPanel.cpp ---
	void DrawHeader();
	float DrawTools(float right, float y, float width); // Returns where they begin.
	void DrawSubject(float left, float right, float y);
	void DrawNoNodes(ImVec2 size);
	void DrawViewMenu();
	void DrawAddMenu(bool hasSearch);
	void DrawNodeMenu();
	void DrawImageMenu();
	void DrawCodeMenu();
	void DrawPopups();
	void Open(Menu menu, ImVec2 at);
	void AddNode(ShaderNodeKind kind, AssetId image = {});

	// --- ShaderCanvas.cpp ---
	CanvasView& View() override { return m_Desk.Now(); }
	void Gather(std::vector<Node>& nodes, std::vector<Wire>& wires) override;
	ImU32 ColorOfEnd(const NodeEnd& end) const override { return ColorOf(m_Desk.SocketOf(end).Sort); }
	std::string NameOfEnd(const NodeEnd& end) const override;
	ImU32 ColorOnMap(uint32_t node) const override;
	void DrawWireOf(const Wire& wire, std::span<const ImVec2> line, bool isBright) override;
	void DrawOnTop() override;
	void DrawSocketHint(const NodeEnd& end) const override;
	void AcceptDrop() override;
	bool Commit(const std::string& label) override { return m_Desk.Commit(label); }
	void CommitFields() override;
	void Place(uint32_t node, vec2 at) override;
	void Raise(uint32_t node) override { m_Desk.Raise(node); }
	bool CanGoBetween(uint32_t node) const override;
	void PutBetween(uint32_t node, const Wire& wire) override { m_Desk.PutBetween(node, OfGraph(wire)); }
	std::optional<size_t> FindFit(uint32_t node, const NodeEnd& loose) const override;
	void Join(const NodeEnd& output, const NodeEnd& input, const std::optional<Wire>& instead) override;
	void Separate(const Wire& wire) override;
	bool CanDuplicate() const override { return m_Desk.CanPickedBeCopied(); }
	void Duplicate() override { m_Desk.DuplicatePicked(); }
	void Remove(bool joinsWires) override { m_Desk.RemovePicked(joinsWires); }
	void Copy() const override { m_Desk.CopyPicked(); }
	void Paste(vec2 at) override { m_Desk.Paste(at); }
	void Fold() override { m_Desk.Turn("Fold", &ShaderNode::IsFolded); }
	void OpenAddMenu(ImVec2 at) override { Open(Menu::Add, at); }
	void OpenNodeMenu(ImVec2 at) override { Open(Menu::Node, at); }
	void OpenRename() override { Open(Menu::Rename, {}); }
	bool IsMenuOpening() const override { return m_ToOpen != Menu::None; }
	void UseOwnKeys() override;
	ShaderWire OfGraph(const Wire& wire) const;

	// --- ShaderNodeLook.cpp ---
	struct RowPlace // Of a row in a node, in pixels.
	{
		float Left, Width, Top, Height, FieldTop;
	};
	void DrawNode(size_t index) override;
	float DrawTitle(ShaderNode& node, ImVec2 low, ImVec2 high, bool isWrong); // Returns where its name ends.
	void DrawRow(ShaderNode& node, const NodeRow& row, const RowPlace& place);
	void DrawInput(ShaderNode& node, const NodeRow& row, const RowPlace& place);
	void DrawChoice(const ShaderNode& node, size_t choice, const RowPlace& place);
	void DrawSwitch(ShaderNode& node, size_t which, const RowPlace& place);
	void DrawRamp(ShaderNode& node, ImVec2 at, float width);
	void DrawCode(const ShaderNode& node, const RowPlace& place);
	void DrawPicture(uint32_t node, ImVec2 low, ImVec2 high);
	void DrawImageButton(ShaderNode& node, float width);
	void DrawSockets(const ShaderNode& node, const NodeShape& shape, ImVec2 low, ImVec2 high);
	// What a field has put into a node is committed when all of them are drawn.
	void Note(const ShaderNode& node, std::string_view what, const Edit& edit);

	// --- ShaderSide.cpp ---
	void DrawSide(ImVec2 size);
	float DrawPreview(ImVec2 low, ImVec2 size); // Returns where it ends.
	void DrawParameters();
	void DrawParameter(ShaderNode& node, float width);
	void DrawShaderCode(ImVec2 size);

	ShaderDesk m_Desk;
	ShaderPictures m_Pictures;
	ShaderMaker::Report m_Report;
	uint64_t m_Revision = 0; // Of the desk, when it was drawn last.

	std::vector<NodeShape> m_Shapes; // In the order of the nodes.

	Menu m_ToOpen = Menu::None;
	ImVec2 m_MenuAt{}; // On the screen.
	uint32_t m_MenuNode = 0;
	size_t m_MenuChoice = 0;
	std::string m_Words; // Searched for in the menu that is open.
	std::string m_NewName;
	std::string m_NewCode;
	bool m_IsCodeOpen = false;

	std::optional<std::string> m_Changed; // By a field of a node: the step's label.
	bool m_IsChangeDone = false;
	std::unordered_map<uint32_t, size_t> m_StopOf; // The one that is chosen in a colour ramp.
	std::string m_Filter;                          // Of the parameters.
	ShaderPictures::Look m_Look;
	double m_MakingSince = 0;
	WrittenShader m_Written; // For the code beside the nodes.
	AssetId m_WrittenFor;
	uint32_t m_WrittenVersion = 0;
	std::vector<std::string_view> m_Lines;
};

} // namespace Engine::Editor::Ui
