#pragma once
// The Timeline: the keys and the curves of a clip, with its playback at the top, the clips there are at the left, and
// the character with the numbers of the chosen joint at the right. docs/ANIMATION.md tells how it is used. Its parts
// are in files of their own: TimelinePanel.cpp has the frame, the header and the clips, TimelineKeys.cpp the ruler and
// the rows of keys, TimelineCurves.cpp the list of joints and the curves, TimelineActs.cpp what the mouse and the
// keyboard do with keys, TimelineSide.cpp the character and its numbers.
//
// Times are frames in here, as they are on the screen; the clip counts in seconds.
#include "Editor/Window/Animation/AnimationWidgets.h"
#include "Editor/Window/Panel.h"

#include <set>

namespace Engine::Editor::Ui
{

inline constexpr ImU32 s_AutoKeyRed = IM_COL32(224, 58, 50, 255);
inline constexpr ImU32 s_HandleColor = IM_COL32(222, 176, 92, 255); // Of a key's handles, unlike any of the curves.
inline constexpr ImU32 s_LooseColor = IM_COL32(236, 160, 52, 255);  // Of a value that no key holds.

class TimelinePanel : public Panel
{
public:
	TimelinePanel(Workspace& workspace, AnimationDesk& desk, CharacterPictures& pictures)
		: m_Workspace(workspace),
		  m_Desk(desk),
		  m_View(desk, pictures, CharacterPictures::Shot::Timeline)
	{
	}
	void Draw(Workspace& workspace) override;
	void Update(Workspace& workspace) override;
	// A value that was changed without a key is no step of the history. While it is newer than all of those, it is what
	// Undo takes back first.
	bool CanUndo() const { return !m_Loose.empty() && m_Workspace.Edited.GetHistory().Position() <= m_LooseAt; }
	bool Undo();

private:
	struct Row // Of the keys. Without a part: all of the joint's.
	{
		int Joint = 0;
		std::optional<JointPart> Part;
	};
	enum class Act : uint8_t // What the mouse is in the middle of.
	{
		None,
		Press, // On a key or beside one: a click, or the beginning of something.
		Box,
		Move,
		Scale,
		Handle,
		Pan,
		Playhead,
	};
	enum class Along : uint8_t
	{
		Both,
		Frames,
		Values,
	};
	enum class Menu : uint8_t
	{
		None,
		SetKey,
		Keys,
		Way,
		Ease,
		Handles,
		Mirror,
		Snap,
		SnapTo, // What the magnet does.
		Thin,
		Clip,
		Length,
		Edit,
		Delete,
	};
	enum class Insert : uint8_t // What gets a key.
	{
		All,
		Moving, // What moves already, or was changed.
		Position,
		Rotation,
		Scale,
	};
	using Loose = AnimationDesk::Loose;

	// --- TimelinePanel.cpp ---
	void FollowClip();
	void TakeChanges();
	void DrawHeader();
	void DrawClipName(float left, float right, float y);
	void DrawClips(ImVec2 size);
	void DrawClipRow(const AnimationDesk::Listed& clip);
	void OpenMenuOf(AssetId clip); // Where the mouse is.
	void DrawEmpty(ImVec2 size);
	void Play();
	void Start(bool isForward);
	void Halt(); // On a whole frame.
	void Seek(float frame);
	void StopAt(float frame);
	void ToNextKey(bool isForward);
	void Rest(); // It stands still, and nothing loose is left.
	float Rate() const { return m_Desk.Doc().Curves().FramesPerSecond; }
	float Length() const { return std::max(m_Desk.Doc().Seconds() * Rate(), 1.0f); } // In frames.
	float SecondsOf(float frame) const { return frame / Rate(); }
	float FrameOf(float seconds) const { return seconds * Rate(); }
	float KeyFrame() const; // Where a key is set: while it plays, too, on a whole frame.

	// --- TimelineKeys.cpp ---
	void DrawKeys(ImVec2 at, ImVec2 size);
	void DrawRuler(ImVec2 at, ImVec2 size);
	void DrawRange(ImVec2 at, ImVec2 size);
	void DrawRows(ImVec2 at, ImVec2 size);
	std::vector<KeyRef> KeysUnderRows() const; // Of the rows, under the mouse.
	void ShowRange();

	// --- TimelineCurves.cpp ---
	void Gather(); // What is seen, and what of the chosen keys is still there.
	void DrawCurves(ImVec2 at, ImVec2 size);
	void DrawCurveBar(ImVec2 at, float width);
	void DrawJoints(ImVec2 at, ImVec2 size);
	void DrawJointRow(int joint, std::optional<int> channel, float width, float height);
	void DrawCanvas(ImVec2 at, ImVec2 size);
	void DrawLines(ImDrawList* list);
	void DrawPoints(ImDrawList* list);
	void DrawInLine(ImDrawList* list); // What a dragged key stands in line with.
	std::optional<ImVec2> EndOfHandle(const Curve& curve, size_t key, bool isOut) const; // If one is shown there.
	void FindUnderMouse();
	void FitValues(); // To the curves that are seen, over the frames that are.
	void FrameAll();
	void FrameChosen();

	// --- TimelineActs.cpp ---
	void Begin(Act act, bool isHeld);
	void PressKeys(bool isInRows);
	void UseMouse();
	void ChooseInBox();
	void EndPress();
	void Pan();
	void ChangeKeys();
	KeySet MoveKeys(ClipDoc& doc, float bySeconds, float byValue, bool hasFrames, bool hasValues, bool isTyped);
	void Finish(bool isKept);
	void TurnWheel(bool hasValues); // Nearer and farther. Ctrl: sideways, Shift: up and down.
	void Zoom(float frames, float values, float aboutFrame, float aboutValue);
	void TypeNumber();
	std::optional<float> Typed() const; // In place of the mouse, while keys follow it.
	void UseKeys();
	void DrawPopups();
	void DrawSetKeyMenu();
	void DrawKeysMenu();
	void DrawWays();
	void DrawEases();
	void DrawHandles();
	void DrawMirrors();
	void DrawSnaps();
	void DrawSnapTo();
	void DrawThinMenu();
	void DrawLengthRows();
	void DrawEditMenu();
	void DrawClipMenu();
	void Open(Menu menu, ImVec2 at);
	void AskToDelete(AssetId clip);
	std::string WhyItStays(AssetId clip) const; // Why it cannot be deleted. Empty: it can.
	// Both say why not.
	bool CanEdit(AssetId clip);
	bool CanEdit() { return CanEdit(m_Desk.Clip()); }
	void AnswerClick(); // On the last item, in case it is off because the clip cannot be changed.
	void Commit(ClipDoc doc, const std::string& label, const std::string& remark = {});
	void SetKeys(Insert what);
	void RemoveKeysHere(std::optional<JointPart> part);
	void RemoveChosen();
	void Copy();
	void Paste(bool isFlipped = false);
	void Duplicate(bool isInRows);
	void Mirror(bool isAlongFrames, bool isAboutMiddle);
	void SnapChosen(const std::string& label, const std::function<float(float seconds)>& to);
	void SetWay(KeyWay way);
	void SetEase(KeyEase ease);
	void SetHandles(HandleKind kind);
	void ChooseAll();
	void ChooseJoint(int joint, bool isMore);

	// --- TimelineSide.cpp ---
	void DrawSide(ImVec2 size);
	void DrawPicture(ImVec2 at, ImVec2 size);
	void DrawBones(ImVec2 at, ImVec2 size, const std::vector<mat4>& places, bool isHovered);
	void DrawNumbers(ImVec2 at, float width);
	void DrawNumber(int joint, int channel, ImVec2 at, float width, vec3 values);
	void DrawMark(int joint, int channel, ImVec2 at, float width);

	std::string NameOf(int joint) const { return m_Desk.Doc().Joints()[static_cast<size_t>(joint)].Name; }
	std::string NamesOfJoints() const; // "LeftArm" or "3 joints", of the chosen ones.
	std::string NameOfChosen() const;  // "LeftArm, Rotation X"
	bool IsLocked(int joint, JointPart part) const;
	bool IsLoose(int joint, JointPart part) const { return m_Loose.contains({joint, part}); }
	vec3 NumbersOf(int joint, JointPart part) const; // Now, with what is loose.
	void ForgetLoose();
	ImU32 ColorOfHead() const { return m_Loose.empty() ? s_Colors.AccentHot : s_LooseColor; }
	bool Snaps(bool what) const; // To one of the things in the magnet's menu, as Ctrl and the magnet have it.
	float Snapped(float frame) const;

	float ToX(float frame) const { return m_Left + (frame - m_From) / (m_To - m_From) * (m_Right - m_Left); }
	float ToFrame(float x) const { return m_From + (x - m_Left) / (m_Right - m_Left) * (m_To - m_From); }
	float ToY(float value) const
	{
		return m_CurvesHigh.y - (value - m_Lowest) / (m_Highest - m_Lowest) * (m_CurvesHigh.y - m_CurvesLow.y);
	}
	float ToValue(float y) const
	{
		return m_Lowest + (m_CurvesHigh.y - y) / (m_CurvesHigh.y - m_CurvesLow.y) * (m_Highest - m_Lowest);
	}

	Workspace& m_Workspace;
	AnimationDesk& m_Desk;
	CharacterView m_View;
	uint64_t m_Revision = 0, m_Opened = 0; // Of the desk.
	AssetId m_Clip;
	bool m_HasClip = false;
	float m_LengthSeen = 0, m_RateSeen = 0; // Of the clip, to notice that it became another.

	// --- what is chosen ---
	std::vector<int> m_Joints;             // The last one is the one whose numbers are shown.
	std::vector<std::string> m_JointNames; // To find them again in another clip.
	std::set<ChannelRef> m_HiddenChannels, m_LockedChannels;
	std::set<ChannelRef> m_Picked; // Only these curves of their joints are seen.
	std::vector<ChannelRef> m_Shown;
	KeySet m_Chosen;
	std::vector<CopiedKey> m_Copied;

	// --- values without a key ---
	Loose m_Loose;
	std::vector<Loose> m_LooseBefore; // As they were before each change of one.
	size_t m_LooseAt = 0;             // How many steps the history had at the last change.
	struct
	{
		Loose Now;
		std::vector<Loose> Before;
		size_t At = 0;
	} m_LooseThen; // When a drag of a number began.
	bool m_IsNumberDragged = false;
	bool m_HasAutoKeys = false;

	// --- time ---
	float m_Frame = 0, m_Start = 0, m_End = 1;
	double m_Speed = 1;
	bool m_IsPlaying = false, m_IsForward = true, m_Loops = true;
	struct Left
	{
		float Frame = 0, Start = 0, End = 0;
	};
	std::map<AssetId, Left> m_LeftAt; // Of clips that were open before.
	bool m_WasSeen = false, m_IsSeen = false;

	// --- what is seen ---
	float m_From = 0, m_To = 60, m_Lowest = -1, m_Highest = 1;
	float m_Left = 0, m_Right = 1;
	ImVec2 m_CurvesLow{}, m_CurvesHigh{}, m_RowsLow{}, m_RowsHigh{};
	std::vector<Row> m_Rows;
	float m_RowsTop = 0;
	bool m_WantsToFit = false, m_WantsToReveal = false;
	bool m_HasOnlyMoving = false; // The list of joints.
	std::string m_ClipWords, m_JointWords, m_CharacterWords;
	bool m_HasBones = true;

	// --- what the mouse does ---
	Act m_Act = Act::None;
	Along m_Along = Along::Both;
	bool m_IsHeld = false; // With a button. Else keys hang on the pointer until a click.
	bool m_IsMore = false, m_IsLess = false, m_IsInRows = false, m_WasChosen = false, m_IsCopying = false,
		 m_HasMoved = false;
	ImVec2 m_Pressed{}, m_LastMouse{};
	std::optional<KeyRef> m_Over;
	bool m_IsOverHandle = false, m_IsOutHandle = false;
	std::vector<KeyRef> m_Hit;
	std::vector<std::array<vec2, 2>> m_InLine; // From key to key, in seconds and values.
	ClipDoc m_Before;                          // What it all is worked out from anew, as long as it lasts.
	KeySet m_ChosenBefore;
	std::string m_Number;
	enum class RangePart : uint8_t
	{
		None,
		Start,
		End,
		Whole,
	} m_RangePart = RangePart::None;
	enum class RowsClick : uint8_t
	{
		None,
		Left,
		Right,
	} m_RowsClick = RowsClick::None;
	bool m_IsFieldDragged = false; // Of the chosen keys: m_Before and m_ChosenBefore are from before that.

	Menu m_ToOpen = Menu::None;
	ImVec2 m_MenuAt{};
	bool m_IsMenuInRows = false;
	AssetId m_MenuClip;
	double m_ThinDegrees = 1, m_ThinCentimetres = 0.5;
	bool m_ThinsAll = false;
	double m_NewLength = 0, m_NewRate = 0;
	std::string m_NewName;
	bool m_AsksForName = false;
};

// What the parts share.
enum class KeyMark : uint8_t
{
	None,  // It stands still.
	Moves, // It has keys, but none here.
	Key,
};
void DrawKeyMark(ImDrawList* list, ImVec2 middle, float radius, KeyMark mark, ImU32 color);
std::string FrameText(float frame);                                     // "12", or "12.25" between two.
std::string CountText(size_t count, const char* one, const char* many); // "1 key", "3 keys"
const char* NameOf(KeyWay way);
const char* NameOf(KeyEase ease);
const char* NameOf(HandleKind kind);
Icon IconOf(KeyWay way);
Icon IconOf(KeyEase ease);
Icon IconOf(HandleKind kind);

} // namespace Engine::Editor::Ui
