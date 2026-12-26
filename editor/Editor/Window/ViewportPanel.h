#pragma once
// The viewport: the scene's picture, what lies over it, and what the mouse does in it.
#include "Editor/View/SunHandle.h"
#include "Editor/Window/CreateMenu.h"
#include "Editor/Window/GizmoLook.h"
#include "Editor/Window/Modelling/Modeller.h"
#include "Editor/Window/NavigationGizmo.h"
#include "Editor/Window/Panel.h"
#include "Editor/Window/ViewportPicture.h"
#include "Engine/World/Transform.h"

namespace Engine::Editor::Ui
{

class ViewportPanel final : public Panel
{
public:
	void Update(Workspace& workspace) override;
	void Draw(Workspace& workspace) override;
	void DrawPicture(Workspace& workspace, nvrhi::ICommandList* commands)
	{
		m_Picture.Draw(workspace.Edited, commands, workspace.ModelTools().Preview());
		m_CameraPicture.Draw(workspace.Edited, commands, nullptr);
	}

	// So that all of them are in the picture; none: the whole scene.
	void Frame(Workspace& workspace, const std::vector<EntityId>& entities);
	void LookThrough(Workspace& workspace, Entity camera);

	// Of the picture, in pixels of the window.
	vec2 Corner() const { return {m_Low.x, m_Low.y}; }
	// The middle of the buttons in the middle, over which the play controls stand. 0: it was not drawn yet.
	float MiddleOfBar() const { return m_MiddleOfBar; }

private:
	struct Marker // An icon for what has no surface to be seen or clicked on.
	{
		EntityId Id;
		Icon Look;
		ImVec2 At; // From the picture's corner.
		ImU32 Color;
		bool IsSelected, IsMain;
	};

	struct Before // Of something that is dragged.
	{
		EntityId Id;
		std::optional<Transform> Place;
		std::optional<SunSetting> Sun;
	};

	bool SeesGame(const Workspace& workspace) const; // As the game's camera does.
	RenderCamera EyeOf(Workspace& workspace);
	RenderOverlay OverlayOf(Workspace& workspace);
	void FindMarkers(Workspace& workspace);
	bool IsCovered(const Marker& marker) const; // By a button.
	void PlaySelectedParticles(Workspace& workspace);
	void DrawMarkers(ImDrawList* list) const;

	// What the mouse does.
	void MoveView(Workspace& workspace, bool isHovered);
	bool UseGizmo(Workspace& workspace, bool isHovered); // True: the pointer is on it.
	// Where it is to stand, and what it moves then. None: it is not seen.
	std::optional<GizmoStand> FindGizmo(Workspace& workspace, std::vector<GizmoThing>& things);
	void PullGizmo(Workspace& workspace);
	void PullSun(Workspace& workspace, const GizmoThing& thing, const Before& before);
	void EndGizmo(Workspace& workspace, bool isTakenBack);
	std::vector<GizmoThing> GizmoThings(Workspace& workspace) const; // Those that can be moved, the main one last.
	void Click(Workspace& workspace, bool isHovered, bool isFree);
	void AcceptAsset(Workspace& workspace);
	std::optional<SurfaceHit> HitAt(Workspace& workspace, vec2 pointer);
	ScenePlace PlaceAt(Workspace& workspace, std::optional<ImVec2> pointer);
	const RenderScene& SceneNow(Workspace& workspace);
	Bounds BoundsOfAll(Workspace& workspace, std::span<const Entity> entities); // Of what can be seen of them.

	// What lies over the picture.
	void DrawBars(Workspace& workspace);
	void DrawViewMenu(Workspace& workspace);
	void DrawOverlaysMenu(Workspace& workspace);
	float DrawFrameTime(Workspace& workspace, float right); // Returns where it begins.
	void DrawGizmoBar(Workspace& workspace, float left, float right);
	void DrawSnapMenu(Workspace& workspace);
	void DrawWayBack(Workspace& workspace);
	void DrawTools(Workspace& workspace);
	void DrawCompass(Workspace& workspace);
	// What the camera that is selected sees.
	void FindCameraPreview(Workspace& workspace);
	void DrawCameraPreview(Workspace& workspace);
	void DrawSpeed(Workspace& workspace);
	void DrawPlaying(Workspace& workspace);
	ImVec2 SizeOfTools() const;

	ViewportPicture m_Picture, m_CameraPicture;
	double m_Clock = 0;           // Of shaders, as long as nothing is played.
	std::vector<Entity> m_Played; // The selected ones that are sources of particles,
	double m_PlayedFor = 0;       // and for how long.
	NavigationGizmo m_Navigation;
	ViewPicture m_Seen; // The eye it is drawn from now, and its size.
	ImVec2 m_Low, m_High;
	RenderScene m_Scene;
	bool m_IsSceneOld = true;

	std::vector<Marker> m_Markers;
	GizmoPart m_Hot = GizmoPart::None;
	std::optional<GizmoStand> m_Stand;
	std::optional<GizmoStand> m_Rings; // Around that one: the handle of a tool is moved and turned by the same handles.
	bool m_IsOnRings = false;
	std::optional<GizmoDrag> m_Drag;
	bool m_HasPulled = false;
	std::vector<Before> m_BeforeDrag;
	bool m_PullsTool = false; // The drag is that of a tool's handle, which stood here before.
	Placement m_ToolBefore;

	bool m_IsLooking = false, m_IsSliding = false, m_IsOrbiting = false; // By the button that is held.
	bool m_IsPressed = false;                                            // The left button, for a click.
	ImVec2 m_PressedAt;

	RenderShow m_Show = RenderShow::Picture;
	float m_MiddleOfBar = 0;
	float m_BarsEnd = 0;                                 // From the upper edge.
	ImVec4 m_LeftBar, m_GizmoBar, m_RightBar, m_BackBar; // Of the picture's corner: low x and y, high x and y.
	std::optional<ImVec2> m_NavigationAt, m_CompassAt;
	Entity m_PreviewedCamera = Entity::None; // None: there is no preview.
	ImVec4 m_CameraPreview;                  // As the bars.
	std::optional<vec2> m_PreviewPull;       // Its size is dragged: how much a way across and up counts.
	float m_ShareBefore = 0;                 // Of the viewport's width, when that began.
	uvec2 m_PreviewPixels{0};                // Of its picture.
	float m_ShownSpeed = -1;                 // Share of the bar.
	float m_ShownTime = 0;
};

} // namespace Engine::Editor::Ui
