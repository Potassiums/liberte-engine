#include "Editor/Window/Pages.h"

#include "Editor/Window/Panel.h"
#include "Editor/Window/Widgets.h"

#include <imgui_internal.h>

#include <algorithm>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_TurnSeconds = 0.5f; // Shorter ones are on the way to somewhere else.

struct PageText
{
	WindowPage Page;
	const char* Name;
	Icon Look;
	const char* Note;
};
constexpr PageText s_Pages[] = {
	{WindowPage::General, "General", Icon::Browser, "The project's files, the log and the history"},
	{WindowPage::Shader, "Shader Editor", Icon::Nodes, "Materials made of nodes"},
	{WindowPage::Animation, "Animation", Icon::Animation, "How characters move: their clips, and what they do when"},
	{WindowPage::Interface, "Interface", Icon::Screen, "What a game shows on the screen: menus, bars and texts"},
	{WindowPage::Effects, "VFX", Icon::Effect, "Fire, smoke, sparks: effects made of particles"},
};

std::optional<WindowPage> PageOf(PanelId panel)
{
	switch (panel)
	{
	case PanelId::Browser:
	case PanelId::Log:
	case PanelId::History:
		return WindowPage::General;
	case PanelId::ShaderEditor:
		return WindowPage::Shader;
	case PanelId::Timeline:
	case PanelId::AnimationGraph:
	case PanelId::StateMachine:
		return WindowPage::Animation;
	case PanelId::GameInterface:
		return WindowPage::Interface;
	case PanelId::Effects:
		return WindowPage::Effects;
	default:
		return {};
	}
}

bool IsOn(PanelId panel, WindowPage page)
{
	return PageOf(panel) == page;
}

// Also of a panel that is not drawn just now, or was not drawn yet.
const ImGuiDockNode* PlaceOf(PanelId panel)
{
	if (const ImGuiWindow* window = WindowOf(panel))
		return window->DockId ? ImGui::DockBuilderGetNode(window->DockId) : nullptr;
	const std::string name = PanelName(TextOf(panel).Name);
	const ImGuiWindowSettings* settings = ImGui::FindWindowSettingsByID(ImHashStr(name.c_str()));
	return settings && settings->DockId ? ImGui::DockBuilderGetNode(settings->DockId) : nullptr;
}

// What lies below the viewport and has this in it. Null: it is somewhere else. Where the ways of the two from the top
// of the tree part, it is one above the other.
const ImGuiDockNode* RowBelowViewport(const ImGuiDockNode* own)
{
	const ImGuiDockNode* view = PlaceOf(PanelId::Viewport);
	for (; own && own->ParentNode; own = own->ParentNode)
		for (const ImGuiDockNode* other = view; other && other->ParentNode; other = other->ParentNode)
			if (own != other && own->ParentNode == other->ParentNode)
				return own->ParentNode->SplitAxis == ImGuiAxis_Y && own->ParentNode->ChildNodes[1] == own ? own
																										  : nullptr;
	return nullptr;
}

bool IsBelowViewport(PanelId panel)
{
	return RowBelowViewport(PlaceOf(panel)) != nullptr;
}

// Under the same split from the viewport: then both are as high as that place, however it is divided.
bool IsInSameRow(const ImGuiDockNode* a, const ImGuiDockNode* b)
{
	return RowBelowViewport(a) == RowBelowViewport(b);
}

} // namespace

bool Pages::IsAway(PanelId panel) const
{
	const std::optional<WindowPage> page = PageOf(panel);
	return page && page != m_Workspace.Settings().Page && IsBelowViewport(panel);
}

void Pages::TurnTo(WindowPage page)
{
	WindowPage& now = m_Workspace.Settings().Page;
	m_Workspace.StayAwake();
	std::optional<PanelId> first;
	bool isOneOpen = false;
	for (size_t i = 0; i < s_PanelCount; i++)
	{
		const PanelId panel = static_cast<PanelId>(i);
		if (IsOn(panel, now) && page != now && IsSeen(panel))
			m_InFront[static_cast<size_t>(now)] = panel;
		if (!IsOn(panel, page))
			continue;
		isOneOpen |= m_Workspace.IsOpen[i];
		if (!first)
			first = panel;
	}
	for (size_t i = 0; i < s_PanelCount && !isOneOpen; i++)
		if (IsOn(static_cast<PanelId>(i), page))
			m_Workspace.IsOpen[i] = true;
	now = page;
	const std::optional<PanelId> last = m_InFront[static_cast<size_t>(page)];
	const PanelId front = last && m_Workspace.IsOpen[static_cast<size_t>(*last)] ? *last : *first;
	if (m_Workspace.IsOpen[static_cast<size_t>(front)])
		m_Returned = {front};
}

void Pages::Update()
{
	// Once: where the user puts them from now on is where they want them.
	if (!std::exchange(m_IsDockShared, true))
		ShareOneDock();
	MakePlaces();
	const WindowPage now = m_Workspace.Settings().Page;
	if (m_Workspace.ToFront && IsAway(*m_Workspace.ToFront))
	{
		TurnTo(*PageOf(*m_Workspace.ToFront));
		m_Returned = {*std::exchange(m_Workspace.ToFront, {})};
	}
	else if (now != WindowPage::General)
	{
		bool isOneOpen = false;
		for (size_t i = 0; i < s_PanelCount; i++)
			isOneOpen |= m_Workspace.IsOpen[i] && IsOn(static_cast<PanelId>(i), now);
		if (!isOneOpen)
			TurnTo(WindowPage::General);
	}
}

void Pages::ShareOneDock()
{
	const ImGuiDockNode* shared = nullptr;
	for (size_t i = 0; i < s_PanelCount && !shared; i++)
		if (const PanelId panel = static_cast<PanelId>(i);
			IsOn(panel, WindowPage::General) && m_Workspace.IsOpen[i] && IsBelowViewport(panel))
			shared = PlaceOf(panel);
	if (!shared)
		return;
	for (size_t i = 0; i < s_PanelCount; i++)
		if (const PanelId panel = static_cast<PanelId>(i);
			PageOf(panel).value_or(WindowPage::General) != WindowPage::General && IsBelowViewport(panel) &&
			!IsInSameRow(PlaceOf(panel), shared))
			ImGui::DockBuilderDockWindow(PanelName(TextOf(panel).Name).c_str(), shared->ID);
}

void Pages::MakePlaces()
{
	for (size_t i = 0; i < s_PanelCount; i++)
	{
		const PanelId panel = static_cast<PanelId>(i);
		const std::optional<WindowPage> page = PageOf(panel);
		const std::string name = PanelName(TextOf(panel).Name);
		if (!page || page == WindowPage::General || WindowOf(panel) ||
			ImGui::FindWindowSettingsByID(ImHashStr(name.c_str())))
			continue;
		// Where the others lie, or else in the lower half of the viewport.
		ImGuiID below = 0;
		for (size_t j = 0; j < s_PanelCount && !below; j++)
			if (const PanelId other = static_cast<PanelId>(j); PageOf(other) && IsBelowViewport(other))
				below = PlaceOf(other)->ID;
		if (!below)
		{
			const ImGuiDockNode* view = PlaceOf(PanelId::Viewport);
			if (!view || view->Windows.empty()) // It is not there itself yet.
				return;
			ImGui::DockBuilderSplitNode(view->ID, ImGuiDir_Down, 0.5f, &below, nullptr);
		}
		ImGui::DockBuilderDockWindow(name.c_str(), below);
	}
}

void Pages::DrawButtons(float& left, float top, float height)
{
	// Whoever drags something, such as a texture out of the Content Browser, gets to another page by waiting on its
	// button. Not with a panel: those are not put onto pages.
	const ImGuiPayload* dragged = ImGui::GetDragDropPayload();
	const bool canTurn = dragged && !dragged->IsDataType(IMGUI_PAYLOAD_TYPE_WINDOW);
	std::optional<WindowPage> over;
	for (const PageText& page : s_Pages)
	{
		ImGui::SetCursorScreenPos({left, top + std::floor((height - FieldHeight()) / 2)});
		if (Button(std::format("{}###page {}", page.Name, page.Name).c_str(), page.Look,
				{.IsOn = m_Workspace.Settings().Page == page.Page}, page.Note))
			TurnTo(page.Page);
		if (canTurn && ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()))
			over = page.Page;
		left = ImGui::GetItemRectMax().x + Pixels(4);
	}
	m_HeldFor = over && over == m_HeldOver ? m_HeldFor + ImGui::GetIO().DeltaTime : 0;
	m_HeldOver = over;
	if (over && m_HeldFor > s_TurnSeconds && over != m_Workspace.Settings().Page)
		TurnTo(*over);
}

} // namespace Engine::Editor::Ui
