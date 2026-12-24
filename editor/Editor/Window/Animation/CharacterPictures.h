#pragma once
// The character as the panels of the Animation page show it: in a pose that one of them says, on a plain floor. Each
// panel has a picture of its own, all of them made by one renderer.
#include "Editor/Window/Animation/AnimationDesk.h"
#include "Engine/Math/Bounds.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Render/SceneRenderer.h"

#include <imgui.h>

namespace Engine::Editor::Ui
{

class CharacterPictures
{
public:
	enum class Shot : uint8_t
	{
		Timeline,
		Graph,
		States,
		Count
	};
	struct Look
	{
		float Yaw = 0.5f, Pitch = 0.1f, Away = 1; // Around the character.
		vec2 Shift{0.0f};                         // Of what is in the middle, by heights of the picture.
	};

	explicit CharacterPictures(Workspace& workspace)
		: m_Workspace(workspace)
	{
	}

	// While the interface is made: what is to be seen. It is drawn before the interface that shows it. `places`: of
	// the joints, in the model. ImTextureID_Invalid: there is no picture.
	ImTextureID Wish(Shot shot, const AnimationDesk& desk, std::vector<mat4> places, const Look& look, uvec2 size);
	// Where a point of the model is in the picture that was wished for, 0 to 1 from the upper left corner. None: it is
	// behind the eye.
	std::optional<vec2> PlaceOf(Shot shot, vec3 inModel) const;
	void Draw(nvrhi::ICommandList* commands);

private:
	struct Picture
	{
		bool IsWanted = false;
		EntityId Object;
		AssetId Model;
		std::shared_ptr<const Skeleton> Bones;
		std::vector<mat4> Places;
		RenderCamera Eye;
		mat4 ClipFromModel{1.0f};
		float Radius = 1;
		uvec2 Size{0};
		std::shared_ptr<ViewBuffers> Buffers;
		nvrhi::TextureHandle Texture;
		nvrhi::TextureHandle Before; // What the interface may still show in this picture.
		nvrhi::FramebufferHandle Target;
	};
	bool Prepare();
	void Gather(const Picture& picture);

	Workspace& m_Workspace;
	std::array<Picture, static_cast<size_t>(Shot::Count)> m_Pictures;
	std::unique_ptr<SceneRenderer> m_Renderer;
	bool m_IsImpossible = false; // There is no card, or not enough of it.
	RenderScene m_Scene;
	MeshRenderer m_Floor;
	EditableMesh m_FloorShape;
	SpriteRenderer m_Wall;           // Behind everything.
	std::unique_ptr<World> m_Placed; // A model that stands in no scene.
	AssetId m_PlacedModel;
	uint64_t m_PlacedOf = 0;
};

} // namespace Engine::Editor::Ui
