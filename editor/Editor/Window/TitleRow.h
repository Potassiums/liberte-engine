#pragma once
// Between the editor's window and the desktop: where it stands, and the first row of the interface as its title. That
// is done on Windows only; elsewhere the system puts its own title above.
#include "Editor/Preferences.h"
#include "Engine/Math/Math.h"

#include <functional>
#include <memory>

struct GLFWwindow;

namespace Engine::Editor::Ui
{

struct WindowFrame;

class TitleRow
{
public:
	// Null: the system's own title stays. `frame` says which parts of the row move the window, and has to outlive this.
	// `goOn` is called again and again while the user moves or resizes the window, for which the system holds the
	// program up.
	static std::unique_ptr<TitleRow> Put(GLFWwindow* window, const WindowFrame& frame, std::function<void()> goOn);
	virtual ~TitleRow() = default;
};

WindowPlace PlaceOf(GLFWwindow* window);
// Where it was the last time, or in the middle of the first screen if it was never open.
void ShowAt(GLFWwindow* window, const WindowPlace& place);
// For one that cannot be resized: so many points large, or as large as there is room, in the middle of the screen where
// the editor's own window is. It is not shown by that.
void PlaceInMiddle(GLFWwindow* window, vec2 points, const WindowPlace& editor);
void ShowInFront(GLFWwindow* window);

} // namespace Engine::Editor::Ui
