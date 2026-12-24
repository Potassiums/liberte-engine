#pragma once
// Does what somebody wishes in the projects menu, before there is a window of the editor and in it.
#include "Editor/Session.h"
#include "Editor/Window/Start/ProjectsMenu.h"

namespace Engine::Editor::Ui
{

// Opens or makes the project and goes to the scene where one was in it the last time. What is not saved is lost.
// Returns how many things in it could not be read; the log says which.
Result<size_t> Fulfil(Session& session, const ProjectWish& wish);
std::string ProblemsText(size_t count); // For the user, of what Fulfil returned.

// Draws the scene as the user sees it, for the project's card in the menu. Does nothing without a project or a place
// for it.
void KeepPicture(Session& session);

} // namespace Engine::Editor::Ui
