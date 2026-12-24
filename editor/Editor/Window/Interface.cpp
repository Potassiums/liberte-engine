#include "Editor/Window/Interface.h"

#include "Editor/Window/Theme.h"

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
