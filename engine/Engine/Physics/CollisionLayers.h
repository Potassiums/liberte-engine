#pragma once
// Which of Jolt's bodies may meet. A body can have colliders in several of the project's layers, so what Jolt calls an
// object layer is here a set of them, made when it is first needed.
#include "Engine/Physics/JoltTypes.h"
#include "Engine/Physics/PhysicsComponents.h"

#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>

#include <optional>
#include <string_view>
#include <vector>

namespace Engine
{

class CollisionLayers final : public JPH::BroadPhaseLayerInterface,
							  public JPH::ObjectVsBroadPhaseLayerFilter,
							  public JPH::ObjectLayerPairFilter
{
public:
	explicit CollisionLayers(const std::vector<CollisionLayer>& layers);

	// One bit for each layer. The lowest is that of what is in none.
	std::optional<uint64_t> Find(std::string_view name) const;
	uint64_t MetBy(uint64_t members) const; // The layers that meet any of these.
	JPH::ObjectLayer SetOf(uint64_t members, bool moves);
	uint64_t MembersOf(JPH::ObjectLayer set) const { return m_Sets[set].Members; }

	JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
	JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer set) const override
	{
		return JPH::BroadPhaseLayer(m_Sets[set].Moves ? 1 : 0);
	}
	bool ShouldCollide(JPH::ObjectLayer set, JPH::BroadPhaseLayer other) const override
	{
		return m_Sets[set].Moves || other == JPH::BroadPhaseLayer(1);
	}
	bool ShouldCollide(JPH::ObjectLayer first, JPH::ObjectLayer second) const override
	{
		return (m_Sets[first].Meets & m_Sets[second].Members) != 0 && (m_Sets[first].Moves || m_Sets[second].Moves);
	}

private:
	struct Set
	{
		uint64_t Members = 0;
		uint64_t Meets = 0;
		bool Moves = false;
	};

	std::vector<std::string> m_Names;
	std::vector<uint64_t> m_Meets; // By the number of the layer; the first is that of none.
	std::vector<Set> m_Sets;
};

} // namespace Engine
