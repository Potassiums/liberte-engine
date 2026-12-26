#pragma once
// The Interface page: every Screen of the scene side by side on a canvas, as the game shows them, to be drawn, moved,
// sized and held to their edges with the mouse. docs/INTERFACE.md tells how it is used. What is selected here is what
// is selected everywhere: the Outliner has the order of things and the Details have all their values.
//
// Its parts are in files of their own: InterfacePanel.cpp has the header, the menus and what is done;
// InterfaceCanvas.cpp what the mouse takes hold of; InterfaceLook.cpp what lies over the picture; InterfaceSide.cpp the
// numbers beside it. How the Screens themselves are drawn is the business of InterfacePictures.
#include "Editor/GameInterface/BoxTools.h"
#include "Editor/Window/Canvas.h"
#include "Editor/Window/GameInterface/InterfacePictures.h"
#include "Editor/Window/Panel.h"
#include "Editor/Window/Widgets.h"

#include <functional>

namespace Engine::Editor::Ui
{

class InterfacePanel : public Panel, Canvas
{
public:
	explicit InterfacePanel(Workspace& workspace);

	void Draw(Workspace& workspace) override;
	void DrawPictures(nvrhi::ICommandList* commands) { m_Pictures.Draw(m_Workspace.Edited, commands); }

private:
	enum class Tool : uint8_t
	{
		Select,
		Screen,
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
		const char* Name; // As Interface.Create knows it.
		Icon Look;
		ImGuiKey Key;
		const char* Note;
	};
	static const ToolText& TextOfTool(Tool tool);
	enum class Menu : uint8_t
	{
		None,
		Add,
		Boxes,
		Screen,
		NewScreen,
	};
	enum class Pulling : uint8_t // While the mouse is in the middle of something of this canvas's own.
	{
		Nothing,
		New,  // Something is drawn.
		Size, // A handle,
		Turn, // or the place beside a corner.
	};
	struct PlacedSheet // Where a Screen lies on the paper.
	{
		EntityId Id;
		vec2 Corner{0.0f};
		vec2 Room{0.0f};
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
	struct Around // What is selected, in units of the Screen.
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
	void DrawHeader();
	void DrawTools(float& x, float y, float room);
	void DrawView(float right, float y, float room);
	void DrawShapeMenu();
	void DrawViewMenu();
	void DrawPopups();
	void DrawAddMenu();
	void DrawBoxesMenu();
	void DrawScreenMenu();
	void DrawNewScreens(); // The sizes to choose from.
	void DrawNothing();    // There is no Screen yet.
	void DropOnNothing();
	void DrawTextField();
	void Open(Menu menu, ImVec2 at);

	const World& Scene() const { return m_Workspace.Edited.Shown(); }
	bool CanEdit() const { return m_Workspace.IsEditing(); }
	void Refresh(); // Where everything lies, if something may have changed.
	std::optional<Json> Do(const char* command, Json arguments, bool isDrag = false);
	void MakeScreen(vec2 size, bool hasWholeSteps);
	// Null: it could not be made, and that was said. What is done to it until EndDrag is the same step.
	EntityId Make(
		Tool tool, size_t sheet, EntityId parent, int index, vec2 low, std::optional<vec2> size, AssetId texture = {});
	// Of its usual size. Null: it goes into what lies there.
	void MakeAt(Tool tool, vec2 paper, AssetId texture = {}, const Target* into = nullptr);
	void Send(
		const std::vector<std::pair<EntityId, BoxSpot>>& spots); // Where they are to be, as the canvas shows them.
	void Order(int by, bool isAll = false, bool isHeld = false); // Before or behind its neighbours.
	void StepInStack(vec2 way);                                  // With the arrow keys.
	void Wrap(const char* kind);
	EntityId LabelOf(Entity box) const; // Its own, or the one that is written on it. Null: there is none.
	void EditText(EntityId label);
	void AnchorByPlace(EntityId box); // To what is near.
	void DuplicateAside();
	void Cut();
	void PasteAt(vec2 paper); // Where somebody clicked.
	void PasteInto(const Target& target, std::optional<vec2> middle = {});
	Target TargetForPaste() const;
	void PutAside(std::span<const EntityId> ids); // So far that they do not cover what they are copies of.
	const char* WhyNoScreen() const;              // Null: one can be made now.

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
	void Remove(bool joinsWires) override;
	void Copy() const override;
	void Paste(vec2 at) override;
	void OpenAddMenu(ImVec2 at) override { Open(Menu::Add, at); }
	void OpenMenuFor(ImVec2 at) override;
	void OpenRename() override;
	bool PutToolAway() override { return std::exchange(m_Tool, Tool::Select) != Tool::Select; }
	bool IsMenuOpening() const override { return m_ToOpen != Menu::None || m_Written; }
	void UseOwnKeys() override;
	float NextZoom(float zoom, int by) const override;
	float FittingZoom(float most) const override;

	void PullNew(vec2 at, bool isOver, bool isTakenBack);
	void PullSize(vec2 at, bool isOver, bool isTakenBack);
	void PullTurn(vec2 at, bool isOver, bool isTakenBack);
	void BeginChange();               // Remembers what is picked as it is now.
	void EndChange(bool isTakenBack); // The drag is over. Taken back, everything is as it was.
	bool HasLostHold() const;         // Somebody else took away what is dragged, or a Screen.
	void EndNudge();                  // The arrow keys are let go.
	void CopyPicked();                // The copies are picked then, and their place is not settled yet.
	void PutBack(EntityId id, const Engine::Box& before); // Its Box as it was.
	void WrapText(Entity entity);                         // Whoever makes a text narrower wants it broken into lines.
	void PutPrefab(AssetId prefab, size_t sheet, vec2 point);
	void DropScreen(AssetId prefab);
	bool IsScreen(AssetId prefab) const; // It begins with one,
	bool HasBox(AssetId prefab) const;   // or with a Box.
	void PickParent();
	void PickChild();
	void PickNext(int by);
	std::optional<size_t> SheetAt(vec2 paper) const;
	std::optional<size_t> TitleAt(ImVec2 screen) const;
	size_t SheetOf(EntityId box) const; // m_Sheets.size(): in none.
	vec2 OnSheet(size_t sheet, vec2 paper) const { return paper - m_Sheets[sheet].Corner; }
	// How far on the paper a distance on the screen is.
	float Reach(float points) const { return Pixels(points) / m_Paper.Unit; }
	void GatherGuides(size_t sheet, EntityId parent, std::span<const Entity> moved);
	Target TargetAt(size_t sheet, vec2 point, std::span<const Entity> moved) const;
	std::optional<Around> AroundPicked() const;
	Hold HoldAt(ImVec2 screen) const;
	uint32_t HotAt(ImVec2 screen); // What a click there takes, whatever is selected. 0: nothing.

	// --- InterfaceLook.cpp ---
	void DrawGround() override {}
	void DrawThings() override;
	void DrawOnTop() override;
	void DrawHint() override;
	std::vector<MapBox> BoxesOnMap() override;
	bool NeedsMap() const override; // It would only cover something if all of it is seen.
	ImVec2 ToScreen(size_t sheet, vec2 point) const;
	void DrawTitle(size_t sheet);
	void DrawOutline(size_t sheet, const FlatPlace& place, vec2 size, ImU32 color, float width) const;
	void DrawHolds() const;     // The handles around what is selected.
	void DrawAnchor() const;    // What the one that is selected holds on to.
	void DrawTarget() const;    // Where what is moved would go.
	void DrawDistances() const; // From what is selected to what the pointer is over, while Alt is held.
	void DrawLine(size_t sheet, const BoxGuide& guide) const;
	void DrawTag(ImVec2 middle, std::string_view text, ImU32 color) const;

	// --- InterfaceSide.cpp ---
	void DrawSide(ImVec2 size);
	void DrawBoxSide(float width);
	void DrawScreenSide(float width);
	void DrawKeysSide(float width);
	void DrawAlign(float width);
	void DrawNumbers(float width);
	void DrawAnchors(float width);
	void HoldNumbers(const Edit& edit, const std::function<void()>& change); // Esc brings back all of the Box.
	void SetScreen(EntityId id, const char* field, Json value, const Edit& edit);

	CanvasView m_View;
	InterfacePictures m_Pictures;
	std::optional<InterfaceMap> m_Map; // As the canvas shows it,
	std::optional<InterfaceMap> m_Own; // and at each Screen's own size, if that is another one.
	std::vector<PlacedSheet> m_Sheets; // As m_Map's.
	bool m_IsOld = true;
	std::optional<vec2> m_Shape; // The canvas shows how it looks on a screen of this shape.

	std::vector<EntityId> m_Ids; // The canvas knows everything by a number, from 1.
	std::unordered_map<EntityId, uint32_t> m_Numbers;
	std::vector<EntityId> m_SelectedThen; // What was selected everywhere, when the canvas took it over.

	Tool m_Tool = Tool::Select;
	Pulling m_Pulling = Pulling::Nothing;
	uint32_t m_Hot = 0; // Under the pointer.
	Hold m_HotHold, m_Hold;
	std::vector<Start> m_Changed; // What is moved or pulled, as it was.
	std::optional<Around> m_AroundBefore;
	std::vector<PlacedSheet> m_SheetsBefore; // Those that lay there when the drag began.
	std::optional<vec2> m_By;                // How far they have been moved or pulled.
	bool m_AreSpread = false;                // Over several Screens, on which they stay.
	std::vector<EntityId> m_Wrapped;         // Texts that were only broken into lines for that.
	uint32_t m_Beneath = 0;                  // What lies beside a corner that is taken hold of to turn something.
	BoxSpot m_New;                           // What is drawn just now,
	size_t m_NewSheet = 0;                   // where,
	Target m_NewTarget;                      // and what it goes into.
	bool m_HasPulled = false;
	bool m_IsCopy = false;              // What is moved was made for that,
	std::vector<EntityId> m_CopiedFrom; // of these.
	std::optional<Target> m_Target;
	std::optional<vec2> m_Ghost; // How far those have been moved that lie in a row, which decides where they are.
	BoxGuides m_Guides;
	std::vector<BoxGuide> m_Lines; // At which it stopped.
	size_t m_LinesOn = 0;

	std::vector<std::pair<EntityId, Engine::Box>> m_NumbersBefore; // While one of them is pulled.
	bool m_HasRoomForSide = true;

	Menu m_ToOpen = Menu::None;
	ImVec2 m_MenuAt{};
	mutable std::vector<EntityId> m_Copied; // To be pasted.
	mutable bool m_IsCut = false;           // Then they are not copied but moved.

	EntityId m_Written; // Whose text is typed.
	std::string m_Words, m_WordsBefore;
	bool m_StartsWords = false;
	int m_WordPictures = 0;
	bool m_IsNudging = false;
};

} // namespace Engine::Editor::Ui
