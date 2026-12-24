#include "Editor/Window/ShaderEditor/ShaderPictures.h"

#include "Editor/Window/InterfaceRenderer.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/NodePictures.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_FieldOfView = 28;

// A photographer's room: a large soft light above, a narrow one at the right, dark walls.
std::shared_ptr<const Texture> MakeRoom()
{
	const auto edge = [](float value, float at, float softness)
	{ return std::clamp((value - at) / softness + 0.5f, 0.0f, 1.0f); };
	const auto room = std::make_shared<Texture>();
	room->Light = HdrImage(512, 256);
	for (uint32_t y = 0; y < room->Light.Height; y++)
		for (uint32_t x = 0; x < room->Light.Width; x++)
		{
			constexpr float pi = std::numbers::pi_v<float>;
			const float around = (float(x) + 0.5f) / float(room->Light.Width) * 2 * pi - pi,
						down = (float(y) + 0.5f) / float(room->Light.Height) * pi;
			const vec3 to(std::sin(around) * std::sin(down), std::cos(down), -std::cos(around) * std::sin(down));
			float light = 0.1f + 0.16f * (to.y * 0.5f + 0.5f);
			if (to.y > 0.05f)
				light += 2.6f * edge(0.62f - std::abs(to.x / to.y + 0.35f), 0, 0.12f) *
						 edge(0.5f - std::abs(to.z / to.y - 0.55f), 0, 0.12f);
			if (to.x > 0.05f)
				light += 1.1f * edge(0.16f - std::abs(to.z / to.x - 0.35f), 0, 0.06f) *
						 edge(0.9f - std::abs(to.y / to.x), 0, 0.1f);
			const float color[] = {light, light, light * 1.03f};
			std::ranges::copy(color, room->Light.Pixels.begin() + std::ptrdiff_t(y * room->Light.Width + x) * 3);
		}
	return room;
}

} // namespace

// --- while the interface is made ---

void ShaderPictures::BeginWishes(AssetId material, AssetId shader)
{
	m_Wish = {.Material = material, .Shader = shader};
	m_IsWanted = static_cast<bool>(shader);
}

void ShaderPictures::WishPreview(const MeshRenderer* own, const EditableMesh* made, const Look& look, uint32_t size)
{
	m_Wish.Size = std::clamp(size, 16u, 1024u);
	m_Wish.On = look;
	if (look.On != Body::Model || !own)
		return;
	m_Wish.Mesh = own->Mesh;
	if (!own->Mesh && made)
		m_Wish.Made = made->Content;
	m_Wish.Materials = own->Materials;
}

ImTextureID ShaderPictures::Preview() const
{
	return m_Preview && m_Drawn.Shader == m_Wish.Shader ? IdOf(m_Preview) : ImTextureID_Invalid;
}

std::optional<ShaderPictures::Cut> ShaderPictures::OfNode(uint32_t node) const
{
	const auto place = std::ranges::find(m_Places, node, &NodeOnCard::Node);
	if (m_GraphOf != m_Wish.Shader || place == m_Places.end() || !place->IsDrawn)
		return {};
	const uint32_t index = static_cast<uint32_t>(place - m_Places.begin());
	constexpr float all = s_PlacesAcross;
	// Half a pixel in, so that nothing of the neighbours is mixed in.
	constexpr float in = 0.5f / float(s_PlaceSize);
	const ImVec2 low(float(index % s_PlacesAcross), float(index / s_PlacesAcross));
	return Cut{
		IdOf(m_Atlas), {(low.x + in) / all, (low.y + in) / all}, {(low.x + 1 - in) / all, (low.y + 1 - in) / all}};
}

bool ShaderPictures::HasFailed(uint32_t node) const
{
	const auto place = std::ranges::find(m_Places, node, &NodeOnCard::Node);
	return m_IsImpossible || (place != m_Places.end() && place->HasFailed);
}

// --- between two pictures of it ---

bool ShaderPictures::PrepareTarget(
	nvrhi::IDevice* device, uvec2 size, nvrhi::TextureHandle& texture, nvrhi::FramebufferHandle& target)
{
	// In the screen's numbers, as the interface that shows it.
	texture = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("ShaderPictures")
			.setWidth(size.x)
			.setHeight(size.y)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	if (!texture)
		return false;
	target = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(texture));
	return true;
}

bool ShaderPictures::Prepare(Workspace& workspace)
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
	if (!renderer || !PrepareTarget((*card)->Nvrhi(), uvec2(s_PlaceSize * s_PlacesAcross), m_Atlas, m_AtlasTarget))
	{
		Log::Error("Shader", "There are no pictures of shaders: {}",
			renderer ? "the graphics card has no memory left" : renderer.GetError().Describe());
		m_IsImpossible = true;
		return false;
	}
	m_Renderer = renderer.Take();
	m_Renderer->TakeShadersFrom(session.Shaders());
	m_Renderer->LeaveRemarksToOthers();
	m_Buffers = m_Renderer->MakeBuffers();
	m_Places.resize(size_t(s_PlacesAcross) * s_PlacesAcross);

	m_Scene.Surroundings = MakeRoom();
	m_Scene.Background.IsVisible = false;
	m_Scene.Effects.Occlusion = 0;
	m_WallGround.Color = vec4(vec3(0.03f), 1);
	m_WallGround.Size = vec2(1);
	m_WallGround.Layer = m_WallSquares.Layer = -1; // Behind what can be seen through.
	m_WallSquares.Color = vec4(vec3(0.052f), 1);
	m_WallSquares.CellSize = vec2(1);
	for (int y = -8; y < 8; y++)
		for (int x = -8; x < 8; x++)
			if ((x + y) % 2 == 0)
				m_WallSquares.Put({x, y}, 0);
	return true;
}

void ShaderPictures::Draw(Workspace& workspace, nvrhi::ICommandList* commands)
{
	m_Before = nullptr;
	if (!std::exchange(m_IsWanted, false) || !Prepare(workspace))
	{
		m_IsBusy = false;
		return;
	}
	Session& session = workspace.Edited;
	const bool isNews = m_AssetsThen != session.Assets().Revision() || m_ShadersThen != session.Shaders().Revision(),
			   movesNodes = std::ranges::any_of(
				   m_Places, [](const NodeOnCard& place) { return place.Node != 0 && place.Written.HasMotion; }),
			   isMaking = m_Shaders.IsBusy() || m_HasNewNodes, isOther = isNews || m_Wish != m_Drawn;
	m_AssetsThen = session.Assets().Revision();
	m_ShadersThen = session.Shaders().Revision();
	m_Clock = ImGui::GetTime();
	if (m_Wish.Size == 0)
		m_PreviewMoves = false;
	else if (isOther || m_PreviewMoves)
		DrawPreview(workspace, commands);
	if (isOther || isMaking || movesNodes)
		DrawNodes(workspace, commands);
	m_Drawn = m_Wish;
	m_IsBusy = isOther || m_Shaders.IsBusy() || m_HasNewNodes || movesNodes || m_PreviewMoves;
}

// A checkered wall, square to the eye and as large as the picture, by which one sees what can be seen through.
void ShaderPictures::PutUpWall(const RenderCamera& eye, float farAway)
{
	const float side = 2.1f * farAway * std::tan(glm::radians(s_FieldOfView) / 2);
	const auto place = [&](float away, float size)
	{
		return glm::translate(mat4(1.0f), eye.Position) * glm::mat4_cast(eye.Rotation) *
			   glm::translate(mat4(1.0f), vec3(0, 0, -away)) * glm::scale(mat4(1.0f), vec3(size));
	};
	m_Scene.Flats = {{.WorldFromLocal = place(farAway * 1.01f, side * 1.1f), .Sprite = &m_WallGround},
		{.WorldFromLocal = place(farAway, side / 14), .Map = &m_WallSquares, .Order = 1}};
}

void ShaderPictures::DrawPreview(Workspace& workspace, nvrhi::ICommandList* commands)
{
	Session& session = workspace.Edited;
	const Look& look = m_Wish.On;
	const uint32_t pixels = m_Wish.Size * 2; // It is shown half as large, which smooths what is inside of surfaces too.
	if (pixels != m_PreviewSize)
	{
		m_Before = m_Preview;
		m_PreviewSize = pixels;
		if (!PrepareTarget((*session.Card())->Nvrhi(), uvec2(pixels), m_Preview, m_PreviewTarget))
		{
			m_IsImpossible = true;
			return;
		}
	}

	m_Shown = {};
	vec3 middle(0);
	float size = 0.5f, room = 1.28f; // Half as large as the body, and how much more is to be seen.
	mat4 place(1.0f);
	switch (look.On)
	{
	case Body::Sphere:
		m_Shown.Mesh = BuiltInMesh("Sphere");
		break;
	case Body::Cube:
		m_Shown.Mesh = BuiltInMesh("Cube");
		place = glm::scale(place, vec3(0.75f));
		break;
	case Body::Plane: // Upright, and seen from straight ahead unless it was turned.
		m_Shown.Mesh = BuiltInMesh("Plane");
		place = glm::rotate(place, glm::radians(90.0f), vec3(1, 0, 0));
		break;
	case Body::Model:
		m_Shown.Mesh = m_Wish.Mesh;
		m_Shown.Materials = m_Wish.Materials;
		m_ShownMade.Content = m_Wish.Made;
		if (const Mesh* mesh = m_Model.Turn(session.Assets(), m_Wish.Mesh, m_Wish.Made); mesh && !mesh->Box.IsEmpty())
		{
			middle = mesh->Box.Center();
			size = std::max(glm::length(mesh->Box.HalfSize()), 0.001f);
			room = 1.02f;
		}
		break;
	}
	if (look.On != Body::Model)
	{
		m_Shown.Materials = {m_Wish.Material ? m_Wish.Material : m_Wish.Shader};
		m_ShownMade = {};
		m_Model.Drop();
	}

	// The eye goes round the body, and the lights and the room with it: so it looks as if the body was turned, but what
	// depends on where something is in the world stays where it is on the body.
	const Look plain;
	const bool isPlane = look.On == Body::Plane;
	const float yaw = look.Yaw - (isPlane ? plain.Yaw : 0), pitch = look.Pitch - (isPlane ? plain.Pitch : 0),
				reach = room * size * look.Away / std::tan(glm::radians(s_FieldOfView) / 2);
	const quat around = glm::angleAxis(-yaw, vec3(0, 1, 0));
	RenderView view{.Clock = m_Clock};
	view.Eye.Rotation = around * glm::angleAxis(-pitch, vec3(1, 0, 0));
	view.Eye.Position = middle + view.Eye.Rotation * vec3(0, 0, reach);
	view.Eye.Lens.FieldOfView = s_FieldOfView;
	view.Eye.Lens.Near = std::max(reach - size * 1.8f, size * 0.02f);

	m_Scene.Things = {{.WorldFromLocal = place,
		.Renderer = &m_Shown,
		.Edited = m_ShownMade.Content->IsEmpty() ? nullptr : &m_ShownMade}};
	m_Scene.Background.Turn = glm::degrees(-yaw);
	m_Scene.Lights.clear();
	if (look.HasMainLight)
	{
		RenderLight& light = m_Scene.Lights.emplace_back();
		light.Kind = RenderLight::LightKind::Sun;
		light.Direction = around * -glm::normalize(vec3(-0.55f, 0.75f, 0.62f));
		light.Color = vec3(2.4f, 2.35f, 2.2f);
	}
	if (look.HasSideLight)
	{
		RenderLight& light = m_Scene.Lights.emplace_back();
		light.Kind = RenderLight::LightKind::Point;
		light.Position = middle + around * vec3(2.2f, 0.4f, -0.4f) * size;
		light.Range = size * 12;
		light.Color = vec3(2.6f, 3.1f, 4.3f) * size * size; // As bright on a large body as on a small one.
	}
	PutUpWall(view.Eye, reach + size * 4);
	m_Renderer->Render(commands, m_PreviewTarget, m_Scene, view, *m_Buffers);
	m_PreviewMoves = m_Renderer->Statistics().HasMotion;
}

void ShaderPictures::DrawNodes(Workspace& workspace, nvrhi::ICommandList* commands)
{
	const Result<std::shared_ptr<const ShaderGraph>> graph = workspace.Edited.Assets().Load<ShaderGraph>(m_Wish.Shader);
	const bool isOtherGraph = m_GraphOf != m_Wish.Shader || !graph || *graph != m_Graph;
	const bool isOtherShader = m_GraphOf != m_Wish.Shader;
	m_GraphOf = m_Wish.Shader;
	m_Graph = graph ? *graph : nullptr;

	// Each keeps its place for as long as it is seen: the interface may show the last picture once more.
	for (NodeOnCard& place : m_Places)
		if (isOtherShader || !m_Graph || !m_Graph->Find(place.Node) ||
			std::ranges::find(m_Wish.Nodes, place.Node) == m_Wish.Nodes.end())
			place = {};
	std::vector<NodePicture> pictures;
	for (const uint32_t id : m_Wish.Nodes)
	{
		if (!m_Graph || !m_Graph->Find(id)) // It is only on the canvas yet.
			continue;
		auto place = std::ranges::find(m_Places, id, &NodeOnCard::Node);
		if (place == m_Places.end())
		{
			place = std::ranges::find(m_Places, 0u, &NodeOnCard::Node);
			if (place == m_Places.end())
				break;
			place->Node = id;
			place->Written = WriteShader(*m_Graph, {id, 0});
		}
		else if (isOtherGraph)
			place->Written = WriteShader(*m_Graph, {id, 0});
		const ShaderOutcome* made = m_Shaders.Find(place->Written);
		place->HasFailed = made && made->Code.empty();
		if (!made || made->Code.empty())
			continue;
		const uint32_t index = static_cast<uint32_t>(place - m_Places.begin());
		pictures.push_back({.Code = made->Code,
			.Graph = m_Graph.get(),
			.Written = &place->Written,
			.Corner = uvec2(index % s_PlacesAcross, index / s_PlacesAcross) * s_PlaceSize,
			.Size = s_PlaceSize});
		place->IsDrawn = true;
	}
	if (!pictures.empty())
		m_Renderer->DrawNodes(
			commands, m_AtlasTarget, pictures, m_Wish.Material ? m_Wish.Material : m_Wish.Shader, m_Clock);
	m_HasNewNodes = m_Shaders.Poll();
}

} // namespace Engine::Editor::Ui
