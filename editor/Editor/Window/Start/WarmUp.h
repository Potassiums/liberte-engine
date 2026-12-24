#pragma once
// Has the graphics card make what it draws scenes with, so that the first picture of a project does not wait for it.
#include "Editor/Session.h"

namespace Engine::Editor::Ui
{

// Opens the card and draws a few small pictures that nobody sees. Fails only if there is no card that can be used.
Result<void> WarmUp(Session& session, const std::function<void(const LoadProgress& progress)>& follower);

} // namespace Engine::Editor::Ui
