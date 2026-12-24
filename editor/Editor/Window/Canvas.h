#pragma once
// A sheet of paper that one looks at through a panel: moved, zoomed, with a grid and a small map. Whatever lies on it,
// nodes or states, is the business of those who are made of this one.
#include "Editor/Window/CanvasLook.h"
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

struct CanvasView // Of one sheet, kept while others are shown.
{
	ImVec2 Corner{}; // Of the paper, in the upper left corner of the canvas.
	float Zoom = 1;
	bool IsFramed = false;
	std::vector<uint32_t> Picked;
	uint32_t Active = 0; // The one of them that was clicked last.

	bool IsPicked(uint32_t id) const { return std::ranges::find(Picked, id) != Picked.end(); }
	// 0: none. `isMore`: beside those that are picked, or no longer.
	void Pick(uint32_t id, bool isMore = false);
	void PickAll(std::vector<uint32_t> ids);
	template <class T>
	void Forget(const T& isGone) // What is not there any more.
	{
		std::erase_if(Picked, isGone);
		if (isGone(Active))
			Active = Picked.empty() ? 0 : Picked.back();
	}
};

inline vec2 ToVec(ImVec2 at)
{
	return {at.x, at.y};
}
inline bool IsInside(ImVec2 point, ImVec2 low, ImVec2 high)
{
	return point.x >= low.x && point.x < high.x && point.y >= low.y && point.y < high.y;
}

class Canvas
{
protected:
	explicit Canvas(Workspace& workspace)
		: m_Workspace(workspace)
	{
	}
	virtual ~Canvas() = default;

	virtual CanvasView& View() = 0; // Of the sheet that is shown.
	virtual void Frame(bool isAll) = 0;

	// In the window it fills. What was in the middle stays there when the panel becomes another size.
	void Settle(ImVec2 size);
	void Follow(); // The view, after it was changed.
	void FrameBox(vec2 low, vec2 high);
	void ZoomTo(float zoom, ImVec2 still); // What lies there on the screen stays there.
	void PanBy(ImVec2 pixels);
	void PanAtEdge(); // While something is dragged beyond it.
	ImVec2 Middle() const { return {(m_Paper.Low.x + m_Paper.High.x) / 2, (m_Paper.Low.y + m_Paper.High.y) / 2}; }
	bool IsUnderMouse() const; // And neither what lies on top of it nor another window.
	bool HasRoomForMap() const { return m_Size.x > Pixels(420) && m_Size.y > Pixels(200); }
	// As far into the paper as it takes to see all of something new.
	vec2 KeptInside(vec2 at, vec2 size) const;

	// The part of a panel's header that is the same for all. Moves `x` on.
	static float ToolsWidth(bool hasSizes, bool hasStep);
	void DrawCanvasTools(float& x, float y, bool hasSizes, bool hasStep);
	void DrawCanvasMenu(bool hasPicked); // For the menu View.

	Workspace& m_Workspace;
	Paper m_Paper;
	ImVec2 m_Size{};             // In the last picture.
	std::vector<ImVec4> m_OnTop; // Places over it that keep the mouse to themselves.
};

} // namespace Engine::Editor::Ui
