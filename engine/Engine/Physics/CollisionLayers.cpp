#include "Engine/Physics/CollisionLayers.h"

#include <algorithm>

namespace Engine
{

CollisionLayers::CollisionLayers(const std::vector<CollisionLayer>& layers)
	: m_Names(1),
	  m_Meets(layers.size() + 1, ~0ull)
{
	for (const CollisionLayer& layer : layers)
		m_Names.push_back(layer.Name);
	for (size_t i = 0; i < layers.size(); i++)
		for (const std::string& name : layers[i].Ignores)
		{
			const size_t other = static_cast<size_t>(std::ranges::find(m_Names, name) - m_Names.begin());
			if (other == m_Names.size())
				continue;
			m_Meets[i + 1] &= ~(1ull << other);
			m_Meets[other] &= ~(1ull << (i + 1));
		}
}

std::optional<uint64_t> CollisionLayers::Find(std::string_view name) const
{
	const auto found = std::ranges::find(m_Names, name);
	return found == m_Names.end() ? std::nullopt : std::optional(1ull << (found - m_Names.begin()));
}

uint64_t CollisionLayers::MetBy(uint64_t members) const
{
	uint64_t meets = 0;
	for (size_t i = 0; i < m_Meets.size(); i++)
		if (members >> i & 1)
			meets |= m_Meets[i];
	return meets;
}

JPH::ObjectLayer CollisionLayers::SetOf(uint64_t members, bool moves)
{
	const auto found =
		std::ranges::find_if(m_Sets, [&](const Set& set) { return set.Members == members && set.Moves == moves; });
	if (found == m_Sets.end())
	{
		m_Sets.push_back({members, MetBy(members), moves});
		return static_cast<JPH::ObjectLayer>(m_Sets.size() - 1);
	}
	return static_cast<JPH::ObjectLayer>(found - m_Sets.begin());
}

} // namespace Engine
