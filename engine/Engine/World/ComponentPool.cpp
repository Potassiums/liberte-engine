#include "Engine/World/ComponentPool.h"

namespace Engine
{

ComponentPool::ComponentPool(const Type& type)
	: m_Type(type)
{
}

ComponentPool::~ComponentPool()
{
	for (size_t i = 0; i < Count(); i++)
		m_Type.Destroy(At(i));
}

void* ComponentPool::Add(Entity entity)
{
	assert(!Has(entity));
	const size_t index = Count();
	if (index / s_PageCount >= m_Pages.size())
	{
		const std::align_val_t alignment{m_Type.Alignment};
		m_Pages.emplace_back(
			static_cast<std::byte*>(::operator new(s_PageCount * m_Type.Size, alignment)), Free{alignment});
	}
	m_Type.Construct(At(index));
	m_Entities.push(entity);
	return At(index);
}

void ComponentPool::Remove(Entity entity)
{
	assert(Has(entity));
	const size_t index = m_Entities.index(entity);
	const size_t last = Count() - 1;
	if (index != last)
		m_Type.MoveAssign(At(index), At(last));
	m_Type.Destroy(At(last));
	m_Entities.erase(entity); // Moves the last entity into the gap, as was just done with its component.
}

} // namespace Engine
