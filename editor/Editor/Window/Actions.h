#pragma once
// What the menus, the toolbar and the keys do. Whatever changes something runs a command of the session; an action only
// adds what somebody in front of the window needs: a name, a key, an icon, and what it is meant for just now.
#include "Editor/Window/Icons.h"

#include <imgui.h>

#include <array>
#include <functional>
#include <string>

namespace Engine::Editor::Ui
{

enum class ActionId : uint8_t
{
	NewScene,
	NewFlatScene,
	NewProject,
	OpenProject,
	ProjectList,
	Save,
	SaveAs,
	ProjectSettings,
	Exit,
	Undo,
	Redo,
	Create,
	Rename,
	Duplicate,
	Delete,
	SelectAll,
	SelectNothing,
	Hide,
	ShowAll,
	SelectionMode,
	ModellingMode,
	SelectTool,
	MoveTool,
	RotateTool,
	ScaleTool,
	SwitchAxes,
	Snap,
	FrameSelected,
	FrameAll,
	Orthographic,
	Handles,
	Play,
	Simulate,
	Pause,
	Step,
	Stop,
	PlaySounds,
	Viewport,
	Modelling,
	Outliner,
	Details,
	Lighting,
	Browser,
	Log,
	History,
	ShaderEditor,
	Timeline,
	AnimationGraph,
	StateMachine,
	Interface,
	Effects,
	Larger,
	Smaller,
	PlainSize,
	ResetLayout,
	Keys,
	About,
	Count
};

struct Action
{
	const char* Name = "";
	Icon Look = Icon::None;
	ImGuiKeyChord Keys = 0;
	ImGuiKeyChord OtherKeys = 0; // They do the same.
	const char* Note = "";
	bool IsForScene = false; // Its keys mean something else in a panel that has nothing to do with the scene.
	bool Repeats = false;    // While its keys are held.
	std::function<void()> Run;
	std::function<bool()> Can = {};  // Empty: always.
	std::function<bool()> IsOn = {}; // Of a switch.
};

class ActionTable
{
public:
	Action& operator[](ActionId id) { return m_Actions[static_cast<size_t>(id)]; }
	const Action& operator[](ActionId id) const { return m_Actions[static_cast<size_t>(id)]; }

	bool Can(ActionId id) const { return !(*this)[id].Can || (*this)[id].Can(); }
	bool IsOn(ActionId id) const { return (*this)[id].IsOn && (*this)[id].IsOn(); }
	void Run(ActionId id) const // If it can.
	{
		if (Can(id))
			(*this)[id].Run();
	}
	std::string KeysOf(ActionId id) const; // "Ctrl+Shift+Z". Empty: it has none.

	bool Button(ActionId id, bool hasName = true) const;
	bool MenuItem(ActionId id, const char* name = nullptr) const;
	// Does what was pressed. `isForScene`: whether the panel in use shows the scene.
	void ReadKeys(bool isForScene) const;

private:
	std::array<Action, static_cast<size_t>(ActionId::Count)> m_Actions;
};

std::string NameOfKeys(ImGuiKeyChord keys);

} // namespace Engine::Editor::Ui
