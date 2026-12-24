#pragma once
// The mesh that a MeshRenderer shows, imported or made in the Modelling Mode, for who asks for it in every picture. The
// database reads again what nobody holds, and one that was modelled is worked out anew each time.
#include "Engine/Assets/Mesh.h"
#include "Engine/Core/Shared.h"
#include "Engine/Modelling/EditMesh.h"

namespace Engine
{

class AssetDatabase;

namespace Editor::Ui
{

class HeldMesh
{
public:
	// `made` counts if there is no `asset`. Null: there is neither, or it cannot be read.
	const Mesh* Turn(AssetDatabase& assets, AssetId asset, const Shared<EditMesh>& made);
	void Drop();

private:
	std::shared_ptr<const Mesh> m_Mesh;
	std::shared_ptr<const EditMesh> m_Source; // What it was worked out of, if it was.
};

} // namespace Editor::Ui

} // namespace Engine
