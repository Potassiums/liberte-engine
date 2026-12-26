#include "Editor/Window/Effects/EffectPictures.h"

#include "Editor/Window/InterfaceRenderer.h"
#include "Editor/Window/OwnPicture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Log.h"

namespace Engine::Editor::Ui
{

void EffectPictures::Wish(AssetId effect, double seconds, const Look& look, uvec2 size)
{
	m_IsWanted = true;
	m_Source.Effect = effect;
	m_Seconds = seconds;
	m_Look = look;
	m_Size = glm::clamp(size, uvec2(16), uvec2(2048));
}

ImTextureID EffectPictures::Now() const
{
	return m_Picture && m_Drawn == m_Source.Effect ? IdOf(m_Picture) : ImTextureID_Invalid;
}

bool EffectPictures::Prepare(Workspace& workspace)
{
	if (m_Renderer || m_IsImpossible)
		return !m_IsImpossible;
	Session& session = workspace.Edited;
	const Result<GraphicsDevice*> card = session.Card();
	if (!card) // The viewport says why.
	{
		m_IsImpossible = true;
		return false;
	}
	Result<std::unique_ptr<SceneRenderer>> renderer = SceneRenderer::Create(**card, session.Assets());
	if (!renderer)
	{
		Log::Error("Render", "There are no pictures of effects: {}", renderer.GetError().Describe());
		m_IsImpossible = true;
		return false;
	}
	m_Renderer = renderer.Take();
	m_Renderer->TakeShadersFrom(session.Shaders());
	m_Renderer->LeaveRemarksToOthers();
	m_Buffers = m_Renderer->MakeBuffers();

	m_Scene.Background.Color = vec3(0.018f, 0.02f, 0.025f);
	m_Scene.Background.Intensity = 1;
	m_Floor.Mesh = BuiltInMesh("Plane");
	RenderLight& sun = m_Scene.Lights.emplace_back();
	sun.Kind = RenderLight::LightKind::Sun;
	sun.Direction = -glm::normalize(vec3(-0.5f, 0.8f, 0.5f));
	sun.Color = vec3(0.35f);
	sun.CastsShadows = true;
	return true;
}

void EffectPictures::Draw(Workspace& workspace, nvrhi::ICommandList* commands)
{
	m_Before = nullptr;
	if (!std::exchange(m_IsWanted, false) || !Prepare(workspace))
		return;
	Session& session = workspace.Edited;
	if (m_Size != m_SizeNow)
	{
		m_Before = m_Picture;
		m_SizeNow = m_Size;
		if (!MakePicture((*session.Card())->Nvrhi(), m_Size, m_Picture, m_Target))
		{
			m_IsImpossible = true;
			return;
		}
	}
	m_Drawn = m_Source.Effect;
	// Of no world: worlds are counted from 1.
	m_Scene.Particles = {{.Id = EntityId{1}, .Component = &m_Source, .Seed = 1, .Shown = m_Seconds}};
	m_Scene.Things.clear();
	if (m_Look.HasFloor)
		m_Scene.Things.push_back(
			{.WorldFromLocal = glm::scale(mat4(1.0f), vec3(60)), .Renderer = &m_Floor, .Edited = nullptr});

	RenderView view{.Clock = m_Seconds};
	view.Eye.Rotation = glm::angleAxis(-m_Look.Yaw, vec3(0, 1, 0)) * glm::angleAxis(-m_Look.Pitch, vec3(1, 0, 0));
	view.Eye.Position = vec3(0, m_Look.Height, 0) + view.Eye.Rotation * vec3(0, 0, m_Look.Away);
	if (m_Look.HasFloor) // It is not looked at from below.
		view.Eye.Position.y = std::max(view.Eye.Position.y, 0.05f);
	view.Eye.Lens.FieldOfView = 45;
	m_Renderer->Render(commands, m_Target, m_Scene, view, *m_Buffers);
	m_Particles = m_Renderer->Statistics().Particles;
}

} // namespace Engine::Editor::Ui
