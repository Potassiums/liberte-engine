#pragma once
// The splash screen from the program's start until there is something else to look at. That is once: what is loaded
// later is shown by the window that is there by then.
#include "Editor/Window/Start/SplashScreen.h"

#include <functional>

namespace Engine::Editor::Ui
{

class LoadingScreen
{
public:
	// `open` shows a splash screen that begins there, or gives nothing if there can be none.
	using Opener = std::function<std::unique_ptr<SplashScreen>(const LoadProgress& begin)>;
	explicit LoadingScreen(Opener open)
		: m_Open(std::move(open))
	{
	}

	void Follow(const LoadProgress& progress);
	void Drop(); // At once, because something else is to be seen.
	// The program waits for the user now. The splash screen shows the rest and goes by itself.
	void Finish() { Follow({.Step = LoadStep::Ready}); }
	void KeepInFront(); // Of the window that comes up now.
	// To be called before each picture of the editor: the splash screen goes when one has been drawn. Returns whether
	// it waits for that.
	bool WaitForPicture();

private:
	bool IsLoading() const { return m_HasBegun && !m_IsOver; }

	Opener m_Open;
	std::unique_ptr<SplashScreen> m_Splash;
	bool m_HasBegun = false;
	bool m_IsOver = false; // It has shown the rest, or was dropped. There is no other one after that.
	int m_Rounds = 0;
};

} // namespace Engine::Editor::Ui
