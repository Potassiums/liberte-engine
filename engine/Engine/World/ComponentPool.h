#pragma once
// All components of one type in one world. The type is known only by its description, so that a plugin's components are
// stored exactly like the engine's.
//
// The entities are in an EnTT sparse set; the components lie beside it in pages, in the same order. Pages don't move,
// so a component keeps its address when others are added. When one is removed the last takes its place.
#include "Engine/Reflect/Type.h"
#include "Engine/World/Entity.h"

#include <entt/entity/sparse_set.hpp>

#include <memory>
#include <new>

namespace Engine
{

class ComponentPool
{
public:
	explicit ComponentPool(const Type& type);
	~ComponentPool();
	ComponentPool(const ComponentPool&) = delete;
	ComponentPool& operator=(const ComponentPool&) = delete;

	size_t Count() const { return m_Entities.size(); }
	bool Has(Entity entity) const { return m_Entities.contains(entity); }
	Entity EntityAt(size_t index) const { return m_Entities.data()[index]; }
	void* At(size_t index) const { return m_Pages[index / s_PageCount].get() + index % s_PageCount * m_Type.Size; }
	void* TryGet(Entity entity) const { return Has(entity) ? At(m_Entities.index(entity)) : nullptr; }

	// With its default value. The entity must not have one yet.
	void* Add(Entity entity);
	void Remove(Entity entity);

private:
	static constexpr size_t s_PageCount = 256;
	struct Free
	{
		std::align_val_t Alignment;
		void operator()(std::byte* memory) const { ::operator delete(memory, Alignment); }
	};

	const Type& m_Type;
	entt::basic_sparse_set<Entity> m_Entities;
	std::vector<std::unique_ptr<std::byte, Free>> m_Pages;
};

} // namespace Engine
