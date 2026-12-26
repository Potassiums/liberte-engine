#pragma once
// What the Shader Editor shows of a shader as pictures: the material on a body, and what comes out of single nodes.
// They are drawn between two pictures of the window, and only when there is something new to see.
#include "Editor/ShaderGraph/NodeShaders.h"
#include "Editor/Window/ShaderEditor/HeldMesh.h"
#include "Editor/Window/Workspace.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Render/SceneRenderer.h"

#include <imgui.h>

namespace Engine::Editor::Ui
{

class ShaderPictures
{
public:
	enum class Body : uint8_t
	{
		Sphere,
		Cube,
		Plane,
		Model, // The mesh of the entity.
	};
	struct Look
	{
		Body On = Body::Sphere;
		float Yaw = 0.5f, Pitch = 0.25f, Away = 1; // Of the body.
		bool HasMainLight = true, HasSideLight = true;
		bool operator==(const Look&) const = default;
	};
	struct Cut // Out of a texture that has many of them.
	{
		ImTextureID Texture = 0;
		ImVec2 Low, High;
	};

	// While the interface is made: what of it can be seen. It is there one picture later, or when it is compiled.
	// Either of them may be none; without a graph there is nothing to be seen.
	void BeginWishes(AssetId material, AssetId shader, std::shared_ptr<const ShaderGraph> graph);
	// `own` and what was modelled for it: for Body::Model. Either may be none.
	void WishPreview(const MeshRenderer* own, const EditableMesh* made, const Look& look, uint32_t size);
	void WishNode(uint32_t node) { m_Wish.Nodes.push_back(node); }

	ImTextureID Preview() const;                    // ImTextureID_Invalid: not yet.
	std::optional<Cut> OfNode(uint32_t node) const; // None: not yet,
	bool HasFailed(uint32_t node) const;            // or never.

	void Draw(Workspace& workspace, nvrhi::ICommandList* commands);
	// There is more to come, or it moves.
	bool IsBusy() const { return m_IsBusy; }

private:
	struct Wish
	{
		AssetId Material, Shader;
		std::shared_ptr<const ShaderGraph> Graph;
		std::vector<uint32_t> Nodes;
		uint32_t Size = 0; // Of the preview. 0: it is not seen.
		Look On;
		AssetId Mesh;
		Shared<EditMesh> Made; // Counts if there is no Mesh.
		std::vector<AssetId> Materials;
		bool operator==(const Wish&) const = default;
		bool IsOfSame(const Wish& other) const { return Material == other.Material && Shader == other.Shader; }
	};
	struct NodeOnCard
	{
		uint32_t Node = 0; // 0: this place is free.
		WrittenShader Written;
		bool IsDrawn = false;
		bool HasFailed = false;
	};
	static constexpr uint32_t s_PlaceSize = 256, s_PlacesAcross = 8;

	bool Prepare(Workspace& workspace);
	void DrawPreview(Workspace& workspace, nvrhi::ICommandList* commands);
	void DrawNodes(nvrhi::ICommandList* commands);
	void PutUpWall(const RenderCamera& eye, float farAway);

	Wish m_Wish, m_Drawn;
	bool m_IsWanted = false;
	bool m_IsBusy = false;
	bool m_IsImpossible = false; // There is no card, or not enough of it.
	uint64_t m_AssetsThen = 0, m_ShadersThen = 0;
	double m_Clock = 0;

	std::unique_ptr<SceneRenderer>
		m_Renderer; // Of its own: another one would have to make its sky anew in each picture.
	std::shared_ptr<ViewBuffers> m_Buffers;
	nvrhi::TextureHandle m_Preview;
	nvrhi::TextureHandle m_Before; // What the interface may still show in this picture.
	nvrhi::FramebufferHandle m_PreviewTarget;
	uint32_t m_PreviewSize = 0;
	bool m_PreviewMoves = false;
	bool m_HasNewNodes = false; // Compiled, but not drawn yet.
	RenderScene m_Scene;
	MeshRenderer m_Shown;
	EditableMesh m_ShownMade;
	HeldMesh m_Model; // For Body::Model.
	SpriteRenderer m_WallGround;
	TileMap m_WallSquares;

	NodeShaders m_Shaders;
	std::vector<NodeOnCard> m_Places;
	std::shared_ptr<const ShaderGraph> m_Graph; // What was written of the nodes is of this.
	Wish m_GraphOf;
	nvrhi::TextureHandle m_Atlas;
	nvrhi::FramebufferHandle m_AtlasTarget;
};

} // namespace Engine::Editor::Ui
