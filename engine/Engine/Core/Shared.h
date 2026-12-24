#pragma once
#include <memory>
#include <utility>

namespace Engine
{

// Something large that many can hold at once. Copying it costs nothing, because nobody can change it in place: who
// wants another one puts a new one in. So two at the same address are equal, and what was made from one (what of it is
// on the graphics card, say) is good for as long as somebody holds it.
template <class T>
class Shared
{
public:
	Shared() = default;
	Shared(T value)
		: m_Value(std::make_shared<const T>(std::move(value)))
	{
	}
	const T& operator*() const
	{
		static const T s_Empty{};
		return m_Value ? *m_Value : s_Empty;
	}
	const T* operator->() const { return &**this; }
	// Null for one that nothing was ever put into.
	const std::shared_ptr<const T>& Pointer() const { return m_Value; }

	bool operator==(const Shared& other) const { return m_Value == other.m_Value || **this == *other; }

private:
	std::shared_ptr<const T> m_Value;
};

} // namespace Engine
