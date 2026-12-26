#pragma once
// Dear ImGui as the editor uses it: its fonts, colours and settings, one picture after the other. It needs neither a
// window nor a graphics card; what was pressed comes in through ImGui::GetIO, from a window or from a test.
#include "Editor/Window/ItemBook.h"

#include <imgui.h>

#include <set>
#include <string>

struct ImGuiWindow;

namespace Engine::Editor::Ui
{

class Interface
{
public:
	Interface();
	~Interface();
	Interface(const Interface&) = delete;
	Interface& operator=(const Interface&) = delete;

	void MakeCurrent() const { ImGui::SetCurrentContext(m_Context); }
	// `scale`: 1 on a screen with 96 dots an inch. The size of the picture and the time since the last one are in
	// ImGui::GetIO already. Between the two everything is put into the picture.
	void Begin(float scale);
	void End();
	const ImDrawData& Picture() const; // Good until the next Begin.
	// Where nothing is drawn, for want of a card: Dear ImGui's textures count as made.
	void SkipDrawing();

	ItemBook& NameItems(); // From here on; for tests.
	const ItemBook& Items() const { return m_Items; }
	// What was found wrong with how the window is put together. Dear ImGui would say so in a red box over what somebody
	// is doing; here it goes to the log, once and not in every picture.
	const std::set<std::string>& Mistakes() const { return m_Mistakes; }

private:
	static void Tell(ImGuiContext* context, void* self, const char* what);
	void Tell(const ImGuiWindow* window, const std::string& what);

	ImGuiContext* m_Context;
	ItemBook m_Items;
	std::set<std::string> m_Mistakes;
	float m_Scale = 0;
};

} // namespace Engine::Editor::Ui
