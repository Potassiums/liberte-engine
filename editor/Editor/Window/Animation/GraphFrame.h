#pragma once
// What stands around the canvas in the Animation Graph and in the State Machine: the header with the character, the
// graph and how it is played; on the canvas the way from the graph down to what is shown, and the parameters; and the
// character at the side, with room for what can be set of the part that is chosen.
#include "Editor/Window/Animation/AnimationWidgets.h"
#include "Editor/Window/Animation/GraphDesk.h"
#include "Editor/Window/Animation/ParameterBox.h"
#include "Editor/Window/Panel.h"

namespace Engine::Editor::Ui
{

class GraphFrame : public Panel
{
public:
	struct Parts // What the panels of the page have in common.
	{
		Workspace& Shared;
		AnimationDesk& Characters;
		GraphDesk& Desk;
		CharacterPictures& Pictures;
	};

	void Draw(Workspace& workspace) override;

protected:
	// `side`: which of the settings says whether there is one.
	GraphFrame(const Parts& parts, PanelId panel, bool GraphSettings::* side, const char* dropNote);

	virtual void Restart() = 0; // The graph became another one: whatever the mouse was in the middle of is over.
	virtual bool HasSheet() const { return m_Desk.HasGraph(); }
	virtual void DrawSheet(ImVec2 size) = 0;
	virtual void DrawNoSheet() {}                 // In place of it, though there is a graph.
	virtual void DrawDetails(float width) = 0;    // Below the character, in a window that can be scrolled.
	virtual uint32_t ShownPart() const = 0;       // Whose way is shown on the canvas. 0: the graph.
	virtual std::optional<uint32_t> Above() const // Where Backspace goes. None: nowhere.
	{
		return {};
	}

	virtual void AddFromHeader(ImVec2 at) = 0; // Opens the menu under its button.
	virtual void DrawViewItems() = 0;          // Of the menu View.
	virtual void ArrangeSheet() = 0;
	virtual float WidthOfTools(bool hasSizes, bool hasStep) const = 0;
	virtual void DrawTools(float& x, float y, bool hasSizes, bool hasStep) = 0;
	virtual void DrawPopups() = 0;

	// --- for what stands at the side ---
	static void DrawDetailsHead(Icon icon, std::string_view name, std::string_view remark, float width);
	static void DrawWords(std::string_view text, ImU32 color, float width);
	static void DrawHelp(std::initializer_list<std::pair<const char*, const char*>> lines, float width);

	// On the canvas, between these corners. Adds the places that keep the mouse to themselves.
	void DrawOnSheet(ImVec2 low, ImVec2 high, std::vector<ImVec4>& onTop);
	std::optional<ImVec4> PlaceOfParameters(ImVec2 low, ImVec2 high) const; // None: there is no room for them.

	Workspace& m_Shared;
	AnimationDesk& m_Characters;
	GraphDesk& m_Desk;
	ParameterBox m_Parameters;

private:
	void UseKeys();
	void DrawHeader();
	void DrawGraphMenu(ImVec2 at, float width);
	void DrawPlayback(float x, float y, bool hasOuter, bool hasSpeed);
	void DrawNoGraph(ImVec2 size);
	void DrawSide(ImVec2 size);
	ImVec4 DrawPath(ImVec2 at, float most);
	void DrawMachineMenu(ImVec2 at);                            // To go to another machine of the graph.
	std::optional<ImVec4> DrawProblem(ImVec2 low, ImVec2 high); // In the lower left corner.

	PanelId m_Panel;
	bool GraphSettings::* m_Side;
	CharacterView m_View;
	uint64_t m_Revision = 0; // Of the desk, when it was drawn last.
	std::string m_CharacterWords, m_GraphWords;
};

} // namespace Engine::Editor::Ui
