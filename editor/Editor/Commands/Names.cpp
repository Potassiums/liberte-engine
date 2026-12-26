#include "Editor/Commands/Names.h"

#include <format>
#include <string_view>
#include <unordered_set>

namespace Engine::Editor
{

std::string FreeName(const World& world, const std::string& name)
{
	std::unordered_set<std::string_view> taken;
	for (const World::OutlineEntry& entry : world.Outline())
		taken.insert(world.NameOf(entry.At));
	std::string free = name;
	for (int i = 2; taken.contains(free); i++)
		free = std::format("{} {}", name, i);
	return free;
}

} // namespace Engine::Editor
