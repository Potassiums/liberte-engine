#pragma once
// A field that says which asset is meant. Clicked it opens a list to choose another one from; one from the Content
// Browser can be dropped on it as well.
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

struct AssetFieldLook
{
	bool IsMixed = false;      // Of several things that have different ones.
	const char* None = "None"; // What it is called when there is none.
	bool HasNone = true;       // Whether that can be chosen.
};

class AssetField
{
public:
	// True: another one was chosen. `kind`: empty for any.
	bool Draw(
		Workspace& workspace, AssetId& asset, std::string_view kind, float width, const AssetFieldLook& look = {});

private:
	std::string m_Words; // That are searched for in the list.
};

} // namespace Engine::Editor::Ui
