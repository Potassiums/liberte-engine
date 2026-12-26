#include "Editor/Window/Animation/GraphLook.h"

#include <array>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

ImU32 ColorOf(GraphSort sort)
{
	return sort == GraphSort::Pose     ? IM_COL32(226, 229, 233, 255)
		   : sort == GraphSort::Number ? IM_COL32(122, 172, 136, 255)
		   : sort == GraphSort::Vec3   ? IM_COL32(148, 138, 206, 255)
		   : sort == GraphSort::Quat   ? IM_COL32(98, 170, 190, 255)
									   : IM_COL32(196, 146, 112, 255);
}

Icon IconOf(GraphNodeKind kind)
{
	constexpr std::array icons = {Icon::Person, Icon::Animation, Icon::Ruler, Icon::Axes, Icon::States, Icon::Check,
		Icon::Target, Icon::List, Icon::Clock, Icon::Eye, Icon::Limb, Icon::Details, Icon::Code};
	static_assert(icons.size() == static_cast<size_t>(GraphNodeKind::Count));
	return icons[static_cast<size_t>(kind)];
}

Icon IconOf(GraphFamily family)
{
	constexpr std::array icons = {Icon::Person, Icon::Animation, Icon::Axes, Icon::Details};
	static_assert(icons.size() == static_cast<size_t>(GraphFamily::Count));
	return icons[static_cast<size_t>(family)];
}

std::string PercentText(float share)
{
	return std::format("{:.0f} %", std::round(share * 100) + 0.0f);
}

} // namespace Engine::Editor::Ui
