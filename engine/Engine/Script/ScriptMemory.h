#pragma once
// The memory of one Lua state. It gives out the same places in the same order in every run, because Lua sorts tables
// whose keys are tables or functions by where these lie: only so `pairs` goes through them in the same order. It is
// also what keeps a script from taking all there is.
#include <array>
#include <cstddef>

namespace Engine
{

class ScriptMemory
{
public:
	static constexpr size_t Most = size_t(512) << 20;

	ScriptMemory();
	~ScriptMemory();
	ScriptMemory(const ScriptMemory&) = delete;
	ScriptMemory& operator=(const ScriptMemory&) = delete;

	// As realloc: null for a new block, 0 to let go of one. Null when there is no more.
	void* Change(void* block, size_t oldSize, size_t newSize);
	size_t Used() const { return m_Used; }

private:
	static constexpr size_t s_ClassCount = 64 + 20 * 4 + 1;
	struct SizeClass
	{
		size_t Index = 0;
		size_t Bytes = 0;
	};
	static SizeClass ClassOf(size_t size);
	void* Take(const SizeClass& size);

	std::byte* m_Reserved = nullptr;
	std::byte* m_Base = nullptr;
	size_t m_Committed = 0;
	size_t m_Next = 0; // What lies behind it was never given out.
	size_t m_Used = 0;
	std::array<void*, s_ClassCount> m_Free{}; // Blocks that came back, each with the address of the next in it.
};

} // namespace Engine
