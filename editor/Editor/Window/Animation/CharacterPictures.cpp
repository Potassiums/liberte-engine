#include "Editor/Window/Animation/CharacterPictures.h"

#include "Editor/Modelling/Forms.h"
#include "Editor/Window/InterfaceRenderer.h"
#include "Editor/Window/OwnPicture.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Assets/Model.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/PlaceModel.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_FieldOfView = 26;
constexpr float s_FloorSide = 40; // For a character of about a metre or two; more for a giant.

Bounds BoundsOf(const Skeleton& bones) // As it rests.
{
	Bounds box;
	std::vector<mat4> places;
	for (const SkeletonJoint& bone : bones.Joints)
	{
		const mat4 own = ToMatrix(bone.Rest);
		places.push_back(bone.Parent < 0 ? own : MultiplyPlaces(places[static_cast<size_t>(bone.Parent)], own));
		box.Add(vec3(places.back()[3]));
	}
	return box;
}

} // namespace

ImTextureID CharacterPictures::Wish(
	Shot shot, const AnimationDesk& desk, std::vector<mat4> places, const Look& look, uvec2 size)
{
	Picture& picture = m_Pictures[static_cast<size_t>(shot)];
	if (!desk.Bones() || desk.Bones()->Joints.empty() || size.x < 8 || size.y < 8)
		return ImTextureID_Invalid;
	picture.Object = desk.Object();
	picture.Model = desk.ShownModel();
	picture.Bones = desk.Bones();
	picture.Places = std::move(places);

	const Bounds box = BoundsOf(*picture.Bones);
	const float radius = std::max(glm::length(box.HalfSize()), 0.01f) * 1.12f; // Joints end before the skin does.
	const float reach = radius * look.Away / std::tan(glm::radians(s_FieldOfView) / 2),
				aspect = float(size.x) / float(size.y);
	RenderCamera& eye = picture.Eye;
	eye.Rotation = glm::angleAxis(-look.Yaw, vec3(0, 1, 0)) * glm::angleAxis(-look.Pitch, vec3(1, 0, 0));
	eye.Position = box.Center() + eye.Rotation * vec3(look.Shift * 2.0f * radius * look.Away, reach);
	eye.Lens.FieldOfView = s_FieldOfView;
	eye.Lens.Near = std::max(reach - radius * 4, radius * 0.02f);
	picture.Radius = radius;
	picture.ClipFromModel = ProjectionMatrix(eye.Lens, aspect, 0) * ViewMatrix(eye);

	picture.IsWanted = m_Workspace.Frame.HasCard && Prepare();
	if (!picture.IsWanted)
		return ImTextureID_Invalid;
	const uvec2 pixels = glm::min(size, uvec2(2048));
	if (!picture.Texture || picture.Size != pixels)
	{
		picture.Before = picture.Texture;
		nvrhi::IDevice* device = (*m_Workspace.Edited.Card())->Nvrhi();
		if (!MakePicture(device, pixels, picture.Texture, picture.Target))
		{
			m_IsImpossible = true;
			return ImTextureID_Invalid;
		}
		picture.Size = pixels;
	}
	if (!picture.Buffers)
		picture.Buffers = m_Renderer->MakeBuffers();
	return IdOf(picture.Texture);
}

std::optional<vec2> CharacterPictures::PlaceOf(Shot shot, vec3 inModel) const
{
	const vec4 clip = m_Pictures[static_cast<size_t>(shot)].ClipFromModel * vec4(inModel, 1);
	if (clip.w <= 0)
		return {};
	return vec2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
}

bool CharacterPictures::Prepare()
{
	if (m_Renderer || m_IsImpossible)
		return !m_IsImpossible;
	Session& session = m_Workspace.Edited;
	const Result<GraphicsDevice*> card = session.Card();
	if (!card) // The viewport says why.
	{
		m_IsImpossible = true;
		return false;
	}
	Result<std::unique_ptr<SceneRenderer>> renderer = SceneRenderer::Create(**card, session.Assets());
	if (!renderer)
	{
		Log::Error("Animation", "There are no pictures of characters: {}", renderer.GetError().Describe());
		m_IsImpossible = true;
		return false;
	}
	m_Renderer = renderer.Take();
	m_Renderer->TakeShadersFrom(session.Shaders());
	m_Renderer->LeaveRemarksToOthers();
	m_Scene.Surroundings = MakeRoom();
	m_Floor.CastsShadows = false;
	std::vector<double> measures = Modelling::StandardOf(Modelling::Form::Rectangle);
	measures[0] = measures[1] = s_FloorSide;
	m_FloorShape.Content = Modelling::Make(Modelling::Form::Rectangle, measures);
	m_Wall.Color = vec4(vec3(0.03f), 1);
	m_Wall.Layer = -1; // Behind what can be seen through.
	return true;
}

// The character alone: what is drawn below the entity, each thing with its place in the model.
void CharacterPictures::Gather(const Picture& picture)
{
	Session& session = m_Workspace.Edited;
	m_Scene.Things.clear();
	m_Scene.Characters.clear();
	const World* world = &session.Shown();
	Entity character = picture.Object ? world->Find(picture.Object) : Entity::None;
	if (character == Entity::None && picture.Model)
	{
		if (!m_Placed || m_PlacedModel != picture.Model || m_PlacedOf != session.Assets().Revision())
		{
			m_Placed = std::make_unique<World>(session.Scene().Registry());
			m_PlacedModel = picture.Model;
			m_PlacedOf = session.Assets().Revision();
			if (const auto model = session.Assets().Load<Model>(picture.Model))
				PlaceModel(*m_Placed, **model, "Character");
		}
		world = m_Placed.get();
		const std::vector<Entity>& roots = world->ChildrenOf(Entity::None);
		character = roots.empty() ? Entity::None : roots.front();
	}
	if (character == Entity::None)
		return;
	m_Scene.Characters.push_back({.Joints = picture.Bones, .Places = picture.Places});
	std::unordered_map<Entity, mat4> places;
	for (const Entity entity : world->InOrder(character))
	{
		mat4 place(1.0f);
		if (entity != character)
		{
			const JointAttachment* attached = world->TryGet<JointAttachment>(entity);
			const bool isOnIt = attached && (!attached->Target || world->Find(attached->Target) == character);
			const int joint = isOnIt ? session.Animations().JointOf(*world, entity, *picture.Bones) : -1;
			const Transform* transform = world->TryGet<Transform>(entity);
			const mat4& parent = places.at(world->ParentOf(entity));
			place = transform ? MultiplyPlaces(parent, LocalMatrix(*transform)) : parent;
			if (joint >= 0 && attached->SkipRotation)
				place[3] = picture.Places[static_cast<size_t>(joint)][3];
			else if (joint >= 0)
				place = picture.Places[static_cast<size_t>(joint)];
		}
		places[entity] = place;
		const MeshRenderer* renderer = world->TryGet<MeshRenderer>(entity);
		const EditableMesh* edited = renderer && !renderer->Mesh ? world->TryGet<EditableMesh>(entity) : nullptr;
		if (renderer && (renderer->Mesh || (edited && !edited->Content->IsEmpty())))
			m_Scene.Things.push_back(
				{.Source = entity, .WorldFromLocal = place, .Renderer = renderer, .Edited = edited, .Character = 0});
	}
}

void CharacterPictures::Draw(nvrhi::ICommandList* commands)
{
	for (Picture& picture : m_Pictures)
	{
		picture.Before = nullptr;
		if (!std::exchange(picture.IsWanted, false) || !m_Renderer)
			continue;
		Gather(picture);
		const float radius = picture.Radius;
		const quat yaw = glm::angleAxis(
			std::atan2(picture.Eye.Position.x, picture.Eye.Position.z), vec3(0, 1, 0)); // The light goes with the eye.
		const float unit = std::pow(10.0f, std::round(std::log10(radius))), farAway = unit * s_FloorSide * 3;
		m_Scene.Things.push_back({.WorldFromLocal = glm::scale(mat4(1.0f), vec3(unit)),
			.Renderer = &m_Floor,
			.Edited = &m_FloorShape,
			.Order = 1});
		m_Scene.Flats = {
			{.WorldFromLocal = glm::translate(mat4(1.0f), picture.Eye.Position) * glm::mat4_cast(picture.Eye.Rotation) *
							   glm::translate(mat4(1.0f), vec3(0, 0, -farAway)) *
							   glm::scale(mat4(1.0f), vec3(farAway * 3)),
				.Sprite = &m_Wall}};
		m_Scene.Background.IsVisible = false;
		m_Scene.Background.Turn = -glm::degrees(std::atan2(picture.Eye.Position.x, picture.Eye.Position.z));
		m_Scene.Effects.Occlusion = 0.7f;
		RenderLight sun;
		sun.Kind = RenderLight::LightKind::Sun;
		sun.Direction = yaw * -glm::normalize(vec3(-0.55f, 0.95f, 0.62f));
		sun.Color = vec3(2.4f, 2.35f, 2.25f);
		sun.CastsShadows = true;
		sun.ShadowSoftness = 1;
		sun.ShadowDistance = radius * 12;
		m_Scene.Lights = {sun};
		m_Renderer->Render(
			commands, picture.Target, m_Scene, {.Eye = picture.Eye, .Clock = ImGui::GetTime()}, *picture.Buffers);
	}
}

} // namespace Engine::Editor::Ui
