#pragma once
// Where the arrows of a State Machine run and where there is room for another state, without a window: for the canvas
// that draws them. An arrow goes from middle to middle, beside others between the same two and round what is in its
// way, and is seen from edge to edge.
#include "Engine/Animation/AnimationGraph.h"

#include <span>

namespace Engine::Editor
{

struct StateBox // A state, or one of the two places beside them where arrows begin.
{
	uint32_t Id = 0;
	vec2 Low{0.0f}, High{0.0f};
	float Rounding = 0; // Of its corners.

	vec2 Middle() const { return (Low + High) / 2.0f; }
	float DistanceTo(vec2 point) const; // Inside it: below 0.
	bool IsOver(vec2 low, vec2 high) const
	{
		return Low.x < high.x && High.x > low.x && Low.y < high.y && High.y > low.y;
	}
};

struct StateArrow
{
	uint32_t Id = 0, From = 0, To = 0;
	vec2 Aside{0.0f}, Bow{0.0f}; // From the line between the middles, in points.
	float Sign = 0.5f;           // Where on it the round sign sits, from 0 to 1 like the two below.
	float Leaves = 0, Comes = 1; // Where it crosses the edges of its boxes.
	vec2 Start{0.0f}, Handle{0.0f}, End{0.0f};

	bool IsSeen() const { return Leaves < Comes; } // Else its boxes lie too close to each other.
	vec2 At(float along) const;
	std::vector<vec2> Line() const; // What is seen of it.
	// Between two boxes that may be drawn larger or smaller: `unit` times.
	void Lay(const StateBox& from, const StateBox& to, float unit = 1);
};

// `arrows`: with their Id, From and To. `sign`: the radius of the round signs, which keep away from each other. None
// for the arrow `plain`.
void LayArrows(std::vector<StateArrow>& arrows, std::span<const StateBox> boxes, float sign, uint32_t plain);

// The corner for something new of that size: as near to `wish` as it covers no box, arrow or sign. A place that
// `isSeen` may be somewhat farther away than one that is not. `step`: of the grid it stands on.
vec2 FindFreePlace(vec2 wish, vec2 size, float step, std::span<const StateBox> boxes,
	std::span<const StateArrow> arrows, float sign, const std::function<bool(vec2)>& isSeen);

// A condition with one more parameter to ask for: "Speed > 0.2 and Aiming". None: it asks for that already.
std::optional<std::string> AskForToo(
	const AnimationGraph& graph, const std::string& condition, const GraphParameter& asked);

} // namespace Engine::Editor
