#pragma once
// Where everything in the interface is, by the name it goes by, so that a test can press it like somebody with a mouse.
// Dear ImGui calls the functions its own test engine would have. It costs time, so it is only on in tests.
#include <imgui.h>
#include <imgui_internal.h>

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Engine::Editor::Ui
{

class ItemBook
{
public:
	struct Item
	{
		ImGuiID Id = 0;
		std::string Label;  // As it was given: "Save", or "##save" for one that shows no words.
		std::string Window; // What stands behind the ### of its name, or all of it.
		ImRect Place;       // As far as it can be seen.
		bool IsEnabled = true;
	};

	void Attach(ImGuiContext& context);
	void Clear() { m_Items.clear(), m_ById.clear(); }

	const std::vector<Item>& Items() const { return m_Items; } // Of the last picture; only what can be seen.
	// "Save", or "Outliner/Save" for the one in that window. Null: there is none, or it cannot be seen.
	const Item* Find(std::string_view name) const;
	std::string ListOf(std::string_view window = {}) const; // For the message of a test that finds nothing.

	// Called by Dear ImGui.
	void Add(ImGuiContext& context, ImGuiID id, const ImRect& place, const ImGuiLastItemData* data);
	void Name(ImGuiID id, const char* label);

private:
	std::vector<Item> m_Items;
	std::unordered_map<ImGuiID, size_t> m_ById;
};

// Gives the last item a name in the book. The library's own widgets do it by themselves.
void NameItem(ImGuiID id, const char* label);
void NamePlace(ImVec2 at, const char* label); // Something that is drawn there and is no item of Dear ImGui's.

} // namespace Engine::Editor::Ui
