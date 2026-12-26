#pragma once
// A sheet of paper that one looks at through a panel: moved, zoomed, with a grid and a small map; and what the mouse
// and the keys do on it, which is the same whether nodes or states lie there. What those are, and what becomes of them,
// is the business of whoever is made of this one.
#include "Editor/Window/CanvasLook.h"
#include "Editor/Window/Workspace.h"

#include <optional>

namespace Engine::Editor::Ui
{

struct CanvasView // Of one sheet, kept while others are shown.
{
	ImVec2 Corner{}; // Of the paper, in the upper left corner of the canvas.
	float Zoom = 1;
	bool IsFramed = false;
	bool WantsPicked = false; // In the middle, from the next picture on.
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
	enum class Act : uint8_t // What the mouse is in the middle of.
	{
		None,
		Press, // On something: a click, or the beginning of a move.
		Move,
		Grab, // The same without a button held.
		Box,
		Wire, // One end of it, or of an arrow, hangs on the pointer.
		Pan,
		Cut,
		Own, // Something that only this canvas knows: see Pull.
	};

	// `panel`: whose keys these are.
	Canvas(Workspace& workspace, PanelId panel)
		: m_Workspace(workspace),
		  m_Panel(panel)
	{
	}
	virtual ~Canvas() = default;

	// --- what lies there ---

	virtual CanvasView& View() = 0; // Of the sheet that is shown.
	virtual void Measure() = 0;     // Where everything is, after the view or what lies there was changed.
	virtual void Frame(bool isAll) = 0;
	virtual std::optional<vec2> PositionOf(uint32_t id) const = 0; // None: that cannot be moved.
	virtual void Place(uint32_t id, vec2 at) = 0;                  // Ahead of the asset, until it is committed.

	virtual void DrawGround(); // Below everything.
	virtual void DrawThings() = 0;
	virtual void DrawOnTop() {} // Of all of them. Adds to m_OnTop.
	virtual void DrawHint() {}  // Of what the pointer is over.
	virtual std::vector<MapBox> BoxesOnMap() = 0;
	virtual bool NeedsMap() const { return true; } // If it is wanted.
	virtual float NextZoom(float zoom, int by) const { return ZoomStep(zoom, by); }
	virtual float FittingZoom(float most) const { return ZoomThatFits(most); } // No larger than this.
	// Something wide that lies over it at the left: framing brings nothing below it, if there is room beside it.
	virtual std::optional<ImVec4> CoveredAtLeft() const { return {}; }
	virtual float CoveredBelow() const { return 0; } // Pixels at its lower edge that framing keeps clear.

	// --- what the mouse does ---

	virtual void Aim(bool isFree) = 0; // Finds out what the pointer is over. `isFree`: that can be something.
	// The button went down. Says what that begins: Press, Wire, Box or nothing.
	virtual Act Press(ImVec2 at) = 0;
	virtual bool BeginsWire() { return false; } // What was pressed is dragged now.
	virtual void WhileMoved(vec2) {}            // By so much, from where it began.
	virtual void EndMove(std::span<const uint32_t> ids, bool hasMoved, bool isCopied, bool isTakenBack) = 0;
	virtual void DropWire() {}
	virtual void PickInBox(vec2 low, vec2 high) = 0;
	virtual bool CanCut() const { return true; }
	virtual void CutAlong(std::span<const ImVec2>) {}
	virtual void MoveBy(vec2 by); // What m_Starts names, from where it began.
	// What Press began with Act::Own, in every picture until the button is let go, which ends it.
	virtual void Pull(ImVec2, bool /*isOver*/, bool /*isTakenBack*/) {}
	virtual void AcceptDrop() {} // Between BeginDragDropTarget and its end.

	// --- what the keys and the menus do ---

	virtual void PickAll() = 0;
	virtual bool CanDuplicate() const = 0;
	virtual void Duplicate() = 0;                     // What is picked; the copies are picked then.
	virtual bool GrabsCopies() const { return true; } // They hang on the pointer until a click.
	virtual void Remove(bool joinsWires) = 0;
	virtual void Copy() const = 0;
	virtual void Paste(vec2 at) = 0;
	virtual void Fold() {}
	virtual void OpenAddMenu(ImVec2 at) = 0; // m_PutAt says for where.
	virtual void OpenMenuFor(ImVec2 at) = 0; // After a right click: for what is there, or to add something.
	virtual void OpenRename() = 0;
	virtual bool IsMenuOpening() const = 0;
	virtual bool PutToolAway() { return false; } // With Esc. False: there is none in use, and what is picked is let go.
	virtual void UseOwnKeys() {}
	virtual bool IsListInUse() const { return false; } // One beside it that is gone through with the same keys.

	// --- for those who have it ---

	void DrawCanvas(ImVec2 size);
	bool IsBusy() const { return m_Act != Act::None; }
	void Reset();                  // Whatever the mouse was in the middle of is over.
	void BeginGrab(bool isCopied); // What is picked hangs on the pointer until a click.

	void Follow(); // The view, after it was changed.
	struct Part
	{
		vec2 Low{0}, High{0};
	};
	void FrameBox(vec2 low, vec2 high, const std::vector<Part>& parts); // `parts`: what is to be seen in it.
	void ZoomTo(float zoom, ImVec2 still);                              // What lies there on the screen stays there.
	ImVec2 Middle() const { return {(m_Paper.Low.x + m_Paper.High.x) / 2, (m_Paper.Low.y + m_Paper.High.y) / 2}; }
	bool IsUnderMouse() const; // And neither what lies on top of it nor another window.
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
	Act m_Act = Act::None;
	ImVec2 m_From{};                                 // Where that began, on the paper,
	ImVec2 m_FromScreen{};                           // and on the screen.
	bool m_IsMore = false;                           // It began with Shift or Ctrl.
	uint32_t m_Pressed = 0;                          // What it began on.
	vec2 m_PutAt{0.0f};                              // Where something new goes, on the paper.
	std::vector<std::pair<uint32_t, vec2>> m_Starts; // Of what is moved. The one that was taken hold of last.

private:
	void Settle(ImVec2 size); // What was in the middle stays there when the panel becomes another size.
	void PanBy(ImVec2 pixels);
	void PanAtEdge(); // While something is dragged beyond it.
	bool HasRoomForMap() const { return m_Size.x > Pixels(420) && m_Size.y > Pixels(200); }
	void UseMouse(bool isPressed);
	void UseKeys();
	void BeginMove();
	void Drop(bool isTakenBack);

	PanelId m_Panel;
	bool m_WasPicked = false;
	bool m_HasGone = false;  // The paper was moved, so the right button opens no menu.
	bool m_IsCopied = false; // What is moved was only just made.
	int m_Button = 0;
	std::vector<ImVec2> m_Cut;
};

} // namespace Engine::Editor::Ui
