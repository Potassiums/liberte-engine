#pragma once
// What the panels are made of. A label is one as Dear ImGui has it: "Undo", or "##undo" for one that shows no words.
#include "Editor/Window/Icons.h"
#include "Editor/Window/Theme.h"
#include "Engine/Math/Math.h"

#include <initializer_list>
#include <span>
#include <string>
#include <string_view>

struct ImGuiWindow;

namespace Engine::Editor::Ui
{

// What somebody did to a value in this picture. A drag changes it again and again and is done when the button is let
// go.
struct Edit
{
	bool IsChanged = false;
	bool IsDone = false;
	bool IsTakenBack = false; // With Esc: the value is again what it was before.
	explicit operator bool() const { return IsChanged || IsDone || IsTakenBack; }
};

// --- text ---

float TextWidth(std::string_view text);
// Cut with dots where it is too long; true when it was. `alignment`: 0 at the left, 1 at the right.
bool TextIn(ImDrawList* list, ImVec2 low, ImVec2 high, std::string_view text, ImU32 color, float alignment = 0);
// Whether all of these words are in the text, whatever their case. "color" is in "Colour" as well.
bool HasWords(std::string_view text, std::string_view words);
void DrawIconIn(ImDrawList* list, Icon icon, ImVec2 low, ImVec2 high, float size, ImU32 color); // In the middle.
ImU32 ColorOnScreen(vec3 light, float opacity = 1);                       // Of light above 1 the hue at full strength.
void DrawWell(ImDrawList* list, ImVec2 low, ImVec2 high, bool isHovered); // Behind a field.
// For an empty panel, in its middle. If a button is to be below it, that has its width and is drawn next.
void EmptyNote(Icon icon, const char* text, const char* more = nullptr, float button = 0);
// What hovering over the last item tells.
void Hint(std::string_view text, const char* keys = nullptr);

// --- at the side of a canvas ---

void DrawDetailsHead(Icon icon, std::string_view name, std::string_view remark, float width);
void DrawWords(std::string_view text, ImU32 color, float width); // Over several lines, if it takes them.
void DrawHelp(std::initializer_list<std::pair<const char*, const char*>> lines, float width); // Keys, and what they do.

// --- buttons ---

struct ButtonLook
{
	bool IsOn = false; // A switch that is on, or the tool in use.
	bool IsEnabled = true;
	bool IsFlat = true;   // No body until the mouse is over it.
	bool IsQuiet = false; // A filter: on is its usual state, and off is faded.
	bool Opens = false;   // A small arrow says that it opens something.
	float Width = 0;      // Pixels; 0: as wide as it needs.
	float Height = 0;
	float IconSize = 16; // Points.
	ImU32 IconColor = 0; // 0: the text's.
	const char* Count = nullptr;
	ImU32 CountColor = 0;
	ImDrawFlags Corners = ImDrawFlags_RoundAll;
};
bool Button(
	const char* label, Icon icon, const ButtonLook& look = {}, std::string_view hint = {}, const char* keys = nullptr);
void ToolGap(); // A line between groups of buttons.

// A button on the viewport's picture: with round ends, and seen through.
struct PillLook
{
	bool IsOn = false;
	bool IsEnabled = true;
	bool Opens = false;
	ImDrawFlags Corners = ImDrawFlags_RoundAll; // Left or right: one half of two that belong together.
};
float PillWidth(Icon icon, std::string_view text, const PillLook& look = {});
bool Pill(const char* id, Icon icon, std::string_view text, const PillLook& look, std::string_view hint,
	const char* keys = nullptr);

// --- fields ---

std::string Sentence(std::string text); // As the messages of errors begin small.

bool SearchField(const char* id, const char* hint, std::string& text, float width);

struct NumberLook
{
	double Low = -std::numeric_limits<double>::infinity();
	double High = std::numeric_limits<double>::infinity();
	std::optional<std::pair<double, double>> Typed; // What may be typed, if that is more than a drag reaches.

	double Step = 0;    // Of a drag, for each point. 0: what fits the range or, without one, how large it is.
	bool HasBar = true; // How far it is along its range, if it has one, and a drag across it goes from end to end.
	const char* Unit = "";
	bool IsWhole = false;
	bool IsMixed = false;         // Of several things that have different ones.
	ImU32 Axis = 0;               // A strip of this colour at its left,
	const char* Letter = nullptr; // and this beside it, which can be a short word if there is no strip.
};
// Dragged sideways (Shift: finer, Ctrl: coarser, Esc: back) or clicked and typed into. "90/4" is worked out.
Edit NumberField(const char* id, double& value, const NumberLook& look, float width);
std::string NumberText(double value, const NumberLook& look);
bool ReadNumber(std::string_view text, const NumberLook& look, double& value);

bool CheckBox(const char* id, bool& isOn, bool isMixed = false);
bool ChoiceField(const char* id, int& index, std::span<const std::string> choices, float width, bool isMixed = false);
struct ListLook
{
	Icon Look = Icon::None;
	ImU32 IconColor = 0;    // 0: that of a quiet one.
	std::string_view Title; // What it is that is chosen, at the left.
	bool IsFaint = false;   // Nothing is chosen.
};
// Says what is chosen; whoever draws it opens the list to choose from.
bool ListField(const char* id, std::string_view text, const ListLook& look, float width);
Edit ColorField(const char* id, vec4& color, bool hasOpacity, float width, bool isMixed = false); // Linear.
Edit TextField(const char* id, std::string& text, float width, bool isMixed = false);

// A list to choose from, below the field that was drawn last, with one to search it by: `words`. Until EndPopupMenu.
bool BeginPicker(const char* id, bool isPressed, std::string& words, float width);
// Between the names and the values of a panel's rows, to be dragged. `share`: what the names take of its width. `top`:
// where on the screen the rows begin, if something else is above them.
void DragNamesWidth(float& share, float top = -std::numeric_limits<float>::infinity());

// The strip over a component or a group, which folds what is below it. Returns whether that is shown.
bool Section(
	const char* label, bool& isOpen, Icon icon = Icon::None, std::string_view remark = {}, float reservedAtRight = 0);

// --- tabs and menus ---

std::string PanelName(const char* shown); // Leaves room for the icon in its tab.
void PanelIcon(Icon icon);                // Right after Begin.
// A row that is selected. Of several the main one is the brightest.
void DrawSelectedRow(ImDrawList* list, ImVec2 low, ImVec2 high, bool isPanelInUse, bool isMain = true);

bool MenuItem(
	const char* label, Icon icon = Icon::None, const char* keys = nullptr, bool isOn = false, bool isEnabled = true);
bool BeginMenu(const char* label, Icon icon = Icon::None, bool isEnabled = true, const char* keys = nullptr);
void EndMenu();
void MenuHeading(const char* text);
// One of several to choose from in a menu. `width`: 0 for all there is.
bool ChoiceRow(
	const char* label, Icon icon, bool isOn, std::string_view hint = {}, float width = 0, const char* keys = nullptr);

// A menu that opens with ImGui::OpenPopup, below the last item or wherever there is room.
bool BeginPopupMenu(const char* id, ImVec2 at);
bool BeginPopupMenuAbove(const char* id, ImVec2 at); // `at`: its lower left corner.
bool BeginContextMenu(const char* id);               // Where the mouse is.
void EndPopupMenu();
// The same for a pill between these corners: of its own grey, in the shape of a speech bubble that points at it.
bool BeginBubbleMenu(const char* id, ImVec2 low, ImVec2 high);

// --- questions, in front of everything else ---

// Opens with ImGui::OpenPopup.
bool BeginQuestion(const char* id, const char* title, float width = 0); // Points; 0: as wide as what is in it.
void EndQuestion();
// Its answers side by side at the right. The first is given by Enter as well, the last by Esc. Returns which was given
// just now, -1 for none; the question is closed by its caller, since what was typed may not do.
int Answers(std::span<const char* const> names, bool isFirstPossible = true);

} // namespace Engine::Editor::Ui
