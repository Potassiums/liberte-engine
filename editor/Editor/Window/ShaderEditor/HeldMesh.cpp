#include "Editor/Window/ShaderEditor/HeldMesh.h"

#include "Engine/Assets/AssetDatabase.h"

namespace Engine::Editor::Ui
{

const Mesh* HeldMesh::Turn(AssetDatabase& assets, AssetId asset, const Shared<EditMesh>& made)
{
	if (asset)
	{
		const Result<std::shared_ptr<const Mesh>> loaded = assets.Load<Mesh>(asset);
		m_Mesh = loaded ? *loaded : nullptr;
		m_Source = nullptr;
	}
	else if (made->IsEmpty())
		Drop();
	else if (m_Source != made.Pointer())
	{
		m_Mesh = std::make_shared<const Mesh>(ToMesh(*made));
		m_Source = made.Pointer();
	}
	return m_Mesh.get();
}

void HeldMesh::Drop()
{
	m_Mesh = nullptr;
	m_Source = nullptr;
}

} // namespace Engine::Editor::Ui
