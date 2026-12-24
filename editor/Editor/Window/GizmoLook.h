#pragma once
// How the handles on what is selected look: arrows, rings and cubes, and beside the pointer how far one was pulled.
#include "Editor/View/Gizmo.h"

#include <imgui.h>

namespace Engine::Editor::Ui
{

struct GizmoShow
{
	ImVec2 Corner;                   // The upper left one of the picture, in pixels.
	GizmoPart Hot = GizmoPart::None; // Under the pointer.
	const GizmoDrag* Drag = nullptr; // What is being pulled.
	float Step = 0;                  // Of a turn in steps: marks around the ring.
};
// Everything is clipped to the picture.
void DrawGizmo(ImDrawList* list, const GizmoStand& stand, const ViewPicture& picture, const GizmoShow& show);
void DrawGizmoReading(ImDrawList* list, const GizmoDrag& drag, const ViewPicture& picture, ImVec2 corner);

} // namespace Engine::Editor::Ui
