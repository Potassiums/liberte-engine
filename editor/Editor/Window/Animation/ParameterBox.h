#pragma once
// The parameters of the graph that is open, in a box that lies on the canvas: what they are now, to try the graph out
// with, and what can be changed of them.
#include "Editor/Window/Animation/GraphDesk.h"
#include "Editor/Window/Widgets.h"

namespace Engine::Editor::Ui
{

// Dragged out of the box: its name, without an end.
inline constexpr const char* s_ParameterPayload = "parameter";
// The one that is dragged just now. `isDropped`: only where it was let go. Between BeginDragDropTarget and its end.
std::optional<std::string> AcceptParameter();

ImU32 ColorOf(ParameterKind kind);
Icon IconOf(ParameterKind kind);
// Its value as it is now, to be changed. That is no step of the history.
void DrawValueNow(GraphDesk& desk, const GraphParameter& parameter, const std::string& id, float width);

class ParameterBox
{
public:
	ParameterBox(Workspace& workspace, GraphDesk& desk, const char* dropNote)
		: m_Workspace(workspace),
		  m_Desk(desk),
		  m_DropNote(dropNote)
	{
	}

	// `most`: how high it may be.
	float Height(float most, bool isOpen) const;
	void Draw(ImVec2 at, float width, float most, bool& isOpen);
	void Rename(const std::string& parameter); // With a field in its row.

private:
	void DrawNewMenu(ImVec2 at, bool& isOpen);
	void DrawRow(const GraphParameter& parameter, float width);
	void DrawName(const GraphParameter& parameter, ImVec2 at, float width);
	void DrawMenu(const GraphParameter& parameter);
	void DrawLimits(const GraphParameter& parameter);

	Workspace& m_Workspace;
	GraphDesk& m_Desk;
	const char* m_DropNote;
	std::string m_Renamed; // Whose row has a field for its name. Empty: none.
	std::string m_NewName;
	bool m_IsTyping = false; // The field has the keys already.
	bool m_WantsLimits = false;
};

} // namespace Engine::Editor::Ui
