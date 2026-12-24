#pragma once
// Listening to a sound in the editor. What is heard is one at a time: a second one takes the place of the first.
#include "Editor/Window/Workspace.h"
#include "Engine/Audio/Sound.h"

namespace Engine::Editor::Ui
{

bool IsListeningTo(const Workspace& workspace, AssetId sound);
void SwitchListening(Workspace& workspace, AssetId sound); // Begins, or ends if it is played already.

// A row of a panel: a button, and a line that shows how far it is and is clicked to play it from there.
class SoundPlayer
{
public:
	void Draw(Workspace& workspace, AssetId sound);

private:
	// Held, or its file would be read again for every picture.
	std::shared_ptr<const Sound> m_Shown; // Null: it cannot be read.
	AssetId m_Id;
	uint64_t m_Revision = 0;
};

} // namespace Engine::Editor::Ui
