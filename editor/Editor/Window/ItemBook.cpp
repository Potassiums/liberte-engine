#include "Editor/Window/ItemBook.h"

#include <algorithm>

namespace Engine::Editor::Ui
{

namespace
{

std::string_view ShortNameOf(std::string_view name)
{
	const size_t at = name.rfind("###");
	return at == std::string_view::npos ? name : name.substr(at + 3);
}

} // namespace

void ItemBook::Attach(ImGuiContext& context)
{
	context.TestEngine = this;
	context.TestEngineHookItems = true;
}

void ItemBook::Add(ImGuiContext& context, ImGuiID id, const ImRect& place, const ImGuiLastItemData* data)
{
	const ImGuiWindow* window = context.CurrentWindow;
	if (!window || id == 0)
		return;
	ImRect seen = place;
	seen.ClipWithFull(window->ClipRect);
	if (seen.GetWidth() < 1 || seen.GetHeight() < 1 || window->Hidden)
		return;
	const auto [entry, isNew] = m_ById.try_emplace(id, m_Items.size());
	if (isNew)
		m_Items.push_back({.Id = id, .Label = {}, .Window = std::string(ShortNameOf(window->RootWindow->Name))});
	Item& item = m_Items[entry->second];
	item.Place = seen;
	item.IsEnabled = !data || (data->ItemFlags & ImGuiItemFlags_Disabled) == 0;
}

void ItemBook::Name(ImGuiID id, const char* label)
{
	const auto found = m_ById.find(id);
	if (found != m_ById.end() && label)
		m_Items[found->second].Label = label;
}

const ItemBook::Item* ItemBook::Find(std::string_view name) const
{
	const size_t slash = name.find('/');
	const std::string_view window = slash == std::string_view::npos ? std::string_view() : name.substr(0, slash),
						   label = slash == std::string_view::npos ? name : name.substr(slash + 1);
	const auto isIt = [&](const Item& item)
	{
		if (!window.empty() && item.Window != window)
			return false;
		const std::string_view own = item.Label;
		return own == label || own.substr(0, own.find("##")) == label || ShortNameOf(own) == label;
	};
	// The last one lies over the others: a menu's entry over a button of the same name.
	const auto found = std::find_if(m_Items.rbegin(), m_Items.rend(), isIt);
	return found == m_Items.rend() ? nullptr : &*found;
}

std::string ItemBook::ListOf(std::string_view window) const
{
	std::string list;
	for (const Item& item : m_Items)
		if (!item.Label.empty() && (window.empty() || item.Window == window))
			list += (list.empty() ? "" : ", ") + item.Window + "/" + item.Label;
	return list;
}

void NameItem(ImGuiID id, const char* label)
{
	ImGuiContext& context = *ImGui::GetCurrentContext();
	if (context.TestEngineHookItems)
		static_cast<ItemBook*>(context.TestEngine)->Name(id, label);
}

void NamePlace(ImVec2 at, const char* label)
{
	ImGuiContext& g = *ImGui::GetCurrentContext(); // The next line wants it by that name.
	const ImGuiID id = ImGui::GetID(label);
	const ImRect box(at.x - 3, at.y - 3, at.x + 3, at.y + 3);
	IMGUI_TEST_ENGINE_ITEM_ADD(id, box, nullptr);
	NameItem(id, label);
}

} // namespace Engine::Editor::Ui

// What Dear ImGui expects of a test engine.
void ImGuiTestEngineHook_ItemAdd(ImGuiContext* context, ImGuiID id, const ImRect& place, const ImGuiLastItemData* data)
{
	static_cast<Engine::Editor::Ui::ItemBook*>(context->TestEngine)->Add(*context, id, place, data);
}

void ImGuiTestEngineHook_ItemInfo(ImGuiContext* context, ImGuiID id, const char* label, ImGuiItemStatusFlags)
{
	static_cast<Engine::Editor::Ui::ItemBook*>(context->TestEngine)->Name(id, label);
}

void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}

const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID)
{
	return nullptr;
}
