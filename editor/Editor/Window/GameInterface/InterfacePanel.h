#pragma once
// The Interface page: every Canvas of the scene on one large paper, as the game shows them, to be drawn, moved, sized
// and held to their edges with the mouse. docs/INTERFACE.md tells how it is used. At its left is an outliner of its own
// with everything that is seen on the screen, and the tools float over the paper. What is selected here is what is
// selected everywhere, and the numbers and the looks of it are in the Details: InterfaceDetails draws them there.
//
// Its parts are in files of their own: InterfacePanel.cpp has how it is laid out, the menus and what is done;
// InterfaceCanvas.cpp what the mouse takes hold of; InterfaceSheets.cpp the Canvases themselves and their folders;
// InterfaceLinks.cpp the arrows from one Canvas to another; InterfaceLook.cpp what lies over the picture;
// InterfaceBar.cpp the tools. How the Canvases are drawn is the business of InterfacePictures.
#include "Editor/GameInterface/BoxTools.h"
#include "Editor/GameInterface/CanvasLinks.h"
#include "Editor/GameInterface/CanvasPaper.h"
#include "Editor/Window/Canvas.h"
#include "Editor/Window/GameInterface/InterfacePictures.h"
#include "Editor/Window/OutlinerPanel.h"
#include "Editor/Window/Panel.h"
#include "Editor/Window/Widgets.h"

#include <array>
#include <functional>
#include <span>
#include <unordered_set>

namespace Engine::Editor::Ui
{

class InterfacePanel : public Panel, Canvas
{
public:
	explicit InterfacePanel(Workspace& workspace);

	void Update(Workspace& workspace) override { m_Outline.Update(workspace); }
	void Draw(Workspace& workspace) override;
	void DrawPictures(nvrhi::ICommandList* commands) { m_Pictures.Draw(m_Workspace.Edited, commands); }
	static void TakeApart(Workspace& workspace, EntityId folder); // What was in it stays, and is selected.

private:
	enum class Tool : uint8_t
	{
		Select,
		Canvas,
		Link,
		Panel,
		Picture,
		Text,
		Button,
		Bar,
		Row,
		Column,
		Box,
		Count
	};
	struct ToolText
	{
		const char* Name; // As Interface.Create knows it, if that makes one.
		Icon Look;
		ImGuiKey Key;
		const char* Note;
	};
	static const ToolText& TextOfTool(Tool tool);
	struct ToolSet // Those that share a button. It shows the one that was used last.
	{
		std::array<Tool, 5> Tools{};
		int Count = 0;
	};
	static std::span<const ToolSet> ToolSets();
	struct BarParts // How wide they are, in pixels. 0: there is no room for them.
	{
		float Tools = 0;
		float Magnet = 0;
		bool IsShort = false; // One button for all tools, with the magnet in its menu.
		bool IsThere = false;
	};
	enum class Menu : uint8_t
	{
		None,
		Add,
		Boxes,
		Canvas,
		NewCanvas,
		Folder,
		Rename, // Where there is no outliner to do it in.
		Link,   // For the arrow that is picked.
		LinkTo, // The Canvases that a link can lead to.
	};
	enum class Pulling : uint8_t // While the mouse is in the middle of something of this page's own.
	{
		Nothing,
		New,   // Something is drawn.
		Size,  // A handle,
		Turn,  // or the place beside a corner.
		Link,  // The end of a new arrow.
		Arrow, // A click on one.
	};
	struct LinkRef
	{
		EntityId From;    // The Canvas,
		size_t Index = 0; // and which of its Links.
		// What it was when it was picked. Others move up when one is gone, and it would be another one's place then.
		EntityId To;
		size_t Count = 0;
		bool operator==(const LinkRef&) const = default;
	};
	struct PlacedArrow // From what is clicked, or from its Canvas, to the one that this opens. In pixels.
	{
		LinkRef Of;
		EntityId To, By; // By is null if nobody has said it, or if it is gone.
		std::vector<ImVec2> Line;
		ImVec2 Out{};    // From the edge that it comes to.
		ImVec2 Middle{}; // Between the two Canvases.
		std::string Words;
		bool HasWords = false; // There is room for them, and not only for an icon,
		ImVec2 Low{}, High{};  // in here. Nothing: not even for that.
	};
	struct PlacedSheet // Where a Canvas lies on the paper.
	{
		EntityId Id;
		vec2 Corner{0.0f};
		vec2 Room{0.0f};
	};
	struct PlacedFolder // The frame around what it holds, in pixels. The label with its name is above that.
	{
		EntityId Id;
		ImVec2 Low{}, High{};
		float Label = 0; // How wide it is.
		int Canvases = 0;
	};
	struct Hold // What the pointer is over, of the frame around what is selected.
	{
		ivec2 Side{0};
		bool Turns = false;
		explicit operator bool() const { return Turns || Side != ivec2(0); }
	};
	struct Start // Of one that is moved or pulled.
	{
		EntityId Id;
		Engine::Box Before;
		PulledBox Pulled;
		bool IsInStack = false;
	};
	struct Around // What is selected, in units of the Canvas.
	{
		size_t Sheet = 0;
		FlatPlace Place; // From its own units. Of several it is upright.
		vec2 Size{0.0f};
	};
	struct Target // Where something that is let go would belong.
	{
		EntityId Parent;
		std::optional<StackSlot> Slot;
		size_t Sheet = 0;
		bool IsOther = false; // Than what it lies in now.
	};

	// --- InterfacePanel.cpp ---
	void DrawPaper(ImVec2 size);
	void DrawPopups();
	void DrawAddMenu();
	void DrawBoxesMenu();
	void DrawNewCanvases(); // The sizes to choose from.
	void DropOnNothing();   // There is no Canvas yet, or none that is not hidden.
	void DrawTextField();
	void DrawRename();
	void Open(Menu menu, ImVec2 at);
	bool OpenMenuInOutline(ImVec2 at); // For what is selected there. False: that is nothing that lies on the paper.

	const World& Scene() const { return m_Workspace.Edited.Shown(); }
	bool CanEdit() const { return m_Workspace.IsEditing(); }
	void Refresh(); // Where everything lies, if something may have changed.
	std::optional<Json> Do(const char* command, Json arguments, bool isDrag = false);
	// Null: it could not be made, and that was said. What is done to it until EndDrag is the same step.
	EntityId Make(
		Tool tool, size_t sheet, EntityId parent, int index, vec2 low, std::optional<vec2> size, AssetId texture = {});
	// Of its usual size. Null: it goes into what lies there.
	void MakeAt(Tool tool, vec2 paper, AssetId texture = {}, const Target* into = nullptr);
	void Send(const std::vector<std::pair<EntityId, BoxSpot>>& spots); // Where they are to be, as the paper shows them.
	void Order(int by, bool isAll = false, bool isHeld = false);       // Before or behind its neighbours.
	void StepInStack(vec2 way);                                        // With the arrow keys.
	void Wrap(const char* kind);
	void EditText(EntityId label);
	void AnchorByPlace(EntityId box); // To what is near.
	void DuplicateAside();
	void Cut();
	void PasteAt(vec2 paper); // Where somebody clicked.
	void PasteInto(const Target& target, std::optional<vec2> middle = {});
	Target TargetForPaste() const;
	void PutAside(std::span<const EntityId> ids); // So far that they do not cover what they are copies of.

	void FollowSelection();                  // What is selected everywhere is picked here.
	void Choose(std::vector<EntityId> ids);  // And the other way round.
	std::vector<EntityId> PickedIds() const; // The one that was clicked last at the end.
	std::vector<EntityId> PickedBoxes() const;
	std::vector<Entity> PickedEntities() const; // Boxes only.
	uint32_t NumberOf(EntityId id);
	EntityId IdOf(uint32_t number) const { return number ? m_Ids[number - 1] : EntityId(); }
	Entity EntityOf(uint32_t number) const { return Scene().Find(IdOf(number)); }

	// --- InterfaceCanvas.cpp ---
	CanvasView& View() override { return m_View; }
	void Measure() override;
	void Frame(bool isAll) override;
	std::optional<vec2> PositionOf(uint32_t id) const override;
	void Place(uint32_t, vec2) override {} // All of them go at once: MoveBy.
	void Aim(bool isFree) override;
	Act Press(ImVec2 at) override;
	bool BeginsWire() override;
	void MoveBy(vec2 by) override;
	void EndMove(std::span<const uint32_t> ids, bool hasMoved, bool isCopied, bool isTakenBack) override;
	void Pull(ImVec2 at, bool isOver, bool isTakenBack) override;
	void PickInBox(vec2 low, vec2 high) override;
	bool CanCut() const override { return false; }
	void AcceptDrop() override;
	void PickAll() override;
	bool CanDuplicate() const override { return CanEdit() && !PickedIds().empty(); }
	void Duplicate() override;
	bool GrabsCopies() const override { return m_IsCopy; } // Whole Canvases stand beside the others.
	void Remove(bool joinsWires) override;
	void Copy() const override;
	void Paste(vec2 at) override;
	void OpenAddMenu(ImVec2 at) override { Open(Menu::Add, at); }
	void OpenMenuFor(ImVec2 at) override;
	void OpenRename() override;
	bool PutToolAway() override;
	void ChooseTool(Tool tool)
	{
		m_Tool = tool;
		m_LinkToFill.reset(); // Who draws does not pick what opens something any more.
	}
	bool IsMenuOpening() const override { return m_ToOpen != Menu::None || m_Written; }
	void UseOwnKeys() override;
	bool IsListInUse() const override { return m_HasOutline && m_Outline.IsInUse(); }
	float NextZoom(float zoom, int by) const override;
	float FittingZoom(float most) const override;

	void PullNew(vec2 at, bool isOver, bool isTakenBack);
	void PullSize(vec2 at, bool isOver, bool isTakenBack);
	void PullTurn(vec2 at, bool isOver, bool isTakenBack);
	void BeginChange();               // Remembers what is picked as it is now.
	void EndChange(bool isTakenBack); // The drag is over. Taken back, everything is as it was.
	bool HasLostHold() const;         // Somebody else took away what is dragged, or a Canvas.
	void EndNudge();                  // The arrow keys are let go.
	void CopyPicked();                // The copies are picked then, and their place is not settled yet.
	void PutBack(EntityId id, const Engine::Box& before); // Its Box as it was.
	void WrapText(Entity entity);                         // Whoever makes a text narrower wants it broken into lines.
	void PutPrefab(AssetId prefab, size_t sheet, vec2 point);
	void DropCanvas(AssetId prefab);
	bool IsCanvas(AssetId prefab) const; // It begins with one,
	bool HasBox(AssetId prefab) const;   // or with a Box.
	void PickParent();
	void PickChild();
	void PickNext(int by);
	void GoThroughBoxes(); // With the keys: into them, out of them and from one to the next.
	std::optional<size_t> SheetAt(vec2 paper) const;
	std::optional<size_t> TitleAt(ImVec2 screen) const;
	size_t SheetOf(EntityId box) const; // m_Sheets.size(): in none.
	vec2 OnSheet(size_t sheet, vec2 paper) const { return paper - m_Sheets[sheet].Corner; }
	// How far on the paper a distance on the screen is.
	float Reach(float points) const { return Pixels(points) / m_Paper.Unit; }
	void GatherGuides(size_t sheet, EntityId parent, std::span<const Entity> moved); // At what one stops there,
	void GatherSheetGuides();                                                        // or on the paper.
	Target TargetAt(size_t sheet, vec2 point, std::span<const Entity> moved) const;
	std::optional<Around> AroundPicked() const;
	Hold HoldAt(ImVec2 screen) const;
	uint32_t HotAt(ImVec2 screen); // What a click there takes, whatever is selected. 0: nothing.

	// --- InterfaceSheets.cpp ---
	bool MovesSheets() const; // What is in use is a Canvas or a folder, and not something on one.
	std::vector<size_t> SheetsIn(EntityId id) const; // Of a folder all of them, of a Canvas itself.
	std::vector<size_t> PickedSheets() const;
	std::vector<EntityId> PickedOnPaper() const; // Canvases and folders only.
	std::optional<Around> AroundSheet() const;   // The one Canvas that is picked, to be pulled larger.
	std::optional<Around> AroundAll() const;     // That, or what is picked on one.
	static BoxSpot FrameOf(std::span<const PlacedSheet> sheets);
	void PlaceFolders();
	std::optional<EntityId> FolderAt(ImVec2 screen) const; // By its label.
	ImU32 ColorOfFolder(Entity folder) const;
	void DrawFolders();
	void DrawTitle(size_t sheet);
	std::optional<ImVec4> CameraAt(size_t sheet) const; // The button by which one sees the game behind it.
	void DrawCameras();
	void BeginSheets();
	void SendSheets(std::span<const PlacedSheet> sheets, bool hasSizes);
	void MoveSheets(vec2 by);
	void PullSheet(vec2 at, bool isOver, bool isTakenBack);
	void NudgeSheets(vec2 by);
	void PutCanvasesAside();                 // Copies, beside what they are copies of.
	void PutCanvasesBack();                  // As they were when that began.
	bool IsClear(vec2 low, vec2 size) const; // Nothing lies there on the paper.
	const char* WhyNoCanvas() const;         // Null: one can be made now.
	void MakeCanvas(vec2 size, bool hasWholeSteps, std::optional<vec2> low = {}); // Else where there is room.
	EntityId PutCanvas(vec2 size, bool hasWholeSteps, std::optional<vec2> low);   // Until EndDrag it is the same step.
	void MakeUsualCanvas(vec2 low);
	void MakeFolder();                  // Around what is picked, or an empty one.
	void MoveToFolder(EntityId folder); // Null: out of the one it is in.
	void DrawSheetMenu();
	void DrawFolderMenu();
	void DrawFolderChoices();

	// --- InterfaceLinks.cpp ---
	LinkRef RefTo(EntityId from, size_t index) const;
	const CanvasLink* LinkOf(const LinkRef& ref) const; // Null: it is gone, or what it leads to is.
	void PlaceArrows();
	std::optional<size_t> ArrowAt(ImVec2 screen) const;
	std::optional<ImVec2> LinkHandle() const;    // Beside what is selected, to draw an arrow from.
	bool AimForLinks(ImVec2 screen, vec2 paper); // True: the pointer is for them.
	std::optional<Act> PressLinks();             // Nothing: it is not.
	void BeginLink(Entity from);                 // A Canvas, or something on one.
	void PullLink(vec2 at, bool isOver, bool isTakenBack);
	void PickArrow(const LinkRef& ref);
	// Null `by`: it is asked for then. In place of the one that this opens already.
	void MakeLink(EntityId from, EntityId to, EntityId by);
	void ChangeLink(const LinkRef& ref, const char* name, Json value);
	void MakeLinkedCanvas(EntityId from, EntityId by, std::optional<vec2> low);
	std::optional<vec2> SpotForNew() const; // Where that would lie if the arrow was let go now.
	void MakeButtonFor(const LinkRef& ref);
	void RemoveLink(LinkRef ref);
	void DrawArrows();
	void DrawLinkHandle();
	void DrawPulledLink(); // Or the one for which somebody picks what is clicked.
	void DrawLinkMenu();
	void DrawLinkTargets(EntityId from, EntityId by);
	void DrawLinkHint() const;
	ImVec4 BoundsOnScreen(EntityId id) const; // Of a Canvas or a Box on the paper.

	// --- InterfaceLook.cpp ---
	void DrawThings() override;
	void DrawOnTop() override;
	void DrawHint() override;
	std::vector<MapBox> BoxesOnMap() override;
	bool NeedsMap() const override;                  // It would only cover something if all of it is seen.
	ImVec2 ToScreen(size_t sheet, vec2 point) const; // s_OnPaper: the point is one of the paper.
	void DrawOutline(size_t sheet, const FlatPlace& place, vec2 size, ImU32 color, float width) const;
	void DrawHolds() const;     // The handles around what is selected.
	void DrawAnchor() const;    // What the one that is selected holds on to.
	void DrawTarget() const;    // Where what is moved would go.
	void DrawDistances() const; // From what is selected to what the pointer is over, while Alt is held.
	void DrawLine(size_t sheet, const BoxGuide& guide) const;
	void DrawTag(ImVec2 middle, std::string_view text, ImU32 color) const;

	// --- InterfaceBar.cpp ---
	BarParts PartsOfBar() const;
	float CoveredBelow() const override;
	void DrawBar();
	void DrawBarMenus();
	void DrawSnapMenu();
	void DrawNewMenu();
	void DrawPills();
	void DrawShapeMenu();
	void DrawZoomMenu();
	void DrawViewMenu();

	CanvasView m_View;
	InterfacePictures m_Pictures;
	std::optional<InterfaceMap> m_Map; // As the paper shows it,
	std::optional<InterfaceMap> m_Own; // and at each Canvas's own size, if that is another one.
	std::vector<PlacedSheet> m_Sheets; // As m_Map's.
	std::optional<InterfaceParts> m_Parts;
	std::vector<PlacedFolder> m_Folders; // Those around others come first.
	OutlinerPanel m_Outline;
	bool m_IsOld = true;
	std::optional<vec2> m_Shape;             // The paper shows how it looks on a screen of this shape.
	std::unordered_set<EntityId> m_OverGame; // Canvases behind which one sees what the game's camera does.

	std::vector<EntityId> m_Ids; // The paper knows everything by a number, from 1.
	std::unordered_map<EntityId, uint32_t> m_Numbers;
	std::vector<EntityId> m_SelectedThen; // What was selected everywhere, when the page took it over.

	Tool m_Tool = Tool::Select;
	Tool m_LastTool = Tool::Panel;  // Which a short bar shows beside Select.
	std::array<Tool, 8> m_LastOf{}; // Of each set. Select: none yet.
	size_t m_OpenSet = 0;           // Whose menu is open.
	ImVec2 m_BarMenuAt{}, m_BarLow{}, m_BarHigh{};
	Pulling m_Pulling = Pulling::Nothing;
	uint32_t m_Hot = 0; // Under the pointer.
	Hold m_HotHold, m_Hold;
	std::vector<Start> m_Changed; // What is moved or pulled, as it was.
	std::optional<Around> m_AroundBefore;
	std::vector<PlacedSheet> m_SheetsBefore; // Those that lay there when the drag began.
	std::optional<vec2> m_By;                // How far they have been moved or pulled.
	bool m_AreSpread = false;                // Over several Canvases, on which they stay.
	std::vector<EntityId> m_Wrapped;         // Texts that were only broken into lines for that.
	uint32_t m_Beneath = 0;                  // What lies beside a corner that is taken hold of to turn something.
	BoxSpot m_New;                           // What is drawn just now,
	size_t m_NewSheet = 0;                   // where,
	Target m_NewTarget;                      // and what it goes into.
	bool m_HasPulled = false;
	bool m_IsCopy = false;                        // What is moved was made for that,
	std::vector<EntityId> m_CopiedFrom, m_Copies; // of these: these.
	std::vector<PlacedSheet> m_MovedSheets;       // Whole Canvases that are moved or pulled, as they were,
	std::vector<std::pair<EntityId, Engine::Canvas>> m_CanvasesBefore; // and all there are: those get their places too.
	static constexpr size_t s_OnPaper = size_t(-1);
	static constexpr float s_TitlePoints = 24; // Above a Canvas, for its name.
	std::optional<Target> m_Target;
	std::optional<vec2> m_Ghost; // How far those have been moved that lie in a row, which decides where they are.
	std::vector<PlacedArrow> m_Arrows;
	std::optional<size_t> m_HotArrow; // Under the pointer.
	bool m_IsHandleHot = false;
	std::optional<LinkRef> m_PickedArrow;    // That was clicked last. Then nothing else is selected.
	std::optional<LinkRef> m_LinkToFill;     // A click on something says that this is what opens it.
	EntityId m_LinkFrom, m_LinkBy, m_LinkTo; // The new one that hangs on the pointer. No m_LinkTo: over nothing.
	BoxGuides m_Guides;
	std::vector<BoxGuide> m_Lines; // At which it stopped.
	size_t m_LinesOn = 0;          // Which sheet, or s_OnPaper.

	bool m_HasOutline = true; // There is room for it.

	Menu m_ToOpen = Menu::None;
	ImVec2 m_MenuAt{};
	std::optional<vec2> m_NewCanvasAt; // Where one was asked for on the paper.
	std::function<void()> m_Later;     // What a menu asks for that changes what is drawn.
	EntityId m_Renamed;
	std::string m_NewName;
	mutable std::vector<EntityId> m_Copied; // To be pasted.
	mutable bool m_IsCut = false;           // Then they are not copied but moved.

	EntityId m_Written; // Whose text is typed.
	std::string m_Words, m_WordsBefore;
	bool m_StartsWords = false;
	int m_WordPictures = 0;
	bool m_IsNudging = false;
};

} // namespace Engine::Editor::Ui
