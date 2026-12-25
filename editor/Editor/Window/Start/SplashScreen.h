#pragma once
// The splash screen on the desktop. It lives on a thread of its own and needs no graphics card, so that it is there at
// once and moves on while the program is held up by what it loads.
#include "Editor/LoadProgress.h"
#include "Editor/Preferences.h"

#include <filesystem>
#include <memory>

namespace Engine::Editor::Ui
{

class SplashScreen
{
public:
	// `pictures`: the folder they lie in. `editor`: where its window will be. This one comes up on the same screen,
	// with as much of the wireframe as `begin` stands for. `isVisible` false: it does all it does, but is never shown
	// (tests). Null: there is none on this system.
	static std::unique_ptr<SplashScreen> Open(const std::filesystem::path& pictures, const WindowPlace& editor,
		const LoadProgress& begin = {}, bool isVisible = true);
	virtual ~SplashScreen() = default; // It goes at once.

	virtual void Follow(const LoadProgress& progress) = 0;
	// In front of every other window from now on. For the moment when the editor's own comes up behind it. It then
	// takes the keyboard for as long as it is there: a key means that somebody has seen enough of it, as a click does,
	// and is not meant for what lies behind.
	virtual void KeepInFront() = 0;
	// Everything is ready and it has gone by itself, or it could not be shown.
	virtual bool IsOver() const = 0;
};

} // namespace Engine::Editor::Ui
