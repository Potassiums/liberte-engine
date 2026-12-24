#include "Editor/Animation/StateArrows.h"

#include "Editor/Animation/GraphCopy.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <limits>
#include <tuple>

namespace Engine::Editor
{

namespace
{

constexpr float s_Between = 24; // Arrows between the same two states are that far apart, at least.
constexpr int s_Steps = 28;     // Of a curve.

float LengthOf(vec2 way)
{
	return glm::length(way);
}

} // namespace

float StateBox::DistanceTo(vec2 point) const
{
	const vec2 out = glm::abs(point - Middle()) - (High - Low) / 2.0f + Rounding;
	return LengthOf(glm::max(out, vec2(0))) + std::min(std::max(out.x, out.y), 0.0f) - Rounding;
}

vec2 StateArrow::At(float along) const
{
	const float rest = 1 - along;
	return rest * rest * Start + 2 * rest * along * Handle + along * along * End;
}

std::vector<vec2> StateArrow::Line() const
{
	const int steps = Bow == vec2(0) ? 1 : s_Steps;
	std::vector<vec2> line;
	for (int i = 0; i <= steps; i++)
		line.push_back(At(Leaves + (Comes - Leaves) * float(i) / float(steps)));
	return line;
}

void StateArrow::Lay(const StateBox& from, const StateBox& to, float unit)
{
	Start = from.Middle() + Aside * unit;
	End = to.Middle() + Aside * unit;
	Handle = (Start + End) / 2.0f + 2.0f * Bow * unit;
	// Where it crosses an edge, from the inside of the box outwards.
	const auto edge = [&](const StateBox& box, bool isEnd)
	{
		const auto isIn = [&](float along) { return box.DistanceTo(At(isEnd ? 1 - along : along)) < 0; };
		float low = 0, high = 0;
		while (high < 1 && isIn(high))
		{
			low = high;
			high += 1 / 64.0f;
		}
		for (int i = 0; i < 12; i++)
			(isIn((low + high) / 2) ? low : high) = (low + high) / 2;
		return isEnd ? 1 - high : high;
	};
	Leaves = edge(from, false);
	Comes = edge(to, true);
}

void LayArrows(std::vector<StateArrow>& arrows, std::span<const StateBox> boxes, float sign, uint32_t plain)
{
	const float between = std::max(s_Between, 2 * sign + 4);
	const auto boxOf = [&](uint32_t id) -> const StateBox& { return *std::ranges::find(boxes, id, &StateBox::Id); };
	std::vector<vec2> signs;
	for (size_t i = 0; i < arrows.size(); i++)
	{
		StateArrow& arrow = arrows[i];
		const StateBox &from = boxOf(arrow.From), &to = boxOf(arrow.To);
		// Those between the same two, whichever way they go, lie side by side.
		int before = 0, all = 0;
		const StateArrow* first = nullptr;
		for (size_t k = 0; k < arrows.size(); k++)
			if (std::minmax(arrows[k].From, arrows[k].To) == std::minmax(arrow.From, arrow.To))
			{
				if (k < i && before++ == 0)
					first = &arrows[k];
				all++;
			}
		const bool isTurned = arrow.From > arrow.To;
		const vec2 way = isTurned ? from.Middle() - to.Middle() : to.Middle() - from.Middle(),
				   aside = vec2(-way.y, way.x) / std::max(LengthOf(way), 1.0f);
		const auto reach = [&](const StateBox& box) { return glm::dot(glm::abs(aside), (box.High - box.Low) / 2.0f); };
		const float most = std::max(4.0f, std::min(reach(from), reach(to)) - 9),
					step = all > 1 ? std::min(between, 2 * most / float(all - 1)) : 0;
		// Round a box that is in the way: as little as it takes, and all of them alike.
		const auto isClear = [&](float margin)
		{
			return std::ranges::none_of(boxes,
				[&](const StateBox& box)
				{
					if (box.Id == arrow.From || box.Id == arrow.To)
						return false;
					for (float along = arrow.Leaves; along <= arrow.Comes; along += 1 / 40.0f)
						if (box.DistanceTo(arrow.At(along)) < margin)
							return true;
					return false;
				});
		};
		if (first)
			arrow.Bow = first->Bow;
		else
			for (const float by : {0.0f, 30.0f, -30.0f, 55.0f, -55.0f, 85.0f, -85.0f, 120.0f, -120.0f, 160.0f, -160.0f,
					 210.0f, -210.0f, 0.0f})
			{
				arrow.Bow = aside * by;
				arrow.Lay(from, to);
				if (isClear(by == 0 ? 3 : 8 + float(all - 1) * step / 2))
					break;
			}
		arrow.Aside = aside * (float(before) - float(all - 1) / 2) * step;
		arrow.Lay(from, to);

		arrow.Sign = (arrow.Leaves + arrow.Comes) / 2;
		if (arrow.Id == plain)
			continue;
		// In the middle, or as near to it as other signs and boxes let it.
		const float length = std::max(1.0f, LengthOf(arrow.At(arrow.Comes) - arrow.At(arrow.Leaves))) /
							 std::max(arrow.Comes - arrow.Leaves, 0.01f),
					margin = (sign + 4) / length, middle = arrow.Sign;
		for (int k = 0; k < 16; k++)
		{
			const float along = middle + float(k % 2 ? (k + 1) / 2 : -k / 2) * 9 / length;
			if (k > 0 && (along < arrow.Leaves + margin || along > arrow.Comes - margin - 11 / length))
				continue;
			const vec2 at = arrow.At(along);
			if (std::ranges::any_of(signs, [&](vec2 other) { return LengthOf(other - at) < 2 * sign + 2; }) ||
				(arrow.IsSeen() &&
					std::ranges::any_of(boxes, [&](const StateBox& box) { return box.DistanceTo(at) < sign; })))
				continue;
			arrow.Sign = along;
			break;
		}
		signs.push_back(arrow.At(arrow.Sign));
	}
}

vec2 FindFreePlace(vec2 wish, vec2 size, float step, std::span<const StateBox> boxes,
	std::span<const StateArrow> arrows, float sign, const std::function<bool(vec2)>& isSeen)
{
	constexpr int reach = 40;
	constexpr float gap = 8, farther = 300;
	static const std::vector<vec2> ways = [] // The nearest ones first.
	{
		std::vector<vec2> all;
		for (int y = -reach; y <= reach; y++)
			for (int x = -reach; x <= reach; x++)
				all.push_back(vec2(x, y));
		std::ranges::stable_sort(all, {}, [](vec2 way) { return glm::dot(way, way); });
		return all;
	}();
	const float grid = std::max(step, 1.0f), by = std::ceil(20 / grid) * grid;
	const vec2 at = glm::round(wish / grid) * grid;
	std::vector<std::vector<vec2>> lines;
	std::vector<vec2> signs;
	for (const StateArrow& arrow : arrows)
	{
		signs.push_back(arrow.At(arrow.Sign));
		if (arrow.IsSeen())
			lines.push_back(arrow.Line());
	}
	const auto isFree = [&](vec2 corner)
	{
		const StateBox own{0, corner - gap, corner + size + gap};
		const auto isCrossed = [&](const std::vector<vec2>& line)
		{
			for (size_t i = 0; i + 1 < line.size(); i++)
			{
				const float length = LengthOf(line[i + 1] - line[i]);
				for (float along = 0; along <= length; along += 4)
					if (own.DistanceTo(line[i] + (line[i + 1] - line[i]) * (along / std::max(length, 0.01f))) < 0)
						return true;
			}
			return false;
		};
		return std::ranges::none_of(boxes, [&](const StateBox& box) { return box.IsOver(own.Low, own.High); }) &&
			   std::ranges::none_of(signs, [&](vec2 one) { return own.DistanceTo(one) < sign; }) &&
			   std::ranges::none_of(lines, isCrossed);
	};
	vec2 best = at;
	float most = std::numeric_limits<float>::max();
	bool isAny = false;
	for (const vec2 way : ways)
	{
		const float away = by * LengthOf(way);
		if (away > most)
			break;
		const vec2 corner = at + way * by;
		const bool shows = isSeen(corner);
		if ((!shows && isAny) || !isFree(corner))
			continue;
		best = corner;
		if (shows)
			break;
		isAny = true;
		most = away + farther;
	}
	return best;
}

std::optional<std::string> AskForToo(
	const AnimationGraph& graph, const std::string& condition, const GraphParameter& asked)
{
	std::string now = condition;
	while (!now.empty() && std::isspace(static_cast<unsigned char>(now.back())))
		now.pop_back();
	const bool isNumber = asked.Kind == ParameterKind::Number;
	const std::string asks = isNumber ? asked.Name + " > 0" : asked.Name;
	if (now.empty())
		return asks;
	const std::vector<FormulaName> names = FormulaNamesOf(graph, true);
	if (!Formula::Read(now, names)) // It may stop in the middle: "Grounded and", "Speed >".
	{
		for (const std::string& more : {asks, asked.Name})
			if (const std::string whole = now + " " + more; Formula::Read(whole, names))
				return whole;
	}
	else if (!isNumber && Uses(now, asked.Name))
		return {};
	const auto isOfName = [](char letter)
	{ return std::isalnum(static_cast<unsigned char>(letter)) || letter == '_' || letter == '.'; };
	for (size_t at = isNumber ? now.find(asks) : std::string::npos; at != std::string::npos;
		at = now.find(asks, at + 1))
		if ((at == 0 || !isOfName(now[at - 1])) && (at + asks.size() == now.size() || !isOfName(now[at + asks.size()])))
			return {};
	// "a or b" goes into brackets, since "and" binds more strongly.
	int depth = 0;
	bool isLoose = false;
	std::string word;
	for (const char letter : now + " ")
	{
		if (std::isalnum(static_cast<unsigned char>(letter)) || letter == '_')
		{
			word += letter;
			continue;
		}
		isLoose |= depth == 0 && (IsSameName(word, "or") || IsSameName(word, "if") || letter == '|');
		depth += letter == '(' ? 1 : letter == ')' ? -1 : 0;
		word.clear();
	}
	return (isLoose ? "(" + now + ")" : now) + " and " + asks;
}

} // namespace Engine::Editor
