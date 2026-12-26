#include "Editor/Window/Interface.h"

#include "Editor/Window/Theme.h"
#include "Engine/Core/Log.h"

#include <imgui_internal.h>

#include <format>

namespace Engine::Editor::Ui
{

Interface::Interface()
	: m_Context(ImGui::CreateContext())
{
	MakeCurrent(); // CreateContext leaves another one that there may be.
	ImGuiIO& io = ImGui::GetIO();
	io.IniFilename = nullptr; // The layout is kept with the editor's other settings.
	io.LogFilename = nullptr;
	io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
	io.ConfigWindowsMoveFromTitleBarOnly = true;
	io.ConfigDragClickToInputText = false;
	io.ConfigErrorRecoveryEnableTooltip = false;
	io.ConfigDebugHighlightIdConflicts = false;
	m_Context->ErrorCallback = &Interface::Tell;
	m_Context->ErrorCallbackUserData = this;
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
	AddFonts();
}

Interface::~Interface()
{
	MakeCurrent();
	for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
	{
		texture->SetTexID(ImTextureID_Invalid);
		texture->SetStatus(ImTextureStatus_Destroyed);
	}
	ImGui::DestroyContext(m_Context);
}

void Interface::Tell(ImGuiContext* context, void* self, const char* what)
{
	static_cast<Interface*>(self)->Tell(context->CurrentWindow, what);
}

void Interface::Tell(const ImGuiWindow* window, const std::string& what)
{
	const std::string mistake = std::format("'{}': {}", window ? window->Name : "no window", what);
	if (m_Mistakes.insert(mistake).second)
		Log::Warning("Editor", "A part of the window is not put together well. {}", mistake);
}

void Interface::Begin(float scale)
{
	MakeCurrent();
	if (scale != m_Scale)
	{
		m_Scale = scale;
		ApplyTheme(scale);
	}
	m_Items.Clear();
	ImGui::NewFrame();
}

void Interface::End()
{
	// Of two things with one id only the first can be pressed.
	if (m_Context->HoveredIdPreviousFrameItemCount > 1)
		Tell(m_Context->HoveredWindow, "Several things under the mouse have the same id");
	ImGui::Render();
}

const ImDrawData& Interface::Picture() const
{
	MakeCurrent();
	return *ImGui::GetDrawData();
}

void Interface::SkipDrawing()
{
	MakeCurrent();
	for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
		if (texture->Status == ImTextureStatus_WantDestroy)
		{
			texture->SetTexID(ImTextureID_Invalid);
			texture->SetStatus(ImTextureStatus_Destroyed);
		}
		else if (texture->Status != ImTextureStatus_Destroyed)
		{
			texture->SetTexID(static_cast<ImTextureID>(texture->UniqueID) + 1);
			texture->SetStatus(ImTextureStatus_OK);
		}
}

ItemBook& Interface::NameItems()
{
	m_Items.Attach(*m_Context);
	return m_Items;
}

} // namespace Engine::Editor::Ui
