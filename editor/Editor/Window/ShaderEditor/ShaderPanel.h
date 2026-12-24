#pragma once
// The Shader Editor: the nodes of a material on a canvas, what they look like on a body, their parameters as a list,
// and the HLSL that is made of them. docs/SHADERS.md tells how it is used. Its parts are in files of their own:
// ShaderPanel.cpp has the frame and the menus, ShaderCanvas.cpp the canvas with the mouse and the keys,
// ShaderNodeLook.cpp a single node, ShaderSide.cpp what stands beside the canvas.
#include "Editor/ShaderGraph/ShaderMaker.h"
#include "Editor/Window/CanvasLook.h"
#include "Editor/Window/Panel.h"
#include "Editor/Window/ShaderEditor/ShaderDesk.h"
#include "Editor/Window/ShaderEditor/ShaderPictures.h"
#include "Editor/Window/Widgets.h"

namespace Engine::Editor::Ui
{

ImU32 ColorOf(ShaderFamily family); // The title of a node.
ImU32 ColorOf(ShaderSort sort);     // A socket, a wire.
Icon IconOf(ShaderFamily family);

class ShaderPanel : public Panel
{
public:
	explicit ShaderPanel(Workspace& workspace);
	void Draw(Workspace& workspace) override;
	void DrawPictures(nvrhi::ICommandList* commands) { m_Pictures.Draw(m_Workspace, commands); }

private:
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
	void DrawSelectMenu();
	void DrawAddMenu(bool hasSearch);
	void DrawNodeMenu();
	void DrawImageMenu();
	void DrawCodeMenu();
	void DrawPopups();
	void Open(Menu menu, ImVec2 at);
	void AddNode(ShaderNodeKind kind, AssetId image = {});

	// --- ShaderCanvas.cpp ---
	void DrawCanvas(ImVec2 size);
	void Measure();
	void Frame(bool isAll);
	void ZoomTo(float zoom, ImVec2 still); // What lies there on the screen stays there.
	ImVec2 PlaceOf(const NodeEnd& end) const;
	NodeEnd EndAt(ImVec2 point) const; // What the pointer would take hold of.
	std::span<const ImVec2> LineOf(const ShaderWire& wire) const;
	const ShaderWire* WireUnder(ImVec2 low, ImVec2 high) const;
	void UseMouse(bool isPressed);
	void UseKeys();
	void BeginMove();
	void MoveBy(vec2 by);
	void EndMove(bool isTakenBack);
	void DropWire();
	void PanAtEdge();
	void DrawWires();
	void DrawMap();
	void DrawSocketHint();
	void DrawRemarks();

	// --- ShaderNodeLook.cpp ---
	struct RowPlace // Of a row in a node, in pixels.
	{
		float Left, Width, Top, Height, FieldTop;
	};
	void DrawNode(size_t index);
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

	Workspace& m_Workspace;
	ShaderDesk m_Desk;
	ShaderPictures m_Pictures;
	ShaderMaker::Report m_Report;
	uint64_t m_Revision = 0; // Of the desk, when it was drawn last.

	Paper m_Paper;
	ImVec2 m_Size{}; // Of the canvas, in the last picture.
	std::vector<NodeShape> m_Shapes;
	std::array<ImVec4, 2> m_OnTop{}; // Places over the nodes that keep the mouse to themselves.

	Act m_Act = Act::None;
	NodeEnd m_Over;        // Under the pointer.
	ImVec2 m_From{};       // Where it began, on the paper,
	ImVec2 m_FromScreen{}; // and on the screen.
	bool m_IsMore = false; // With Shift or Ctrl.
	bool m_WasPicked = false;
	bool m_HasGone = false;  // The paper was moved, so the right button opens no menu.
	bool m_IsCopied = false; // What is moved was only just made.
	int m_Button = 0;
	std::vector<std::pair<uint32_t, vec2>> m_Starts; // The one that was taken hold of last.
	std::optional<ShaderWire> m_Between;             // It would go in there.
	NodeEnd m_Loose;                                 // Where the wire that is drawn hangs.
	std::optional<ShaderWire> m_Taken;               // It was a wire before.
	std::vector<ImVec2> m_Cut;

	Menu m_ToOpen = Menu::None;
	ImVec2 m_MenuAt{};  // On the screen.
	vec2 m_PutAt{0.0f}; // Where a new node goes, on the paper,
	NodeEnd m_PutFor;   // and what it is for.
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
