// Outlines that are turned round an axis.
#include "Editor/Modelling/FormParts.h"

#include <cmath>

namespace Engine::Editor::Modelling
{

Result<Made> Revolve(std::span<const dvec3> outline, bool isClosed, const dvec3& at, const dvec3& axis,
	const RevolveOptions& turning, const MakeOptions& how)
{
	Sweep sweep;
	sweep.At = at;
	sweep.Axis = Direction(axis);
	if (!(glm::length(sweep.Axis) > 0.5) || !std::isfinite(glm::length(axis)) || !std::isfinite(glm::length(at)))
		return Error{"the axis has no direction"};
	if (!std::isfinite(turning.Degrees) || !std::isfinite(turning.Start) || !std::isfinite(turning.Rise))
		return Error{"the angle is no number"};
	// The outline beside the axis: its farthest point says in which plane.
	double most = 0;
	for (const dvec3& p : outline)
	{
		if (!std::isfinite(glm::length(p)))
			return Error{"a point is nowhere"};
		const dvec3 d = p - at, beside = d - sweep.Axis * glm::dot(d, sweep.Axis);
		if (glm::length(beside) > most)
		{
			most = glm::length(beside);
			sweep.Out = Direction(beside);
		}
	}
	if (most < Same)
		return Error{"the outline lies on the axis"};
	Profile p;
	p.IsClosed = isClosed;
	double off = 0;
	for (const dvec3& v : outline)
	{
		const dvec3 d = v - at;
		const double x = glm::dot(d, sweep.Out), z = glm::dot(d, glm::cross(sweep.Axis, sweep.Out)),
					 r = std::hypot(x, z);
		if (x < -1e-4)
			return Error{"the outline crosses the axis"};
		off = std::max(off, std::abs(z));
		const dvec2 f{r < 1e-5 ? 0 : r, glm::dot(d, sweep.Axis)};
		if (p.At.empty() || glm::length(f - p.At.back()) > 1e-6)
			p.At.push_back(f);
	}
	if (isClosed && p.At.size() > 1 && glm::length(p.At.front() - p.At.back()) <= 1e-6)
		p.At.pop_back();
	p.IsClosed &= p.At.size() > 2;
	if (p.At.size() < 2)
		return Error{"the outline needs at least two points"};

	const bool reaches = !p.IsClosed && p.At.front().x == 0 && p.At.back().x == 0; // From the axis and back to it.
	const bool body = p.IsClosed || reaches || !turning.IsOpen;
	if (!p.IsClosed && !reaches && !turning.IsOpen)
	{
		if (p.At.front().x > 0)
			p.At.insert(p.At.begin(), {0, p.At.front().y});
		if (p.At.back().x > 0)
			p.At.push_back({0, p.At.back().y});
	}
	const size_t n = p.At.size(), pieces = p.Pieces();
	if (body)
	{
		// Between two points on the axis nothing is in the way of the next part: each has to be right by itself.
		for (size_t i = 0; i < pieces; i++)
			for (size_t k = i + 1; k < pieces; k++)
			{
				const dvec2 &a = p.At[i], &b = p.At[(i + 1) % n], &c = p.At[k], &d = p.At[(k + 1) % n];
				const bool next = k == i + 1, before = p.IsClosed && (k + 1) % n == i;
				if (next || before)
				{
					if (Bend(next ? b - a : d - c, next ? d - c : b - a) > 179.999)
						return Error{"the outline goes back on itself"};
					continue;
				}
				const auto side = [](const dvec2& u, const dvec2& v, const dvec2& w) { return Cross2(v - u, w - u); };
				const double s = side(a, b, c), t = side(a, b, d), u = side(c, d, a), v = side(c, d, b);
				if (((s > 0 && t < 0) || (s < 0 && t > 0)) && ((u > 0 && v < 0) || (u < 0 && v > 0)))
					return Error{"the outline crosses itself"};
			}
		const double area = AreaOf(p.At);
		if (std::abs(area) < 1e-10)
			return Error{"the outline encloses nothing"};
		if (area < 0)
			std::reverse(p.At.begin(), p.At.end());
	}
	else
	{ // Only a surface: what is seen of it is the side away from the axis, or from above.
		double outward = 0, up = 0;
		for (size_t i = 0; i < pieces; i++)
		{
			const dvec2 d = p.At[(i + 1) % n] - p.At[i];
			outward += d.y * (p.At[i].x + p.At[(i + 1) % n].x);
			up -= d.x;
		}
		if (std::abs(outward) > 1e-6 * most ? outward < 0 : up < 0)
			std::reverse(p.At.begin(), p.At.end());
	}

	const bool screw = std::abs(turning.Rise) > 1e-6;
	const double full = screw ? 36000 : 360,
				 degrees = std::copysign(std::clamp(std::abs(turning.Degrees), 0.1, full), turning.Degrees);
	sweep.Angle = degrees * Pi / 180;
	sweep.Start = turning.Start * Pi / 180;
	sweep.Rise = screw ? turning.Rise * std::abs(degrees) / 360 : 0;
	sweep.Steps = std::clamp(turning.Steps, int(std::ceil(std::abs(degrees) / 120 - 1e-9)), 4096);

	Maker maker(how, Space::World);
	std::vector<double> bends(pieces);
	for (size_t i = 0; i < pieces; i++)
		if (i || p.IsClosed)
			bends[i] = Bend(p.At[i] - p.At[(i + n - 1) % n], p.At[(i + 1) % n] - p.At[i]);
	const Runs runs = RunsOf(bends, p.IsClosed, turning.Sharp, maker);
	p.Side = runs.Side;
	p.Smooth.resize(pieces);
	if (turning.Smooth)
	{
		std::vector<uint32_t> numbers(runs.Sides);
		for (size_t i = 0; i < pieces; i++)
		{
			const bool level = !screw && std::abs(p.At[(i + 1) % n].y - p.At[i].y) < 1e-9;
			uint32_t& own = numbers[runs.Side[i]];
			if (!runs.Smooth[i] && !level && !own)
				own = maker.Smooth();
			p.Smooth[i] = runs.Smooth[i] ? runs.Smooth[i] : level ? 0 : own;
		}
	}
	Spin(maker, p, sweep);

	if (body && turning.Caps && !sweep.Whole())
	{
		// The outline at both ends; where it touches the axis on its way, it is several.
		std::vector<std::vector<dvec2>> parts(1);
		for (const dvec2& f : p.At)
		{
			parts.back().push_back(f);
			if (!p.IsClosed && f.x == 0 && parts.back().size() > 1)
				parts.push_back({f});
		}
		for (const auto& part : parts)
		{
			if (part.size() < 3)
				continue;
			std::vector<std::array<uint32_t, 3>> flat;
			if (!Triangulate(std::array{part}, flat))
				return Error{"the outline is too narrow in one place for its ends to be isClosed"};
			for (const bool end : {false, true})
			{
				std::vector<std::array<Maker::Corner, 3>> all;
				const bool turned = end != (sweep.Angle > 0); // Seen from there the axis is at the other side.
				for (const auto& t : flat)
				{
					const auto corner = [&](uint32_t i)
					{
						return Maker::Corner{maker.Point(sweep.Place(part[i], end ? sweep.Steps : 0)),
							{turned ? -part[i].x : part[i].x, part[i].y}};
					};
					all.push_back(turned ? std::array{corner(t[0]), corner(t[1]), corner(t[2])}
										 : std::array{corner(t[0]), corner(t[2]), corner(t[1])});
				}
				maker.Triangles(all, runs.Sides + end);
			}
		}
	}
	if (sweep.Rise != 0)
		maker.SplitAlong(at, sweep.Axis);
	Extent box;
	for (const dvec2& f : p.At)
		box.Add({f.x, f.y, 0});
	std::string remark;
	if (off > 1e-3)
		remark = "The line does not lie in one plane with the axis: how far each point is from it counts";
	else if (screw && body && std::abs(degrees) > 360 && std::abs(turning.Rise) < box.Size().y)
		remark = "The windings run into each other: let it rise more";
	return Made{maker.Finish(), std::move(remark)};
}

} // namespace Engine::Editor::Modelling
