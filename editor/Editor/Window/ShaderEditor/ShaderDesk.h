#pragma once
// What the Shader Editor works on: the material or the shader that was clicked last, and its nodes. They are a copy
// that runs ahead of the asset while something is dragged. Whatever was done to it, Commit finds out what became
// different and has the commands of the session do the same to the asset.
#include "Editor/ShaderGraph/NodeShape.h"
#include "Editor/Window/ShaderEditor/HeldMesh.h"
#include "Editor/Window/Workspace.h"
#include "Engine/ShaderGraph/ShaderNodes.h"

#include <unordered_map>

namespace Engine::Editor::Ui
{

struct NodeEnd // Where a wire ends, or the body of a node.
{
	uint32_t Node = 0;            // 0: nowhere.
	std::optional<size_t> Socket; // None: the node itself.
	bool IsOutput = false;
	bool operator==(const NodeEnd&) const = default;
	explicit operator bool() const { return Node != 0; }
};

class ShaderDesk
{
public:
	struct View // Of one shader, kept while others are shown.
	{
		ImVec2 Corner{}; // Of the paper, in the upper left corner of the canvas.
		float Zoom = 1;
		bool IsFramed = false;
		std::vector<uint32_t> Picked;
		uint32_t Active = 0;         // The one of them that was clicked last.
		std::vector<uint32_t> Order; // The last one lies on top.
	};

	explicit ShaderDesk(Workspace& workspace)
		: m_Workspace(workspace)
	{
	}

	// --- what is shown ---

	void Follow(); // To what was selected, unless it is pinned; and to what somebody else changed.
	void TurnTo(AssetId material);
	const std::vector<AssetId>& Materials() const { return m_Materials; } // Of the entity, or the one that was clicked.
	EntityId Object() const { return m_Object; }                          // Null: it was no entity.
	AssetId Material() const { return m_Material; }                       // Null: the shader itself was clicked.
	AssetId Shader() const { return m_Shader; }
	std::string NameOf(AssetId asset) const;
	bool HasNodes() const { return m_Loaded != nullptr; }
	// Another number whenever the nodes became others without the panel having done it.
	uint64_t Revision() const { return m_Revision; }
	bool IsPinned = false;

	// A new shader for a material without one, with nodes that look like it. One that is part of a model's file is
	// first copied for the entity.
	void UseNodes();

	// --- the nodes ---

	ShaderGraph Graph;
	View& Now() { return m_Views[m_Shader]; }
	bool IsPicked(uint32_t node) { return std::ranges::find(Now().Picked, node) != Now().Picked.end(); }
	// 0: none. `isMore`: beside those that are picked, or no longer.
	void Pick(uint32_t node, bool isMore = false);
	void PickAll();
	void PickOthers();
	void PickAlong(bool isForward); // All that the wires lead to, or come from.
	void Raise(uint32_t node);
	const ShaderSocket& SocketOf(const NodeEnd& end) const;
	// Whether this can be done to anything that is picked: the Output cannot be copied, muted or taken away.
	bool CanPickedBeCopied() const;

	// Puts one there; `end` is what it is for, if a wire was let go in the open.
	uint32_t Add(ShaderNodeKind kind, vec2 position, const NodeEnd& end = {}, AssetId image = {});
	void DuplicatePicked(); // Not committed yet: the copies hang on the pointer first.
	void RemovePicked(bool joinsWires);
	void CopyPicked() const; // To the clipboard, as text.
	bool CanPaste() const;
	void Paste(vec2 position);
	// Of all that are picked, to what the active one is not.
	void Turn(const char* verb, bool ShaderNode::* flag);
	bool IsOn(bool ShaderNode::* flag) const;               // Of the one that decides about Turn.
	void PutBetween(uint32_t node, const ShaderWire& wire); // And moves what comes after it out of the way.
	bool Connect(const NodeEnd& output, const NodeEnd& input, const std::optional<ShaderWire>& instead);

	// Has the commands do what was done to the nodes, as one step. `isDone`: false while something is still dragged;
	// all of a drag is one step as well. False: it could not be done, was said and is taken back.
	bool Commit(const std::string& label, bool isDone = true);
	void TakeBack();

private:
	struct Subject
	{
		std::vector<AssetId> Materials;
		AssetId Shader;
		EntityId Object;
	};
	Subject Clicked();
	void Load();
	void Take(std::shared_ptr<const ShaderGraph> graph);
	const ShaderNode* LeadOf(bool ShaderNode::* flag) const;
	std::string FreePath(const std::string& folder, const std::string& name, const char* ending) const;

	Workspace& m_Workspace;
	std::vector<AssetId> m_Materials;
	EntityId m_Object;
	AssetId m_Material;
	AssetId m_Shader;
	AssetId m_LastAsset; // What was clicked when it was looked the last time.
	EntityId m_LastObject;
	std::shared_ptr<const ShaderGraph> m_Loaded; // The asset as Graph began, or as it was committed.
	// Only held, because all of it is asked for in every picture, and the database reads again what nobody holds.
	HeldMesh m_ClickedMesh;
	std::shared_ptr<const Engine::Material> m_ShownMaterial;
	std::unordered_map<AssetId, View> m_Views;
	uint64_t m_Revision = 1;
	bool m_IsDragging = false; // Something was committed that is not done.
};

} // namespace Engine::Editor::Ui
