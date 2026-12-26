#include "Editor/Window/ViewportPanel.h"

#include "Editor/View/ColliderLines.h"
#include "Editor/View/HelperLines.h"
#include "Editor/View/SplineLines.h"
#include "Editor/View/SunHandle.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Audio/AudioComponents.h"
#include "Engine/Math/Color.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Particles/ParticleProgram.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float MarkerSize = 26, MarkerPlate = 0.62f; // Points; the share of it its plate reaches to.
constexpr float GizmoLength = 108;
constexpr float RingsLength = GizmoLength * 1.28f; // Of rings that have arrows within them.
constexpr float DegreesPerPixel = 0.143f;          // Of the mouse.
constexpr double OutlineStep = 1.0 / 30;           // Seconds from one picture to the next while a line shimmers.
constexpr vec4 FreeSpline(0.82f, 0.86f, 0.92f, 0.85f), SelectedSpline(0.31f, 0.73f, 0.91f, 1.0f);

float DistanceOf(ImVec2 a, ImVec2 b)
{
	return std::hypot(a.x - b.x, a.y - b.y);
}

vec3 InPicture(ImU32 color)
{
	const ImVec4 parts = ImGui::ColorConvertU32ToFloat4(color);
	return {parts.x, parts.y, parts.z};
}

ImU32 ColorOfLamp(vec3 color)
{
	const float brightest = std::max({color.r, color.g, color.b, 0.0001f});
	const vec3 shown = glm::mix(ToSrgb(color / brightest), vec3(1), 0.25f) * 255.0f;
	return IM_COL32(int(shown.r), int(shown.g), int(shown.b), 255);
}

} // namespace

// --- the eye ---

bool ViewportPanel::SeesGame(const Workspace& workspace) const
{
	return workspace.IsPlaying() && workspace.Played == PlayMode::Viewport &&
		   FindCamera(workspace.Edited.Shown()) != Entity::None;
}

const RenderScene& ViewportPanel::SceneNow(Workspace& workspace)
{
	if (std::exchange(m_IsSceneOld, false))
		workspace.Edited.GatherShown(m_Scene);
	return m_Scene;
}

// An effect is made while it is seen to work, and nobody wants to play the whole game for that. It begins when it is
// selected, and again when it is over.
void ViewportPanel::PlaySelectedParticles(Workspace& workspace)
{
	Session& session = workspace.Edited;
	const World& world = session.Shown();
	std::vector<Entity> played;
	if (workspace.IsEditing())
		for (const EntityId id : workspace.Selected())
			if (const Entity entity = world.Find(id); world.Has<ParticleSource>(entity))
				played.push_back(entity);
	if (played != m_Played)
		m_PlayedFor = 0;
	m_Played = std::move(played);
	m_Picture.Particles.clear();
	for (const Entity entity : m_Played)
	{
		const ParticleSource& source = *world.TryGet<ParticleSource>(entity);
		const auto effect = source.Effect ? session.Assets().Load<ParticleEffect>(source.Effect) : Error{};
		if (!effect)
			continue;
		const ParticleSpan span = SpanOf(**effect, source.Parameters);
		constexpr double Rest = 0.5; // Seconds until it begins again.
		const double all = span.Emission + span.Life + Rest,
					 at = static_cast<double>(source.Start) + m_PlayedFor * static_cast<double>(source.Speed);
		m_Picture.Particles.emplace_back(entity, std::isfinite(all) ? std::fmod(at, all) : at);
	}
	m_CameraPicture.Particles = m_Picture.Particles;
	if (m_Played.empty())
		return;
	m_PlayedFor += static_cast<double>(ImGui::GetIO().DeltaTime);
	workspace.StayAwake();
}

RenderCamera ViewportPanel::EyeOf(Workspace& workspace)
{
	Session& session = workspace.Edited;
	if (SeesGame(workspace))
	{
		const World& world = session.Shown();
		const vec2 size(m_High.x - m_Low.x, m_High.y - m_Low.y);
		return AlignToPixels(CameraOf(world, FindCamera(world), session.Animations()), uvec2(size));
	}
	// Only one without a perspective has to know how far back everything reaches.
	Bounds bounds;
	if (session.View().IsOrthographic)
	{
		bounds = session.Shapes().BoundsOf(SceneNow(workspace));
		if (const ToolPreview* preview = workspace.ModelTools().Preview())
			for (const ToolPreview::Body& body : preview->Bodies)
				for (const dvec3& point : body.Mesh.Content->Points)
					bounds.Add(vec3(body.Place * vec4(vec3(point), 1)));
	}
	return session.View().Eye(bounds);
}

void ViewportPanel::Frame(Workspace& workspace, const std::vector<EntityId>& entities)
{
	const vec2 size(std::max(1.0f, m_High.x - m_Low.x), std::max(1.0f, m_High.y - m_Low.y));
	workspace.Run("View.Frame", Json::MakeObject({{"Entities", ToJson(entities)}, {"Aspect", size.x / size.y}}));
}

void ViewportPanel::LookThrough(Workspace& workspace, Entity camera)
{
	Session& session = workspace.Edited;
	const RenderCamera from = CameraOf(session.Shown(), camera, session.Animations());
	const vec3 degrees = ToEulerDegrees(from.Rotation);
	ViewCamera& view = session.View();
	view.IsOrthographic = from.Lens.Kind == Projection::Orthographic;
	view.Position = from.Position;
	view.Pitch = degrees.x;
	view.Yaw = degrees.y;
	if (view.IsOrthographic)
		view.Distance = from.Lens.Height * 0.5f / std::tan(glm::radians(view.FieldOfView) * 0.5f);
	else
		view.FieldOfView = from.Lens.FieldOfView;
}

// --- what lies in the picture ---

RenderOverlay ViewportPanel::OverlayOf(Workspace& workspace)
{
	RenderOverlay overlay;
	if (SeesGame(workspace))
		return overlay;
	Session& session = workspace.Edited;
	const World& world = session.Shown();
	const ViewportOverlays& shown = workspace.Settings().Overlays;
	overlay.HasGrid = shown.Grid;
	overlay.OutlineWidth = std::max(1.0f, 2 * ThemeScale());
	overlay.LineWidth = std::max(1.0f, 1.5f * ThemeScale());
	if (shown.Colliders)
		overlay.Lines = LinesOfColliders(world, session.Shapes(), session.Animations());
	if (!shown.Handles)
		return overlay;
	const ToolPreview* preview = workspace.ModelTools().Preview();
	if (preview)
	{
		overlay.Faces = preview->Faces;
		overlay.Lines.insert(overlay.Lines.end(), preview->Lines.begin(), preview->Lines.end());
	}
	const std::vector<EntityId> selected = workspace.Selected();
	for (const World::OutlineEntry& entry : world.Outline())
		if (world.Has<Splines>(entry.At) && !session.IsHidden(entry.At))
		{
			const bool isSelected = std::ranges::find(selected, world.IdOf(entry.At)) != selected.end();
			AppendSplineLines(world, entry.At, isSelected ? SelectedSpline : FreeSpline,
				(isSelected ? 2.6f : 1.8f) * ThemeScale(), overlay.Lines);
		}
	overlay.OutlineColor = vec4(InPicture(s_Colors.AxisZ), 0.7f);
	overlay.MainOutlineColor = vec4(InPicture(s_Colors.AxisZ), 1);
	for (size_t i = 0; i < selected.size(); i++)
	{
		if (preview && preview->Hidden == selected[i])
			continue; // The tool shows what is done to it.
		const Entity entity = world.Find(selected[i]);
		std::vector<Entity>& outlined = i + 1 == selected.size() ? overlay.MainOutlined : overlay.Outlined;
		const std::vector<Entity> below = world.InOrder(entity);
		outlined.insert(outlined.end(), below.begin(), below.end());
		AppendHelperLines(
			world, entity, session.Animations(), workspace.Settings().Overlays.ShapeOfCameras(), overlay.Lines);
	}
	if (const Bounds bounds = BoundsOfAll(workspace, overlay.MainOutlined); !bounds.IsEmpty())
	{
		overlay.OutlineMiddle = bounds.Center();
		overlay.GlowWidth = 9 * ThemeScale();
		if (workspace.Frame.IsWatched)
		{
			overlay.OutlineClock = ImGui::GetTime();
			workspace.DrawAgainIn(OutlineStep);
		}
	}
	return overlay;
}

Bounds ViewportPanel::BoundsOfAll(Workspace& workspace, std::span<const Entity> entities)
{
	Bounds bounds;
	if (entities.empty())
		return bounds;
	const RenderScene& scene = SceneNow(workspace);
	const std::unordered_set<Entity> wanted(entities.begin(), entities.end());
	for (const RenderThing& thing : scene.Things)
		if (wanted.contains(thing.Source))
			bounds.Add(workspace.Edited.Shapes().BoundsOf(scene, thing));
	for (const RenderFlat& flat : scene.Flats)
		if (wanted.contains(flat.Source))
			bounds.Add(workspace.Edited.Shapes().BoundsOf(flat));
	return bounds;
}

void ViewportPanel::FindMarkers(Workspace& workspace)
{
	m_Markers.clear();
	if (!workspace.Settings().Overlays.Handles || SeesGame(workspace))
		return;
	Session& session = workspace.Edited;
	const World& world = session.Shown();
	const std::vector<EntityId> selected = workspace.Selected();
	for (const World::OutlineEntry& entry : world.Outline())
	{
		const Entity entity = entry.At;
		if (!HasPlaceInView(world, entity))
			continue;
		const DirectionalLight* sun = world.TryGet<DirectionalLight>(entity);
		const PointLight* point = world.TryGet<PointLight>(entity);
		const SpotLight* spot = world.TryGet<SpotLight>(entity);
		const bool isSky = world.Has<Atmosphere>(entity), isLamp = isSky || sun || point || spot,
				   isCamera = world.Has<Camera>(entity);
		const bool isSound = world.Has<SoundSource>(entity) || world.Has<SoundListener>(entity);
		const bool isEffect = world.Has<ParticleSource>(entity);
		// Also what is nothing but a place: there is no other way to see it.
		const bool isPlace = !isLamp && !isCamera && !isSound && !isEffect && world.ComponentsOf(entity).size() == 1 &&
							 world.ChildrenOf(entity).empty();
		if ((!isLamp && !isCamera && !isSound && !isEffect && !isPlace) || session.IsHidden(entity))
			continue;
		const std::optional<vec2> at = m_Seen.PointOf(PlaceInView(world, entity, session.Animations()).Position);
		if (!at || at->x < -Pixels(MarkerSize) || at->y < -Pixels(MarkerSize) ||
			at->x > m_Seen.Size.x + Pixels(MarkerSize) || at->y > m_Seen.Size.y + Pixels(MarkerSize))
			continue;
		const EntityId id = world.IdOf(entity);
		Marker marker{.Id = id,
			.Look = isSky ? Icon::Sun : IconOfEntity(world, entity),
			.At = {at->x, at->y},
			.Color = isLamp ? ColorOfLamp(isSky   ? vec3(1, 0.62f, 0.18f)
										  : sun   ? sun->Color
										  : point ? point->Color
												  : spot->Color)
							: s_Colors.Bright,
			.IsSelected = std::ranges::find(selected, id) != selected.end(),
			.IsMain = !selected.empty() && selected.back() == id};
		if (!IsCovered(marker))
			m_Markers.push_back(marker);
	}
}

// An icon would show from under a button only in part: then it is not shown at all.
bool ViewportPanel::IsCovered(const Marker& marker) const
{
	const float reach = Pixels(MarkerSize) * MarkerPlate;
	const auto isUnder = [&](const ImVec4& bar)
	{
		return bar.z > bar.x && std::hypot(marker.At.x - std::clamp(marker.At.x, bar.x, bar.z),
									marker.At.y - std::clamp(marker.At.y, bar.y, bar.w)) < reach;
	};
	const ImVec2 tools = SizeOfTools();
	const float edge = Pixels(8), top = Pixels(43);
	return isUnder(m_LeftBar) || isUnder(m_GizmoBar) || isUnder(m_RightBar) || isUnder(m_BackBar) ||
		   isUnder(m_CameraPreview) || isUnder({edge, top, edge + tools.x, top + tools.y}) ||
		   (m_NavigationAt && DistanceOf(marker.At, *m_NavigationAt) < Pixels(NavigationGizmo::Radius) + reach) ||
		   (m_CompassAt && DistanceOf(marker.At, *m_CompassAt) < Pixels(32) + reach);
}

void ViewportPanel::DrawMarkers(ImDrawList* list) const
{
	const float size = Pixels(MarkerSize), radius = size * MarkerPlate;
	for (const Marker& marker : m_Markers)
	{
		const ImVec2 middle(std::floor(m_Low.x + marker.At.x), std::floor(m_Low.y + marker.At.y));
		const ImU32 plate =
			!marker.IsSelected
				? IM_COL32(10, 10, 12, 120)
				: Fade(marker.IsMain ? s_Colors.Selected : Mixed(s_Colors.Selected, s_Colors.Panel, 0.38f), 0.85f);
		list->AddCircleFilled(middle, radius, plate);
		if (marker.IsSelected)
			list->AddCircle(middle, radius, marker.IsMain ? s_Colors.AccentHot : s_Colors.Accent, 0, Pixels(1.5f));
		NamePlace(middle, std::format("icon {}", marker.Id.ToText()).c_str());
		DrawIcon(list, marker.Look, {middle.x - size * 0.36f, middle.y - size * 0.36f}, size * 0.72f, marker.Color);
	}
}

// --- the mouse ---

std::optional<SurfaceHit> ViewportPanel::HitAt(Workspace& workspace, vec2 pointer)
{
	return workspace.Edited.Shapes().Hit(SceneNow(workspace), m_Seen.RayAt(pointer), m_Seen.Eye.Rotation);
}

ScenePlace ViewportPanel::PlaceAt(Workspace& workspace, std::optional<ImVec2> pointer)
{
	vec2 at = m_Seen.Size * 0.5f;
	if (pointer && pointer->x >= m_Low.x && pointer->y >= m_Low.y && pointer->x < m_High.x && pointer->y < m_High.y)
		at = {pointer->x - m_Low.x, pointer->y - m_Low.y};
	const Ray ray = m_Seen.RayAt(at);
	const vec3 ahead = m_Seen.Eye.Rotation * vec3(0, 0, -1);
	if (std::abs(ahead.z) > 0.999f && m_Seen.Eye.Lens.Kind == Projection::Orthographic) // A flat scene, from its front.
		return {vec3(ray.From.x, ray.From.y, 0), vec3(0)};
	if (const std::optional<SurfaceHit> hit = HitAt(workspace, at); hit && hit->Distance < 200)
		return {hit->Position, hit->Normal};
	// On the ground, if that is not too far off.
	const float down = -ray.From.y / ray.Direction.y;
	if (std::isfinite(down) && down > 0 && down < 100)
		return {ray.From + ray.Direction * down, vec3(0, 1, 0)};
	const float distance = std::clamp(workspace.Edited.View().Distance, 2.0f, 20.0f);
	return {ray.From + ray.Direction * distance, vec3(0)};
}

void ViewportPanel::MoveView(Workspace& workspace, bool isHovered)
{
	const ImGuiIO& io = ImGui::GetIO();
	ViewCamera& view = workspace.Edited.View();
	const bool mayBegin = isHovered && !m_Drag && !workspace.HasGameInput && !SeesGame(workspace),
			   wasMoved = m_IsLooking || m_IsSliding || m_IsOrbiting;
	if (mayBegin && ImGui::IsMouseClicked(1))
		m_IsLooking = true;
	if (mayBegin && ImGui::IsMouseClicked(2))
		m_IsSliding = true;
	if (mayBegin && ImGui::IsMouseClicked(0) && io.KeyAlt)
		m_IsOrbiting = true;
	const bool wasFlying = m_IsLooking, hasBegun = !wasMoved && (m_IsLooking || m_IsSliding || m_IsOrbiting);
	m_IsLooking &= io.MouseDown[1];
	m_IsSliding &= io.MouseDown[2];
	m_IsOrbiting &= io.MouseDown[0];
	workspace.IsFlying = m_IsLooking || wasFlying; // A key that ends with the button is not for the editor either.
	// What the mouse did before the button went down is new in the same picture, and would turn the view with a jerk.
	const vec2 motion = hasBegun ? vec2(0) : workspace.Frame.Motion.value_or(vec2(io.MouseDelta.x, io.MouseDelta.y));
	const float wheel = isHovered || m_IsLooking ? io.MouseWheel : 0;

	if (m_IsLooking || m_IsSliding || m_IsOrbiting)
	{
		workspace.Frame.WantsPointer = true;
		workspace.StayAwake();
	}
	if (m_IsOrbiting || (m_IsLooking && view.IsOrthographic)) // Without a perspective one cannot see where one stands.
		view.Orbit(-motion * DegreesPerPixel);
	else if (m_IsLooking)
		view.Look(-motion * DegreesPerPixel);
	if (m_IsSliding)
		view.Slide(motion, m_Seen.Size.y);
	if (m_IsLooking && !io.WantTextInput)
	{
		const auto isDown = [](ImGuiKey a, ImGuiKey b)
		{ return ImGui::IsKeyDown(a) || ImGui::IsKeyDown(b) ? 1.0f : 0.0f; };
		vec3 way(isDown(ImGuiKey_D, ImGuiKey_RightArrow) - isDown(ImGuiKey_A, ImGuiKey_LeftArrow),
			isDown(ImGuiKey_E, ImGuiKey_PageUp) - isDown(ImGuiKey_Q, ImGuiKey_PageDown),
			isDown(ImGuiKey_W, ImGuiKey_UpArrow) - isDown(ImGuiKey_S, ImGuiKey_DownArrow));
		way /= std::max(1.0f, glm::length(way)); // As fast ahead and sideways at once as either alone.
		const float metres = workspace.Settings().FlightSpeed * std::min(io.DeltaTime, 0.1f);
		if (view.IsOrthographic)
		{
			view.Position += view.Rotation() * vec3(way.x, way.y, 0) * metres;
			view.Approach(way.z * metres);
		}
		else
			view.Fly(way * metres);
	}
	if (wheel != 0 && m_IsLooking)
	{
		float& speed = workspace.Settings().FlightSpeed;
		speed = std::clamp(speed * std::pow(1.2f, wheel), Preferences::SlowestFlight, Preferences::FastestFlight);
		workspace.SpeedChangedAt = ImGui::GetTime();
	}
	else if (wheel != 0 && !m_Drag && !workspace.HasGameInput && !SeesGame(workspace))
	{
		// Towards what the pointer is at.
		const vec2 pointer(io.MousePos.x - m_Low.x, io.MousePos.y - m_Low.y);
		const Ray ray = m_Seen.RayAt(pointer);
		const std::optional<SurfaceHit> hit = HitAt(workspace, pointer);
		const vec3 ahead = view.Ahead();
		if (hit && hit->Distance < 300 && !view.IsOrthographic)
			view.ApproachTo(hit->Position, wheel);
		else if (view.IsOrthographic)
			view.ApproachTo(ray.From + ahead * glm::dot(view.Center() - ray.From, ahead), wheel);
		else
			view.Approach(wheel);
		workspace.StayAwake();
	}
}

std::vector<GizmoThing> ViewportPanel::GizmoThings(Workspace& workspace) const
{
	Session& session = workspace.Edited;
	const World& world = session.Scene();
	const std::vector<EntityId> selected = workspace.Selected();
	std::vector<Entity> movable;
	for (const EntityId id : selected)
	{
		// What is below another one that is selected goes along with it; if that is the main one, the other stands for
		// it.
		Entity top = world.Find(id);
		for (Entity above = world.ParentOf(top); above != Entity::None; above = world.ParentOf(above))
			if (std::ranges::find(selected, world.IdOf(above)) != selected.end())
				top = above;
		std::erase(movable, top);
		if (HasPlaceInView(world, top))
			movable.push_back(top);
	}
	std::vector<GizmoThing> things;
	for (const Entity entity : movable)
	{
		const Entity parent = world.ParentOf(entity);
		things.push_back({world.IdOf(entity), PlaceInView(world, entity, session.Animations()),
			parent == Entity::None ? quat(1, 0, 0, 0)
								   : FromMatrix(WorldMatrix(world, parent, session.Animations())).Rotation});
	}
	return things;
}

bool ViewportPanel::UseGizmo(Workspace& workspace, bool isHovered)
{
	const ImGuiIO& io = ImGui::GetIO();
	const vec2 pointer(io.MousePos.x - m_Low.x, io.MousePos.y - m_Low.y);
	if (m_Drag && m_PullsTool && !workspace.ModelTools().Handle())
		m_Drag.reset(); // The tool has ended.
	if (m_Drag)
	{
		if (!io.MouseDown[0])
			EndGizmo(workspace, false);
		else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || !workspace.IsEditing())
			EndGizmo(workspace, true);
		else
			PullGizmo(workspace);
		workspace.StayAwake();
		return true;
	}
	m_Hot = GizmoPart::None;
	m_Stand.reset();
	m_Rings.reset();
	m_IsOnRings = false;
	std::vector<GizmoThing> things;
	m_Stand = FindGizmo(workspace, things);
	if (!m_Stand || !isHovered || m_IsLooking || m_IsSliding || io.KeyAlt ||
		(io.MouseDown[0] && !ImGui::IsMouseClicked(0)))
		return false;
	m_Hot = m_Stand->PartAt(m_Seen, pointer, ThemeScale());
	if (m_Hot == GizmoPart::None && m_Rings)
	{
		m_Hot = m_Rings->PartAt(m_Seen, pointer, ThemeScale());
		m_IsOnRings = m_Hot != GizmoPart::None;
	}
	if (m_Hot == GizmoPart::None || !ImGui::IsMouseClicked(0))
		return m_Hot != GizmoPart::None;
	m_BeforeDrag.clear();
	m_PullsTool = !things.front().Id;
	if (m_PullsTool)
		m_ToolBefore = things.front().Place;
	else
		for (const GizmoThing& thing : things)
		{
			const World& world = workspace.Edited.Scene();
			const Entity entity = world.Find(thing.Id);
			const Transform* place = world.TryGet<Transform>(entity);
			m_BeforeDrag.push_back({.Id = thing.Id,
				.Place = place ? std::optional(*place) : std::nullopt,
				.Sun = SunSetting::Of(world, entity)});
		}
	m_Drag = GizmoDrag::Begin(m_IsOnRings ? *m_Rings : *m_Stand, m_Hot, m_Seen, pointer, std::move(things));
	m_HasPulled = false;
	return true;
}

std::optional<GizmoStand> ViewportPanel::FindGizmo(Workspace& workspace, std::vector<GizmoThing>& things)
{
	const Preferences& settings = workspace.Settings();
	if (!workspace.IsEditing() || !settings.Overlays.Handles)
		return {};
	if (workspace.ModelTools().InUse() != ToolId::None)
	{
		// What the tool works on instead of what is selected, whichever of the viewport's tools is in use: their keys
		// may be its own. It cannot be made larger that way: it has measures.
		const ToolHandle* handle = workspace.ModelTools().Handle();
		if (!handle)
			return {};
		things = {{EntityId(), handle->Place, quat(1, 0, 0, 0)}};
		const auto stand = [&](GizmoTool tool, float length)
		{
			return GizmoStand::Of(tool,
				PlaceGizmo(things, {}, tool, settings.Axes, GizmoPivot::Median, {}, m_Seen.Eye.Rotation), m_Seen,
				Pixels(length));
		};
		if (handle->Turns)
			m_Rings = stand(GizmoTool::Rotate, RingsLength);
		return stand(GizmoTool::Move, GizmoLength);
	}
	if (settings.Tool == GizmoTool::Select)
		return {};
	things = GizmoThings(workspace);
	if (things.empty())
		return {};
	Bounds bounds;
	if (settings.Pivot == GizmoPivot::Bounds)
	{
		const World& world = workspace.Edited.Scene();
		std::vector<Entity> all;
		for (const GizmoThing& thing : things)
			std::ranges::copy(world.InOrder(world.Find(thing.Id)), std::back_inserter(all));
		bounds = BoundsOfAll(workspace, all);
	}
	return GizmoStand::Of(settings.Tool,
		PlaceGizmo(things, bounds, settings.Tool, settings.Axes, settings.Pivot, {}, m_Seen.Eye.Rotation), m_Seen,
		Pixels(GizmoLength));
}

void ViewportPanel::PullGizmo(Workspace& workspace)
{
	const ImGuiIO& io = ImGui::GetIO();
	const vec2 pointer(io.MousePos.x - m_Low.x, io.MousePos.y - m_Low.y);
	// A hand that only wanted to click does not move anything.
	if (!m_HasPulled && !ImGui::IsMouseDragging(0, Pixels(3)))
		return;
	const bool isNew = !m_HasPulled || io.MouseDelta.x != 0 || io.MouseDelta.y != 0 ||
					   ImGui::IsKeyPressed(ImGuiMod_Ctrl) || ImGui::IsKeyReleased(ImGuiMod_Ctrl) ||
					   ImGui::IsKeyPressed(ImGuiMod_Shift) || ImGui::IsKeyReleased(ImGuiMod_Shift);
	if (!isNew || !m_Drag->Pull(m_Seen, {pointer, io.KeyCtrl, io.KeyShift}, workspace.Settings().Snapping))
		return;
	m_HasPulled = true;
	if (m_PullsTool)
	{
		ToolHandle& handle = *workspace.ModelTools().Handle();
		handle.Place = m_Drag->Things().front().Place;
		handle.IsHeld = true;
		return;
	}
	const std::vector<GizmoThing> things = m_Drag->Things();
	const GizmoTool tool = m_Drag->Began().Tool;
	Json entities = Json::MakeArray();
	for (size_t i = 0; i < things.size(); i++)
	{
		const GizmoThing& thing = things[i];
		const Before& before = m_BeforeDrag[i];
		if (before.Sun && (before.Sun->Sky || tool == GizmoTool::Scale))
		{
			PullSun(workspace, thing, before);
			continue;
		}
		Json place = Json::MakeObject({{"Entity", thing.Id.ToText()}});
		// What hangs on a joint by its position only can be turned, but not around anything else.
		const World& world = workspace.Edited.Scene();
		const Entity entity = world.Find(thing.Id);
		mat4 joint;
		const bool isHeld = tool != GizmoTool::Move &&
							workspace.Edited.Animations().FindJoint(world, entity, joint) != Entity::None &&
							world.TryGet<JointAttachment>(entity)->SkipRotation;
		if (!isHeld)
			place.Set("Position", ToJson(thing.Place.Position));
		if (tool == GizmoTool::Rotate)
			place.Set("Rotation", ToJson(thing.Place.Rotation));
		if (tool == GizmoTool::Scale)
			place.Set("Scale", ToJson(thing.Place.Scale));
		entities.Append(std::move(place));
	}
	if (!entities.AsArray().empty())
		workspace.Run(
			"Entity.Place", Json::MakeObject({{"Entities", std::move(entities)}}), {.MergeKey = workspace.DragKey()});
	m_IsSceneOld = true;
}

// Its icon only moves. To turn it or to make it larger is about the sun.
void ViewportPanel::PullSun(Workspace& workspace, const GizmoThing& thing, const Before& before)
{
	const SunSetting& sun = *before.Sun;
	const GizmoTool tool = m_Drag->Began().Tool;
	const World& world = workspace.Edited.Scene();
	const Entity entity = world.Find(thing.Id);
	const auto run = [&](const char* command, Json arguments, const char* label)
	{ workspace.Run(command, arguments, {.MergeKey = workspace.DragKey(), .Label = label}); };
	const Json entities = Json::MakeArray({thing.Id.ToText()});
	if (tool == GizmoTool::Rotate)
		run("Component.Set",
			Json::MakeObject(
				{{"Entities", entities}, {"Component", sun.Component}, {"Values", sun.Turned(thing.Place.Rotation)}}),
			"Turn the sun");
	if (tool == GizmoTool::Scale)
	{
		const vec3 by = m_Drag->Change().Scale; // Along one axis, or all of them alike.
		const float times = by.x != 1 ? by.x : by.y != 1 ? by.y : by.z;
		run("Component.Set",
			Json::MakeObject({{"Entities", entities}, {"Component", sun.Component}, {"Values", sun.Scaled(times)}}),
			"Size of the sun");
	}
	// With several others it also goes around something.
	if (glm::distance(thing.Place.Position, PlaceInView(world, entity, workspace.Edited.Animations()).Position) < 1e-5f)
		return;
	if (!world.Has<Transform>(entity))
		run("Component.Add", Json::MakeObject({{"Entities", entities}, {"Component", "Transform"}}), "Place");
	run("Entity.Place",
		Json::MakeObject({{"Entities", Json::MakeArray({Json::MakeObject({{"Entity", thing.Id.ToText()},
										   {"Position", ToJson(thing.Place.Position)}})})}}),
		"Place");
}

void ViewportPanel::EndGizmo(Workspace& workspace, bool isTakenBack)
{
	if (m_PullsTool)
	{
		if (ToolHandle* handle = workspace.ModelTools().Handle())
		{
			handle->IsHeld = false;
			if (isTakenBack && m_HasPulled)
				handle->Place = m_ToolBefore;
		}
	}
	else if (isTakenBack && m_HasPulled)
		// To the very numbers it had, so that nothing is left of it, not even a step in the history.
		for (const Before& before : m_BeforeDrag)
		{
			const auto run = [&](const char* command, const std::string& component, const Json* values)
			{
				Json arguments =
					Json::MakeObject({{"Entities", Json::MakeArray({before.Id.ToText()})}, {"Component", component}});
				if (values)
					arguments.Set("Values", *values);
				workspace.Run(command, arguments, {.MergeKey = workspace.DragKey()});
			};
			const World& world = workspace.Edited.Scene();
			if (before.Place)
			{
				const Json place = ToJson(*before.Place);
				run("Component.Set", "Transform", &place);
			}
			else if (world.Has<Transform>(world.Find(before.Id)))
				run("Component.Remove", "Transform", nullptr);
			if (before.Sun)
				run("Component.Set", before.Sun->Component, &before.Sun->Before);
		}
	workspace.EndDrag();
	m_Drag.reset();
	m_PullsTool = false;
	m_IsPressed = false;
	m_IsSceneOld = true;
}

// A click selects what is seen there: an icon, else a surface, else nothing. Ctrl adds one or takes it away again,
// Shift adds one.
void ViewportPanel::Click(Workspace& workspace, bool isHovered, bool isFree)
{
	const ImGuiIO& io = ImGui::GetIO();
	if (isHovered && isFree && ImGui::IsMouseClicked(0) && !io.KeyAlt && !m_IsLooking && !m_IsSliding)
	{
		m_IsPressed = true;
		m_PressedAt = io.MousePos;
	}
	if (m_IsPressed && DistanceOf(io.MousePos, m_PressedAt) > Pixels(5))
		m_IsPressed = false;
	if (!ImGui::IsMouseReleased(0) || !std::exchange(m_IsPressed, false))
		return;
	const World& world = workspace.Edited.Shown();
	const ImVec2 at(io.MousePos.x - m_Low.x, io.MousePos.y - m_Low.y);
	EntityId hit;
	for (const Marker& marker : m_Markers) // The last one drawn lies on top.
		if (DistanceOf(at, marker.At) <= Pixels(MarkerSize) * MarkerPlate)
			hit = marker.Id;
	if (!hit)
	{
		const std::optional<SurfaceHit> surface = HitAt(workspace, {at.x, at.y});
		if (surface)
			hit = world.IdOf(surface->Thing);
		// A line is thin, so it is enough to be near it. It often lies in a surface.
		const std::optional<SplineHit> line = FindSpline(
			world, m_Seen, {at.x, at.y}, Pixels(6), [&](Entity entity) { return !workspace.Edited.IsHidden(entity); });
		if (line && workspace.Settings().Overlays.Handles && (!surface || line->Distance < surface->Distance + 0.1f))
			hit = world.IdOf(line->Thing);
	}
	std::vector<EntityId> selected;
	if (io.KeyCtrl || io.KeyShift)
	{
		if (!hit)
			return; // Missed: no reason to lose the others.
		selected = workspace.Selected();
		const bool wasSelected = std::erase(selected, hit) > 0;
		if (!wasSelected || io.KeyShift)
			selected.push_back(hit);
	}
	else if (hit)
		selected = {hit};
	workspace.Select(std::move(selected));
}

void ViewportPanel::AcceptAsset(Workspace& workspace)
{
	if (!ImGui::BeginDragDropTarget())
		return;
	const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(
		s_AssetPayload, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
	if (payload)
	{
		const AssetId asset = *static_cast<const AssetId*>(payload->Data);
		const bool fits = CanPlaceAsset(workspace, asset);
		ImGui::GetWindowDrawList()->AddRect(m_Low, m_High, fits ? s_Colors.AccentHot : s_Colors.Bad, 0, Pixels(2));
		if (payload->IsDelivery())
		{
			ImGui::SetWindowFocus(); // The next keys are for the scene.
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			const std::optional<SurfaceHit> hit = HitAt(workspace, {mouse.x - m_Low.x, mouse.y - m_Low.y});
			if (fits)
				PlaceAsset(workspace, asset, PlaceAt(workspace, mouse), hit ? hit->Thing : Entity::None);
			else
				workspace.Say(workspace.IsEditing() ? "That cannot be put into a scene"
													: "While the game is played nothing can be put into the scene",
					LogLevel::Warning);
			m_IsSceneOld = true;
		}
	}
	ImGui::EndDragDropTarget();
}

// --- the panel ---

void ViewportPanel::Update(Workspace& workspace)
{
	m_IsSceneOld = true;
	if (!workspace.IsEditing() && m_Drag)
		EndGizmo(workspace, false);
	SetCreationPlace([this, &workspace](std::optional<ImVec2> pointer) { return PlaceAt(workspace, pointer); });
	if (const AssetId asset = std::exchange(workspace.AssetToPlace, {}))
		PlaceAsset(workspace, asset, PlaceAt(workspace, {}));
}

void ViewportPanel::Draw(Workspace& workspace)
{
	const ImVec2 room = ImGui::GetContentRegionAvail();
	m_Low = ImGui::GetCursorScreenPos();
	m_High = {m_Low.x + room.x, m_Low.y + room.y};
	if (room.x < 8 || room.y < 8)
		return;
	ImDrawList* list = ImGui::GetWindowDrawList();
	ImGui::SetNextItemAllowOverlap();
	ImGui::InvisibleButton("picture", room,
		ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	const bool isHovered = ImGui::IsItemHovered(), seesGame = SeesGame(workspace);
	if (seesGame)
		workspace.Edited.Game()->Interface().SetPixels(vec2(uvec2(room.x, room.y)));
	if (isHovered && (ImGui::IsMouseClicked(1) || ImGui::IsMouseClicked(2)))
		ImGui::SetWindowFocus();
	m_Seen = {EyeOf(workspace), {room.x, room.y}};
	AcceptAsset(workspace);

	// A click gives the game the keys and the mouse, and it keeps them until Esc.
	if (workspace.IsPlaying() && workspace.Played == PlayMode::Viewport && !workspace.Edited.IsPaused() && isHovered &&
		ImGui::IsMouseClicked(0))
		workspace.HasGameInput = true;

	const float scale = ThemeScale();
	const ViewportOverlays& overlays = workspace.Settings().Overlays;
	m_CompassAt.reset();
	m_NavigationAt.reset();
	if (overlays.Compass && !seesGame && room.x > 300 * scale && room.y > 200 * scale)
		m_CompassAt = ImVec2(room.x - Pixels(42), room.y - Pixels(42));
	if (overlays.NavigationGizmo && !seesGame && room.x > 300 * scale && room.y > 260 * scale)
	{
		const float radius = Pixels(NavigationGizmo::Radius);
		const bool isBelowBar = m_GizmoBar.z > room.x - 2 * radius - Pixels(16);
		m_NavigationAt =
			ImVec2(room.x - radius - Pixels(8), radius + (isBelowBar ? m_GizmoBar.w + Pixels(8) : Pixels(40)));
	}

	FindCameraPreview(workspace);

	const bool isOnGizmo = UseGizmo(workspace, isHovered);
	Modeller& tools = workspace.ModelTools();
	Modeller::Look look{.Seen = m_Seen, .Low = m_Low, .High = m_High, .IsOver = isHovered};
	if (tools.InUse() != ToolId::None)
	{
		look.Scene = &SceneNow(workspace);
		look.IsFree = !isOnGizmo && !ImGui::GetIO().KeyAlt && !m_IsLooking && !m_IsSliding && !m_IsOrbiting;
		tools.Use(look);
		m_IsSceneOld = true;
		m_IsPressed = false; // Not for a click once the tool has ended.
	}
	else
	{
		tools.Use(look); // It knows then what one looks at when a tool begins.
		if (!seesGame)
			Click(workspace, isHovered, !isOnGizmo);
	}
	MoveView(workspace, isHovered);
	m_Navigation.Update(workspace, seesGame || m_IsLooking || m_IsOrbiting || m_IsSliding || m_Drag.has_value());
	if (m_Drag) // It stands where the things are now, and nothing else is in the way.
	{
		m_Rings.reset();
		m_Stand = GizmoStand::Of(
			m_Drag->Began().Tool, m_Drag->Place(), m_Seen, Pixels(m_IsOnRings ? RingsLength : GizmoLength));
	}
	m_Seen.Eye = EyeOf(workspace);

	const ImTextureID picture =
		workspace.Frame.HasCard ? m_Picture.Prepare(workspace.Edited, uvec2(room.x, room.y)) : ImTextureID_Invalid;
	if (picture != ImTextureID_Invalid)
	{
		if (m_Picture.LastCost().Statistics.HasMotion) // Shaders move while a scene is made as well.
		{
			m_Clock += static_cast<double>(ImGui::GetIO().DeltaTime);
			workspace.StayAwake();
		}
		PlaySelectedParticles(workspace);
		m_Picture.View = {.Eye = m_Seen.Eye,
			.Seconds = workspace.IsPlaying() ? ImGui::GetIO().DeltaTime : std::numeric_limits<float>::infinity(),
			.Clock = workspace.IsPlaying() ? workspace.Edited.Game()->Seconds() : m_Clock,
			.Show = m_Show,
			.Overlay = OverlayOf(workspace)};
		m_Picture.Interface = seesGame ? std::optional(vec2(uvec2(room.x, room.y))) : std::nullopt;
		list->AddImage(ImTextureRef(picture), m_Low, m_High);
	}
	else
	{
		list->AddRectFilled(m_Low, m_High, s_Colors.Well);
		EmptyNote(Icon::Warning, "The scene cannot be drawn", m_Picture.Problem().c_str());
	}

	FindMarkers(workspace);
	DrawMarkers(list);
	const bool isStepped = workspace.Settings().Snapping.RotatesInSteps != ImGui::GetIO().KeyCtrl;
	const float step = isStepped ? workspace.Settings().Snapping.RotateStep : 0;
	if (m_Rings)
		DrawGizmo(list, *m_Rings, m_Seen, {m_Low, m_IsOnRings ? m_Hot : GizmoPart::None, nullptr, step});
	if (m_Stand)
		DrawGizmo(
			list, *m_Stand, m_Seen, {m_Low, m_IsOnRings ? GizmoPart::None : m_Hot, m_Drag ? &*m_Drag : nullptr, step});

	DrawBars(workspace);
	if (m_NavigationAt)
		m_Navigation.Draw(workspace, m_Seen.Eye.Rotation, {m_Low.x + m_NavigationAt->x, m_Low.y + m_NavigationAt->y});
	if (m_CompassAt)
		DrawCompass(workspace);
	if (m_PreviewedCamera != Entity::None)
		DrawCameraPreview(workspace);
	if (workspace.IsEditing())
		DrawTools(workspace);
	look.Seen = m_Seen;
	const float compass = Pixels(32); // From its middle to its edge.
	tools.DrawOver(
		look, m_CompassAt ? ImVec2(m_Low.x + m_CompassAt->x - compass, m_Low.y + m_CompassAt->y - compass) : m_High);
	if (!seesGame)
		DrawSpeed(workspace);
	if (m_Drag && m_HasPulled)
		DrawGizmoReading(list, *m_Drag, m_Seen, m_Low);
	if (workspace.IsPlaying())
		DrawPlaying(workspace);
	else if (ImGui::IsWindowFocused())
		list->AddRect(m_Low, m_High, Fade(s_Colors.Accent, 0.8f), 0, 1.0f);
}

} // namespace Engine::Editor::Ui
