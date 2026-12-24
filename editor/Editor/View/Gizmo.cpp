#include "Editor/View/Gizmo.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Engine::Editor
{

namespace
{

constexpr float Pi = std::numbers::pi_v<float>;
constexpr float Near = 8; // How many points near the pointer has to come.

struct PartAxis
{
	int Axis = 0; // Of an arrow its own, of a square the one it lacks.
	bool IsSquare = false;
};

PartAxis AxisOf(GizmoPart part)
{
	const int number = static_cast<int>(part) - 1;
	return {number % 3, number >= 3 && number < 6};
}

float SmoothStep(float from, float to, float value)
{
	const float t = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
	return t * t * (3 - 2 * t);
}

float DistanceToLine(vec2 point, vec2 a, vec2 b)
{
	const vec2 way = b - a;
	const float square = glm::dot(way, way);
	const float share = square > 0 ? std::clamp(glm::dot(point - a, way) / square, 0.0f, 1.0f) : 0;
	return glm::distance(point, a + way * share);
}

bool IsInside(vec2 point, const std::array<vec2, 4>& corners)
{
	int sides = 0;
	for (size_t i = 0; i < 4; i++)
	{
		const vec2 way = corners[(i + 1) % 4] - corners[i], to = point - corners[i];
		sides += way.x * to.y - way.y * to.x > 0 ? 1 : -1;
	}
	return std::abs(sides) == 4;
}

// Where the pointer is on a plane. None: nowhere, or too far off to mean anything.
std::optional<vec3> OnPlane(const ViewPicture& picture, vec2 pointer, vec3 through, vec3 normal)
{
	const Ray ray = picture.RayAt(pointer);
	const float down = glm::dot(ray.Direction, normal);
	if (!(std::abs(down) >= 1e-4f)) // Nor where the pointer is no number.
		return {};
	const float distance = glm::dot(through - ray.From, normal) / down;
	const float farthest = std::max(40.0f, 12 * glm::distance(through, ray.From));
	if (!(distance > 0 && distance <= farthest))
		return {};
	return ray.From + ray.Direction * distance;
}

// How far along an axis it is.
std::optional<float> OnAxis(const ViewPicture& picture, vec2 pointer, vec3 through, vec3 axis)
{
	// On the plane through the axis that is seen best.
	const vec3 normal = glm::cross(axis, glm::cross(picture.ToEye(through), axis));
	if (glm::length(normal) < 1e-5f)
		return {};
	const std::optional<vec3> hit = OnPlane(picture, pointer, through, glm::normalize(normal));
	return hit ? std::optional(glm::dot(*hit - through, axis)) : std::nullopt;
}

// How much of each axis there is in it. They need not be square to each other.
vec3 SharesOf(vec3 way, const std::array<vec3, 3>& axes)
{
	const mat3 matrix(axes[0], axes[1], axes[2]);
	if (std::abs(glm::determinant(matrix)) < 1e-3f)
		return {glm::dot(way, axes[0]), glm::dot(way, axes[1]), glm::dot(way, axes[2])};
	return glm::inverse(matrix) * way;
}

float InSteps(float value, float from, float step) // Counted from a zero that lies `from` before it.
{
	return step > 0 ? std::round((from + value) / step) * step - from : value;
}

std::array<vec3, 3> AxesOf(const quat& rotation)
{
	const mat3 matrix = glm::mat3_cast(rotation);
	return {matrix[0], matrix[1], matrix[2]};
}

// Square to the axis, and as near to the next one as that can be: where the angles around it are counted from.
vec3 Beside(const std::array<vec3, 3>& axes, int axis)
{
	const vec3 normal = axes[static_cast<size_t>(axis)];
	for (const int other : {(axis + 1) % 3, (axis + 2) % 3})
	{
		const vec3 way = axes[static_cast<size_t>(other)];
		const vec3 beside = way - normal * glm::dot(way, normal);
		if (glm::length(beside) > 0.03f)
			return glm::normalize(beside);
	}
	return glm::normalize(glm::cross(normal, std::abs(normal.x) < 0.8f ? vec3(1, 0, 0) : vec3(0, 1, 0)));
}

} // namespace

void Describe(EnumBuilder<GizmoTool>& type)
{
	type.Name("GizmoTool")
		.Value("Select", GizmoTool::Select)
		.Value("Move", GizmoTool::Move)
		.Value("Rotate", GizmoTool::Rotate)
		.Value("Scale", GizmoTool::Scale);
}

void Describe(EnumBuilder<GizmoAxes>& type)
{
	type.Name("GizmoAxes")
		.Value("Global", GizmoAxes::Global)
		.Value("Local", GizmoAxes::Local)
		.Value("Parent", GizmoAxes::Parent)
		.Value("Gimbal", GizmoAxes::Gimbal)
		.Value("View", GizmoAxes::View)
		.Value("Cursor", GizmoAxes::Cursor);
}

void Describe(EnumBuilder<GizmoPivot>& type)
{
	type.Name("GizmoPivot")
		.Value("Median", GizmoPivot::Median)
		.Value("Bounds", GizmoPivot::Bounds)
		.Value("Main", GizmoPivot::Main)
		.Value("Each", GizmoPivot::Each)
		.Value("Cursor", GizmoPivot::Cursor);
}

void Describe(StructBuilder<GizmoSnapping>& type)
{
	type.Name("GizmoSnapping");
	type.Field("MovesInSteps", &GizmoSnapping::MovesInSteps, {.Note = "Holding Ctrl turns it around"});
	type.Field("RotatesInSteps", &GizmoSnapping::RotatesInSteps);
	type.Field("ScalesInSteps", &GizmoSnapping::ScalesInSteps);
	type.Field("CountsFromZero", &GizmoSnapping::CountsFromZero,
		{.Note = "True: steps are counted from the world's zero. False: from where things stand"});
	type.Field("MoveStep", &GizmoSnapping::MoveStep, {.Unit = "m", .Min = 0.0001});
	type.Field("RotateStep", &GizmoSnapping::RotateStep, {.Unit = "degrees", .Min = 0.01, .Max = 180});
	type.Field("ScaleStep", &GizmoSnapping::ScaleStep, {.Min = 0.0001});
}

GizmoPlace PlaceGizmo(std::span<const GizmoThing> things, const Bounds& bounds, GizmoTool tool, GizmoAxes axes,
	GizmoPivot pivot, const Placement& cursor, const quat& view)
{
	const GizmoThing& main = things.back();
	vec3 median(0);
	for (const GizmoThing& thing : things)
		median += thing.Place.Position / static_cast<float>(things.size());

	GizmoPlace place;
	place.Pivot = pivot;
	place.At = pivot == GizmoPivot::Cursor                        ? cursor.Position
			   : pivot == GizmoPivot::Main                        ? main.Place.Position
			   : pivot == GizmoPivot::Bounds && !bounds.IsEmpty() ? bounds.Center()
																  : median;
	// Sizes have no order as angles have.
	place.Kind = tool == GizmoTool::Scale && axes == GizmoAxes::Gimbal ? GizmoAxes::Local : axes;
	switch (place.Kind)
	{
	case GizmoAxes::Global:
		break;
	case GizmoAxes::Local:
		place.Axes = AxesOf(main.Place.Rotation);
		break;
	case GizmoAxes::Parent:
		place.Axes = AxesOf(main.ParentRotation);
		break;
	case GizmoAxes::Gimbal:
	{
		// It turns around Z first, then X, then Y: so Y stays, Y takes X along, and both take Z.
		const vec3 degrees = ToEulerDegrees(glm::conjugate(main.ParentRotation) * main.Place.Rotation);
		place.Axes = {main.ParentRotation * FromEulerDegrees({0, degrees.y, 0}) * vec3(1, 0, 0),
			main.ParentRotation * vec3(0, 1, 0),
			main.ParentRotation * FromEulerDegrees({degrees.x, degrees.y, 0}) * vec3(0, 0, 1)};
		break;
	}
	case GizmoAxes::View:
		place.Axes = AxesOf(view);
		break;
	case GizmoAxes::Cursor:
		place.Axes = AxesOf(cursor.Rotation);
		break;
	}
	return place;
}

vec3 GizmoStand::NormalOf(int lacking) const
{
	const size_t one = static_cast<size_t>(lacking + 1) % 3, two = static_cast<size_t>(lacking + 2) % 3;
	const vec3 normal = glm::cross(Place.Axes[one], Place.Axes[two]);
	const float length = glm::length(normal);
	return length < 0.03f ? vec3(0) : normal / length; // Then they are one line.
}

std::array<vec3, 4> GizmoStand::Square(int lacking) const
{
	const vec3 one = Place.Axes[static_cast<size_t>(lacking + 1) % 3] * Size;
	const vec3 two = Place.Axes[static_cast<size_t>(lacking + 2) % 3] * Size;
	const auto corner = [&](float x, float y) { return Place.At + one * x + two * y; };
	return {corner(SquareFrom, SquareFrom), corner(SquareTo, SquareFrom), corner(SquareTo, SquareTo),
		corner(SquareFrom, SquareTo)};
}

vec3 GizmoStand::RingAt(int axis, float angle) const
{
	const vec3 beside = Beside(Place.Axes, axis);
	return beside * std::cos(angle) + glm::cross(Place.Axes[static_cast<size_t>(axis)], beside) * std::sin(angle);
}

bool GizmoStand::IsRingSeen(int axis, float angle, const ViewPicture& picture) const
{
	return glm::dot(RingAt(axis, angle), picture.ToEye(Place.At)) > -0.1f;
}

std::optional<GizmoStand> GizmoStand::Of(
	GizmoTool tool, const GizmoPlace& place, const ViewPicture& picture, float length)
{
	const float nearest = picture.Eye.Lens.Kind == Projection::Orthographic ? 0 : 0.15f;
	if (tool == GizmoTool::Select || !(picture.DepthOf(place.At) >= nearest))
		return {};
	GizmoStand stand;
	stand.Tool = tool;
	stand.Place = place;
	stand.Length = length;
	stand.Size = length * picture.MetresPerPoint(place.At);
	const vec3 toEye = picture.ToEye(place.At);
	for (int axis = 0; axis < 3; axis++)
	{
		const auto arrow = static_cast<size_t>(GizmoPart::X) + static_cast<size_t>(axis);
		const float facing = std::abs(glm::dot(place.Axes[static_cast<size_t>(axis)], toEye));
		stand.Shown[arrow] = tool == GizmoTool::Rotate ? 1.0f : 1 - SmoothStep(0.975f, 0.992f, facing);
		if (tool == GizmoTool::Move)
			stand.Shown[arrow + 3] = SmoothStep(0.1f, 0.22f, std::abs(glm::dot(stand.NormalOf(axis), toEye)));
	}
	stand.Shown[static_cast<size_t>(GizmoPart::All)] = tool == GizmoTool::Rotate ? 0.0f : 1.0f;
	return stand;
}

GizmoPart GizmoStand::PartAt(const ViewPicture& picture, vec2 pointer, float scale) const
{
	const std::optional<vec2> middle = picture.PointOf(Place.At);
	if (!middle)
		return GizmoPart::None;
	const auto isShown = [&](GizmoPart part) { return Shown[static_cast<size_t>(part)] > 0.5f; };
	const auto partOf = [](GizmoPart first, int axis)
	{ return static_cast<GizmoPart>(static_cast<int>(first) + axis); };
	GizmoPart best = GizmoPart::None;
	float least = Near * scale;
	if (Tool == GizmoTool::Rotate)
	{
		constexpr int Pieces = 96;
		for (int axis = 0; axis < 3; axis++)
		{
			std::optional<vec2> last;
			for (int i = 0; i <= Pieces; i++)
			{
				const float angle = static_cast<float>(i) * 2 * Pi / Pieces;
				const std::optional<vec2> here = IsRingSeen(axis, angle, picture)
													 ? picture.PointOf(Place.At + RingAt(axis, angle) * Size * Ring)
													 : std::nullopt;
				if (here && last)
					if (const float distance = DistanceToLine(pointer, *last, *here); distance < least)
					{
						least = distance;
						best = partOf(GizmoPart::X, axis);
					}
				last = here;
			}
		}
		return best;
	}
	if (isShown(GizmoPart::All) && glm::distance(pointer, *middle) < 9 * scale)
		return GizmoPart::All;
	for (int axis = 0; axis < 3; axis++)
	{
		const vec3 way = Place.Axes[static_cast<size_t>(axis)] * Size;
		const std::optional<vec2> from = picture.PointOf(Place.At + way * ArrowFrom);
		const std::optional<vec2> to = picture.PointOf(Place.At + way);
		if (!isShown(partOf(GizmoPart::X, axis)) || !from || !to)
			continue;
		if (const float distance = DistanceToLine(pointer, *from, *to); distance < least)
		{
			least = distance;
			best = partOf(GizmoPart::X, axis);
		}
	}
	if (best != GizmoPart::None && least < 4 * scale)
		return best;                               // Right on an arrow; else a square beside it goes first.
	for (int lacking = 2; lacking >= 0; lacking--) // The one that is drawn last lies on top.
	{
		if (!isShown(partOf(GizmoPart::YZ, lacking)))
			continue;
		std::array<vec2, 4> seen;
		bool isWhole = true;
		const std::array<vec3, 4> corners = Square(lacking);
		for (size_t i = 0; i < 4; i++)
		{
			const std::optional<vec2> corner = picture.PointOf(corners[i]);
			isWhole = isWhole && corner;
			seen[i] = corner.value_or(vec2(0));
		}
		if (isWhole && IsInside(pointer, seen))
			return partOf(GizmoPart::YZ, lacking);
	}
	return best;
}

Placement Apply(const GizmoChange& change, const GizmoPlace& gizmo, const Placement& place)
{
	const bool isOwn = gizmo.Kind == GizmoAxes::Local;
	const std::array<vec3, 3> axes = isOwn ? AxesOf(place.Rotation) : gizmo.Axes;
	const vec3 about = gizmo.Pivot == GizmoPivot::Each ? place.Position : gizmo.At;
	Placement out = place;
	for (size_t i = 0; i < 3; i++)
		out.Position += axes[i] * change.Move[static_cast<int>(i)];
	if (change.Turn != 0)
	{
		const quat turn = glm::angleAxis(glm::radians(change.Turn), axes[static_cast<size_t>(change.Axis)]);
		out.Position = about + turn * (out.Position - about);
		out.Rotation = glm::normalize(turn * place.Rotation);
	}
	if (change.Scale != vec3(1))
	{
		const auto scaled = [&](vec3 way)
		{
			const vec3 shares = SharesOf(way, axes) * change.Scale;
			return axes[0] * shares.x + axes[1] * shares.y + axes[2] * shares.z;
		};
		// Only a thing's own axes can be stretched. Along others, each of its own is as much longer as it becomes
		// there.
		const std::array<vec3, 3> own = AxesOf(place.Rotation);
		for (int i = 0; i < 3; i++)
			out.Scale[i] *= isOwn ? change.Scale[i] : glm::length(scaled(own[static_cast<size_t>(i)]));
		if (gizmo.Pivot != GizmoPivot::Each)
		{
			// All go apart in the same way, along the axes of the main one.
			const vec3 shares = SharesOf(out.Position - about, gizmo.Axes) * change.Scale;
			out.Position = about + gizmo.Axes[0] * shares.x + gizmo.Axes[1] * shares.y + gizmo.Axes[2] * shares.z;
		}
	}
	return out;
}

std::optional<GizmoDrag> GizmoDrag::Begin(
	const GizmoStand& stand, GizmoPart part, const ViewPicture& picture, vec2 pointer, std::vector<GizmoThing> things)
{
	if (part == GizmoPart::None || things.empty())
		return {};
	GizmoDrag drag;
	drag.m_Stand = stand;
	drag.m_Part = part;
	drag.m_Things = std::move(things);
	drag.m_Pointer = pointer;
	const auto [axis, isSquare] = AxisOf(part);
	const vec3 at = stand.Place.At;
	const vec3 way = part == GizmoPart::All ? vec3(0) : stand.Place.Axes[static_cast<size_t>(axis)];
	drag.m_Change.Axis = part == GizmoPart::All ? 0 : axis;
	drag.m_Normal = part == GizmoPart::All ? picture.Eye.Rotation * vec3(0, 0, 1)
					: isSquare             ? stand.NormalOf(axis)
										   : way;

	if (stand.Tool == GizmoTool::Rotate)
	{
		const vec3 toEye = picture.ToEye(at), beside = stand.RingAt(axis, 0), onwards = stand.RingAt(axis, Pi / 2);
		// Seen well from the front, the pointer's angle on the ring counts; from its edge, its way along the ring.
		const std::optional<vec3> hit =
			std::abs(glm::dot(way, toEye)) > 0.3f ? OnPlane(picture, pointer, at, way) : std::nullopt;
		if (hit)
			drag.m_Angle = std::atan2(glm::dot(*hit - at, onwards), glm::dot(*hit - at, beside));
		else
		{
			// Where the ring is nearest to the eye: at its ends it would lead into the depth.
			const float front = std::atan2(glm::dot(toEye, onwards), glm::dot(toEye, beside));
			const auto seen = [&](float angle)
			{ return picture.PointOf(at + stand.RingAt(axis, angle) * stand.Size * GizmoStand::Ring); };
			const std::optional<vec2> a = seen(front - 0.05f), b = seen(front + 0.05f);
			const vec2 along = a && b ? *b - *a : vec2(1, 0);
			drag.m_Along = glm::length(along) > 0 ? glm::normalize(along) : vec2(1, 0);
			drag.m_Reach = stand.Length * GizmoStand::Ring;
			drag.m_Angle = front;
		}
		drag.m_GrabbedAngle = drag.m_Angle;
	}
	else if (part != GizmoPart::All && !isSquare)
	{
		const std::optional<float> along = OnAxis(picture, pointer, at, way);
		if (!along)
			return {};
		drag.m_Grabbed.x = *along;
	}
	else if (stand.Tool == GizmoTool::Move)
	{
		const std::optional<vec3> hit = OnPlane(picture, pointer, at, drag.m_Normal);
		if (!hit)
			return {};
		drag.m_Grabbed = *hit;
	}
	return drag;
}

bool GizmoDrag::Pull(const ViewPicture& picture, const Hand& hand, const GizmoSnapping& snapping)
{
	switch (m_Stand.Tool)
	{
	case GizmoTool::Move:
		return PullMove(picture, hand, snapping);
	case GizmoTool::Rotate:
		return PullTurn(picture, hand, snapping);
	case GizmoTool::Scale:
		return PullScale(picture, hand, snapping);
	case GizmoTool::Select:
		break;
	}
	return false;
}

bool GizmoDrag::PullMove(const ViewPicture& picture, const Hand& hand, const GizmoSnapping& snapping)
{
	const std::array<vec3, 3>& axes = m_Stand.Place.Axes;
	const vec3 at = m_Stand.Place.At;
	const auto [axis, isSquare] = AxisOf(m_Part);
	const bool isLine = m_Part != GizmoPart::All && !isSquare;
	vec3 shares(0);
	if (isLine)
	{
		const std::optional<float> along = OnAxis(picture, hand.Pointer, at, axes[static_cast<size_t>(axis)]);
		if (!along)
			return false;
		shares[axis] = *along - m_Grabbed.x;
	}
	else
	{
		const std::optional<vec3> hit = OnPlane(picture, hand.Pointer, at, m_Normal);
		if (!hit)
			return false;
		shares = SharesOf(*hit - m_Grabbed, axes);
		if (isSquare)
			shares[axis] = 0;
	}
	if (snapping.MovesInSteps != hand.TurnsSnapping)
	{
		const float step = snapping.MoveStep * (hand.IsFine ? 0.1f : 1.0f);
		const vec3 stood = snapping.CountsFromZero ? SharesOf(m_Things.back().Place.Position, axes) : vec3(0);
		for (int i = 0; i < 3; i++)
			if (m_Part == GizmoPart::All || (isLine ? i == axis : i != axis))
				shares[i] = InSteps(shares[i], stood[i], step);
	}
	m_Change.Move = shares;
	return true;
}

bool GizmoDrag::PullTurn(const ViewPicture& picture, const Hand& hand, const GizmoSnapping& snapping)
{
	const vec3 at = m_Stand.Place.At;
	if (m_Reach > 0)
		m_Turned = glm::dot(hand.Pointer - m_Pointer, m_Along) / m_Reach;
	else
	{
		const std::optional<vec3> hit = OnPlane(picture, hand.Pointer, at, m_Normal);
		if (!hit)
			return false;
		const float x = glm::dot(*hit - at, m_Stand.RingAt(m_Change.Axis, 0));
		const float y = glm::dot(*hit - at, m_Stand.RingAt(m_Change.Axis, Pi / 2));
		if (std::hypot(x, y) <= m_Stand.Size * 0.05f)
			return false; // In the very middle it has no angle.
		const float angle = std::atan2(y, x);
		m_Turned += std::remainder(angle - m_Angle, 2 * Pi);
		m_Angle = angle;
	}
	const bool hasSteps = snapping.RotatesInSteps != hand.TurnsSnapping;
	const float step = hasSteps ? snapping.RotateStep * (hand.IsFine ? 0.2f : 1.0f) : 0;
	m_Change.Turn = InSteps(glm::degrees(m_Turned), 0, step);
	return true;
}

bool GizmoDrag::PullScale(const ViewPicture& picture, const Hand& hand, const GizmoSnapping& snapping)
{
	constexpr float Least = 0.01f; // Never to nothing nor inside out.
	float times = 1;
	if (m_Part == GizmoPart::All)
	{
		const vec2 way = hand.Pointer - m_Pointer;
		times += (way.x - way.y) / m_Stand.Length;
	}
	else
	{
		const std::optional<float> along =
			OnAxis(picture, hand.Pointer, m_Stand.Place.At, m_Stand.Place.Axes[static_cast<size_t>(m_Change.Axis)]);
		if (!along)
			return false;
		times += (*along - m_Grabbed.x) / (m_Stand.Size * GizmoStand::CubeAt); // The cube stays under the pointer.
	}
	const bool hasSteps = snapping.ScalesInSteps != hand.TurnsSnapping;
	const float step = hasSteps ? snapping.ScaleStep * (hand.IsFine ? 0.1f : 1.0f) : 0;
	times = 1 + InSteps(times - 1, 0, step);
	if (times < Least)
		times = step > 0 ? std::max(Least, 1 - step * std::floor((1 - Least) / step)) : Least;
	m_Change.Scale = vec3(1);
	if (m_Part == GizmoPart::All)
		m_Change.Scale = vec3(times);
	else
		m_Change.Scale[m_Change.Axis] = times;
	return true;
}

GizmoPlace GizmoDrag::Place() const
{
	GizmoPlace place = m_Stand.Place;
	const std::array<vec3, 3> axes = place.Axes;
	if (m_Stand.Tool == GizmoTool::Move && place.Pivot != GizmoPivot::Cursor)
		place.At += axes[0] * m_Change.Move.x + axes[1] * m_Change.Move.y + axes[2] * m_Change.Move.z;
	if (m_Stand.Tool == GizmoTool::Rotate && place.Kind == GizmoAxes::Local)
		for (vec3& axis : place.Axes)
			axis = glm::angleAxis(glm::radians(m_Change.Turn), axes[static_cast<size_t>(m_Change.Axis)]) * axis;
	return place;
}

std::vector<GizmoThing> GizmoDrag::Things() const
{
	std::vector<GizmoThing> things = m_Things;
	for (GizmoThing& thing : things)
		thing.Place = Apply(m_Change, m_Stand.Place, thing.Place);
	return things;
}

} // namespace Engine::Editor
