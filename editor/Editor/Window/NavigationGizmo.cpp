#include "Editor/Window/NavigationGizmo.h"

#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Widgets.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float Arm = 38, Ball = 9.5f; // Points.
constexpr float SecondsToASide = 0.28f;
constexpr float DegreesPerPoint = 0.46f; // Across itself and it is half way round.

struct Side
{
	vec3 To;
	const char* Name;
	const char* Letter; // None on the three behind.
	float Yaw, Pitch;   // Of the view from there.
};
// A model from glTF faces +Z, so what one sees from there is its front.
constexpr Side s_Sides[] = {
	{{1, 0, 0}, "Right", "X", 90, 0},
	{{0, 1, 0}, "Top", "Y", 0, -90},
	{{0, 0, 1}, "Front", "Z", 0, 0},
	{{-1, 0, 0}, "Left", nullptr, -90, 0},
	{{0, -1, 0}, "Bottom", nullptr, 0, 90},
	{{0, 0, -1}, "Back", nullptr, 180, 0},
};

float SmoothStep(float from, float to, float value)
{
	const float t = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
	return t * t * (3 - 2 * t);
}

float DistanceOf(ImVec2 a, ImVec2 b)
{
	return std::hypot(a.x - b.x, a.y - b.y);
}

} // namespace

void NavigationGizmo::Update(Workspace& workspace, bool mustStop)
{
	const ImGuiIO& io = ImGui::GetIO();
	ViewCamera& view = workspace.Edited.View();
	if (mustStop)
		m_IsGoing = false;
	if (m_IsHeld && !io.MouseDown[0])
		m_IsHeld = false;
	if (m_IsHeld && (m_IsDragged || DistanceOf(io.MousePos, m_From) > Pixels(4)))
	{
		m_IsDragged = true;
		m_IsGoing = false;
		workspace.Frame.WantsPointer = true; // On and on, past the edge of the screen.
		const vec2 motion = workspace.Frame.Motion.value_or(vec2(io.MouseDelta.x, io.MouseDelta.y));
		view.Orbit(-motion * (DegreesPerPoint / ThemeScale()));
	}
	if (!m_IsGoing)
		return;
	workspace.StayAwake();
	m_Gone = std::min(1.0f, m_Gone + io.DeltaTime / SecondsToASide);
	const vec2 now = m_Start + (m_Goal - m_Start) * SmoothStep(0, 1, m_Gone);
	view.TurnTo(now.x, now.y);
	m_IsGoing = m_Gone < 1;
}

void NavigationGizmo::Draw(Workspace& workspace, const quat& eye, ImVec2 middle)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const float whole = Pixels(Radius), arm = Pixels(Arm), ball = Pixels(Ball);
	// Only where it is round: the corners of its square belong to the picture.
	const bool isNear = m_IsHeld || DistanceOf(mouse, middle) <= whole;
	if (isNear)
	{
		ImGui::SetCursorScreenPos({middle.x - whole, middle.y - whole});
		ImGui::InvisibleButton("navigation gizmo", {2 * whole, 2 * whole});
	}
	const bool isOver = isNear && ImGui::IsItemHovered() && DistanceOf(mouse, middle) <= whole;

	struct Seen
	{
		int Side;
		ImVec2 At;
		float Near; // 1: it faces the eye, -1: it is behind.
	};
	std::array<Seen, 6> all;
	for (int i = 0; i < 6; i++)
	{
		const vec3 way = glm::conjugate(eye) * s_Sides[i].To;
		all[static_cast<size_t>(i)] = {i, {middle.x + way.x * arm, middle.y - way.y * arm}, way.z};
	}
	std::ranges::sort(all, {}, &Seen::Near);
	int hot = -1;
	if (isOver && !(m_IsHeld && m_IsDragged))
		for (const Seen& seen : all) // The nearest lies on top.
			if (DistanceOf(mouse, seen.At) <= ball + Pixels(2))
				hot = seen.Side;

	if (isOver || m_IsHeld)
		list->AddCircleFilled(middle, whole, IM_COL32(255, 255, 255, 26));
	const auto darkened = [](ImU32 color, float share) { return Mixed(color, IM_COL32(24, 26, 28, 255), share); };
	PushFace(Face::Strong, 13.5f);
	for (const Seen& seen : all)
	{
		const bool isPositive = seen.Side < 3, isLit = seen.Side == hot;
		const ImU32 plain = s_Colors.Axis(seen.Side % 3);
		ImU32 color = darkened(plain, isLit ? 0 : 0.45f * SmoothStep(0.2f, -1, seen.Near));
		if (isLit)
			color = Mixed(color, IM_COL32_WHITE, 0.3f);
		const float length = DistanceOf(seen.At, middle);
		if (isPositive && length > ball)
		{
			const float share = 1 - ball / length;
			const ImVec2 end(middle.x + (seen.At.x - middle.x) * share, middle.y + (seen.At.y - middle.y) * share);
			list->AddLine(middle, end, IM_COL32(0, 0, 0, 90), Pixels(4));
			list->AddLine(middle, end, color, Pixels(2.4f));
		}
		list->AddCircleFilled(seen.At, ball + Pixels(1), IM_COL32(0, 0, 0, 70));
		list->AddCircleFilled(seen.At, ball, isPositive ? color : Fade(darkened(plain, 0.62f), isLit ? 1.0f : 0.8f));
		if (!isPositive)
			list->AddCircle(seen.At, ball - Pixels(0.7f), color, 0, Pixels(1.6f));
		if (const char* letter = s_Sides[seen.Side].Letter)
		{
			const ImVec2 size = ImGui::CalcTextSize(letter);
			list->AddText({std::floor(seen.At.x - size.x / 2 + 0.5f), std::floor(seen.At.y - size.y / 2 + 0.5f)},
				IM_COL32(12, 14, 16, 255), letter);
		}
	}
	// The names over all of it, each beside its ball: the nearer a side is turned to the eye, the clearer.
	for (const Seen& seen : all)
	{
		const float clear = seen.Side == hot ? 1 : SmoothStep(0.12f, 0.8f, seen.Near);
		if (clear < 0.02f)
			continue;
		const char* name = s_Sides[seen.Side].Name;
		const ImVec2 size = ImGui::CalcTextSize(name);
		const bool isBelow =
			seen.At.y >= middle.y - Pixels(2); // Away from the middle, so that no line runs through it.
		const ImVec2 at(std::floor(seen.At.x - size.x / 2 + 0.5f),
			std::floor(isBelow ? seen.At.y + ball + Pixels(1) : seen.At.y - ball - Pixels(1) - size.y));
		for (const ImVec2 off : {ImVec2(1, 1), ImVec2(-1, 1), ImVec2(1, -1), ImVec2(-1, -1), ImVec2(0, 2)})
			list->AddText({at.x + off.x, at.y + off.y}, Fade(IM_COL32(0, 0, 0, 150), clear), name);
		list->AddText(at, Fade(IM_COL32_WHITE, clear), name);
	}
	PopFace();

	if (isOver && ImGui::IsMouseClicked(0))
	{
		m_IsHeld = true;
		m_IsDragged = false;
		m_From = mouse;
	}
	if (isOver && ImGui::IsMouseReleased(0) && hot >= 0 && !m_IsDragged && DistanceOf(mouse, m_From) <= Pixels(4))
	{
		const ViewCamera& view = workspace.Edited.View();
		m_Start = {view.Yaw, view.Pitch};
		// From above and below the way it looks along the ground stays: the nearest of the four.
		const auto yawOf = [&](const Side& side)
		{ return side.Pitch != 0 ? std::round(view.Yaw / 90) * 90 : side.Yaw; };
		const Side& wanted = s_Sides[hot];
		const bool isThere =
			std::abs(std::remainder(yawOf(wanted) - view.Yaw, 360.0f)) < 1 && std::abs(wanted.Pitch - view.Pitch) < 1;
		const Side& to = s_Sides[isThere ? (hot + 3) % 6 : hot]; // From there already: to the one behind it.
		m_Goal = {view.Yaw + std::remainder(yawOf(to) - view.Yaw, 360.0f), to.Pitch};
		m_Gone = 0;
		m_IsGoing = true;
		workspace.StayAwake();
	}
	if (isNear && hot < 0 && !m_IsHeld)
		Hint("Drag to turn the view\nClick a side to look from there");

	if (!GImGui->TestEngineHookItems)
		return;
	for (const Seen& seen : all) // For tests: each ball by its side's name.
	{
		const std::string name = std::format("Look {}", s_Sides[seen.Side].Name);
		const ImGuiID id = ImGui::GetID(name.c_str());
		const ImRect box(seen.At.x - 3, seen.At.y - 3, seen.At.x + 3, seen.At.y + 3);
		ImGuiContext& g = *ImGui::GetCurrentContext(); // The next line wants it.
		IMGUI_TEST_ENGINE_ITEM_ADD(id, box, nullptr);
		NameItem(id, name.c_str());
	}
}

} // namespace Engine::Editor::Ui
