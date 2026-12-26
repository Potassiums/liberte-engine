#pragma once
// What the player can do, by the names that scripts ask for, and which keys, buttons and sticks mean it. A control is
// pressed to be bound, or chosen from a list.
#include "Editor/Window/PropertyRows.h"
#include "Editor/Window/Widgets.h"
#include "Editor/Window/Workspace.h"
#include "Engine/Input/InputMap.h"

#include <functional>
#include <optional>
#include <unordered_set>

namespace Engine::Editor::Ui
{

class InputPage
{
public:
	void Draw(Workspace& workspace);
	// What asks for a control to be pressed. In the window that the page is in, and not in the page itself.
	void DrawQuestion(Workspace& workspace);
	void CarryOut(Workspace& workspace); // What was done in it, after all is drawn.
	void Hear(const std::vector<InputEvent>& events);

private:
	struct Place // Of a binding. The one behind the last is new.
	{
		size_t Action = 0, Binding = 0;
	};
	using Actions = std::vector<InputAction>;

	void DrawAction(const Actions& all, size_t index);
	void DrawBinding(const Actions& all, Place place);
	void DrawNewBinding(const Actions& all, size_t action);
	void DrawControlChoices(const Actions& all, Place place, bool isPressed);
	void Change(const Edit& edit, std::function<void(Actions& all)> change); // In CarryOut.
	void Bind(Place place, InputControl control, float value);
	void Ask(Place place);

	std::unordered_set<std::string> m_Unfolded; // By their names.
	std::string m_Words;                        // To search the controls by.
	std::vector<std::pair<Edit, std::function<void(Actions& all)>>> m_Changes;
	Place m_Asked;
	bool m_WantsToAsk = false, m_IsListening = false;
	bool m_Advanced = false;
	PropertyRows m_Rows;
	std::optional<InputEvent> m_Heard;
};

// "1", "Left Shift", "Gamepad Left X".
std::string NameOfControl(InputControl control);
// How a control that was pressed or pushed is bound. `now`: what is bound there so far; none: it joins the others.
InputBinding BindingFor(const InputAction& action, const InputBinding* now, InputControl control, float value);

} // namespace Engine::Editor::Ui
