#include "Editor/Window/Icons.h"

#include "Editor/Window/Theme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <span>
#include <vector>

namespace Engine::Editor::Ui
{

namespace
{

struct IconShape
{
	const char* Name;
	const char* Path;
};

constexpr std::array s_Shapes = {IconShape{"None", ""},
#define ENGINE_EDITOR_ICON_SHAPE(name, path) IconShape{#name, path},
	ENGINE_EDITOR_ICONS(ENGINE_EDITOR_ICON_SHAPE)
#undef ENGINE_EDITOR_ICON_SHAPE
};
static_assert(s_Shapes.size() == static_cast<size_t>(Icon::Count));

struct IconPart
{
	enum class Kind : uint8_t
	{
		Filled,
		Line,
		Outline,
	};
	Kind How = Kind::Filled;
	bool IsConvex = false;
	bool IsAccent = false;
	float Width = 1.7f;
	float Opacity = 1;
	std::vector<ImVec2> Points;
};

bool IsConvex(std::span<const ImVec2> points)
{
	float sign = 0;
	for (size_t i = 0; i < points.size(); i++)
	{
		const ImVec2 a = points[i], b = points[(i + 1) % points.size()], c = points[(i + 2) % points.size()];
		const float cross = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
		if (std::abs(cross) < 1e-4f)
			continue;
		if (sign * cross < 0)
			return false;
		sign = cross;
	}
	return true;
}

float AreaOf(std::span<const ImVec2> points)
{
	float sum = 0;
	for (size_t i = 0; i < points.size(); i++)
	{
		const ImVec2 a = points[i], b = points[(i + 1) % points.size()];
		sum += a.x * b.y - b.x * a.y;
	}
	return sum;
}

float DistanceBetween(ImVec2 a, ImVec2 b)
{
	return std::abs(a.x - b.x) + std::abs(a.y - b.y);
}

// Reads one path of IconPaths.h.
class PathReader
{
public:
	explicit PathReader(const char* text)
		: m_At(text)
	{
	}

	std::vector<IconPart> Read()
	{
		while (const char word = NextWord())
			Do(word);
		return std::move(m_Parts);
	}

private:
	static constexpr float s_Radians = 3.14159265f / 180;

	char NextWord()
	{
		while (*m_At == ' ')
			m_At++;
		return *m_At ? *m_At++ : '\0';
	}
	float Number()
	{
		char* end = nullptr;
		const float value = std::strtof(m_At, &end);
		m_At = end;
		return value;
	}
	ImVec2 Point()
	{
		const float x = Number();
		return {x, Number()};
	}
	void Add(ImVec2 point)
	{
		if (m_Path.empty() || DistanceBetween(m_Path.back(), point) > 0.02f)
			m_Path.push_back(point);
	}
	void Finish(IconPart::Kind how)
	{
		if (how != IconPart::Kind::Line && m_Path.size() > 2 && DistanceBetween(m_Path.front(), m_Path.back()) < 0.05f)
			m_Path.pop_back();
		// Dear ImGui smooths the outer edge of what goes round clockwise.
		if (how == IconPart::Kind::Filled && AreaOf(m_Path) < 0)
			std::ranges::reverse(m_Path);
		if (m_Path.size() > 1)
			m_Parts.push_back({how, IsConvex(m_Path), m_IsAccent, m_Width, m_Opacity, m_Path});
		m_Path.clear();
	}
	void Arc(ImVec2 middle, float radius, float from, float to)
	{
		const int steps = std::max(4, static_cast<int>(std::abs(to - from) / (radius < 3 ? 30 : 15)));
		for (int i = 0; i <= steps; i++)
		{
			const float angle = (from + (to - from) * float(i) / float(steps)) * s_Radians;
			Add({middle.x + radius * std::cos(angle), middle.y + radius * std::sin(angle)});
		}
	}
	void Gear(ImVec2 middle, float outer, float inner, int teeth)
	{
		const float step = 360.0f / float(teeth);
		for (int i = 0; i < teeth; i++)
			for (const auto& [share, radius] : {ImVec2(-0.31f, inner), {-0.2f, outer}, {0.2f, outer}, {0.31f, inner}})
			{
				const float angle = (float(i) + share) * step * s_Radians;
				Add({middle.x + radius * std::cos(angle), middle.y + radius * std::sin(angle)});
			}
	}
	void Curve(ImVec2 a, ImVec2 b, ImVec2 to)
	{
		constexpr int steps = 10;
		const ImVec2 from = m_Path.empty() ? ImVec2() : m_Path.back();
		for (int i = 1; i <= steps; i++)
			Add(OnCurve(from, a, b, to, float(i) / steps));
	}

	static ImVec2 OnCurve(ImVec2 from, ImVec2 a, ImVec2 b, ImVec2 to, float t)
	{
		const float u = 1 - t, w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
		return {w0 * from.x + w1 * a.x + w2 * b.x + w3 * to.x, w0 * from.y + w1 * a.y + w2 * b.y + w3 * to.y};
	}

	void Do(char word)
	{
		switch (word)
		{
		case 'm':
			m_Path.clear();
			Add(Point());
			break;
		case 'l':
			Add(Point());
			break;
		case 'q': // The same curve as one with two handles, each two thirds of the way to the one.
		{
			const ImVec2 from = m_Path.empty() ? ImVec2() : m_Path.back(), handle = Point(), to = Point();
			const auto toHandle = [&](ImVec2 end)
			{ return ImVec2(end.x + (handle.x - end.x) * 2 / 3, end.y + (handle.y - end.y) * 2 / 3); };
			Curve(toHandle(from), toHandle(to), to);
			break;
		}
		case 'c':
		{
			const ImVec2 a = Point(), b = Point();
			Curve(a, b, Point());
			break;
		}
		case 'a':
		{
			const ImVec2 middle = Point();
			const float radius = Number(), from = Number();
			Arc(middle, radius, from, Number());
			break;
		}
		case 'g':
		{
			const ImVec2 middle = Point();
			const float outer = Number(), inner = Number();
			Gear(middle, outer, inner, static_cast<int>(Number()));
			break;
		}
		case 'r':
		{
			const ImVec2 at = Point(), size = Point();
			m_Path = {at, {at.x + size.x, at.y}, {at.x + size.x, at.y + size.y}, {at.x, at.y + size.y}};
			break;
		}
		case 'f':
			Finish(IconPart::Kind::Filled);
			break;
		case 's':
			Finish(IconPart::Kind::Line);
			break;
		case 'z':
			Finish(IconPart::Kind::Outline);
			break;
		case 'w':
			m_Width = Number();
			break;
		case 'o':
			m_Opacity = Number();
			break;
		case 'h':
			m_IsAccent = true;
			break;
		default:
			IM_ASSERT(false && "no such word in an icon's path");
		}
	}

	const char* m_At;
	std::vector<ImVec2> m_Path;
	float m_Width = 1.7f, m_Opacity = 1;
	bool m_IsAccent = false;
	std::vector<IconPart> m_Parts;
};

const std::vector<IconPart>& PartsOf(Icon icon)
{
	static std::array<std::vector<IconPart>, static_cast<size_t>(Icon::Count)> s_Parts;
	std::vector<IconPart>& parts = s_Parts[static_cast<size_t>(icon)];
	if (parts.empty())
		parts = PathReader(s_Shapes[static_cast<size_t>(icon)].Path).Read();
	return parts;
}

// An outline with its corners rounded.
std::vector<ImVec2> Rounded(std::span<const ImVec2> points, float radius)
{
	std::vector<ImVec2> rounded;
	for (size_t i = 0; i < points.size(); i++)
	{
		const ImVec2 before = points[(i + points.size() - 1) % points.size()], at = points[i],
					 after = points[(i + 1) % points.size()];
		const float in = std::hypot(at.x - before.x, at.y - before.y), out = std::hypot(after.x - at.x, after.y - at.y),
					reach = std::min({radius, in / 2, out / 2});
		if (reach <= 0)
			continue;
		const ImVec2 from{at.x + (before.x - at.x) * reach / in, at.y + (before.y - at.y) * reach / in},
			to{at.x + (after.x - at.x) * reach / out, at.y + (after.y - at.y) * reach / out};
		constexpr int steps = 6;
		for (int step = 0; step <= steps; step++)
		{
			const float t = float(step) / steps, u = 1 - t;
			rounded.push_back(
				{u * u * from.x + 2 * u * t * at.x + t * t * to.x, u * u * from.y + 2 * u * t * at.y + t * t * to.y});
		}
	}
	return rounded;
}

} // namespace

const char* NameOf(Icon icon)
{
	return icon < Icon::Count ? s_Shapes[static_cast<size_t>(icon)].Name : "";
}

Icon FindIcon(std::string_view name)
{
	const auto found = std::ranges::find_if(s_Shapes, [&](const IconShape& shape) { return shape.Name == name; });
	return found == s_Shapes.end() ? Icon::None : static_cast<Icon>(found - s_Shapes.begin());
}

void DrawIcon(ImDrawList* list, Icon icon, ImVec2 at, float size, ImU32 color)
{
	if (icon == Icon::None || icon >= Icon::Count || (color & IM_COL32_A_MASK) == 0)
		return;
	const ImVec2 low = list->GetClipRectMin(), high = list->GetClipRectMax();
	if (at.x > high.x || at.y > high.y || at.x + size < low.x || at.y + size < low.y)
		return;
	const float scale = size / 24;
	at = {std::floor(at.x + 0.5f), std::floor(at.y + 0.5f)};
	for (const IconPart& part : PartsOf(icon))
	{
		for (const ImVec2& point : part.Points)
			list->PathLineTo({at.x + point.x * scale, at.y + point.y * scale});
		const ImU32 own = part.IsAccent ? (s_Colors.AccentHot & ~IM_COL32_A_MASK) | (color & IM_COL32_A_MASK) : color;
		const ImU32 ink = Fade(own, part.Opacity);
		if (part.How != IconPart::Kind::Filled)
			list->PathStroke(ink, std::max(1.0f, part.Width * scale),
				part.How == IconPart::Kind::Outline ? ImDrawFlags_Closed : ImDrawFlags_None);
		else if (part.IsConvex)
			list->PathFillConvex(ink);
		else
			list->PathFillConcave(ink);
	}
}

void DrawFolder(ImDrawList* list, ImVec2 at, float size, const FolderLook& look)
{
	constexpr ImU32 dark = IM_COL32(28, 30, 33, 255);
	const ImU32 front = look.Color ? look.Color | IM_COL32_A_MASK : IM_COL32(139, 147, 157, 255),
				behind = Mixed(front, dark, 0.36f);
	const auto lit = [&](ImU32 color) { return Mixed(color, IM_COL32_WHITE, look.Light); };
	const float unit = size / 24, radius = 1.9f * unit;
	// Its straight edges lie on whole pixels, so that a small one is as sharp as a large one.
	const auto x = [&](float value) { return std::floor(at.x + value * unit + 0.5f); };
	const auto y = [&](float value) { return std::floor(at.y + value * unit + 0.5f); };
	const float left = x(2.4f), right = x(21.6f), top = y(4.8f), low = y(19.2f), shoulder = std::max(top + 1, y(7.1f)),
				tab = at.x + 9.7f * unit;
	const std::vector<ImVec2> body = Rounded(
		std::array<ImVec2, 6>{
			{{left, top}, {tab, top}, {tab + shoulder - top, shoulder}, {right, shoulder}, {right, low}, {left, low}}},
		radius);
	list->AddConcavePolyFilled(body.data(), int(body.size()), lit(look.IsOpen ? behind : front));
	if (look.IsOpen)
	{
		const float lip = std::max(shoulder + 1, y(10.6f));
		const std::vector<ImVec2> flap = Rounded(std::array<ImVec2, 4>{{{at.x + 5.4f * unit, lip},
													 {at.x + 23.6f * unit, lip}, {at.x + 21 * unit, low}, {left, low}}},
			radius);
		list->AddConvexPolyFilled(flap.data(), int(flap.size()), lit(front));
	}
	const float brightness = BrightnessOf(front);
	if (brightness < 0.05f) // Or it would be lost on a dark panel.
		list->AddPolyline(
			body.data(), int(body.size()), lit(Mixed(front, IM_COL32_WHITE, 0.32f)), 1.0f, ImDrawFlags_Closed);
	const float mark = std::floor(size * 0.33f);
	if (look.Mark != Icon::None && !look.IsOpen && mark >= Pixels(11))
		DrawIcon(list, look.Mark, {(left + right - mark) / 2, (shoulder + low - mark) / 2}, mark,
			brightness < 0.18f ? IM_COL32(236, 239, 243, 255) : dark);
}

} // namespace Engine::Editor::Ui
