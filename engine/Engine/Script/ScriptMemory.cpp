#include "Engine/Script/ScriptMemory.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace Engine
{

// Only addresses are taken, no memory. Of an address Lua uses the lower 32 bits, so with a base at a multiple of 4 GB
// they are the same in every run, wherever the system puts it.
static constexpr size_t s_Alignment = size_t(4) << 30;
static constexpr size_t s_Region =
	(ScriptMemory::Most + ScriptMemory::Reserve) * 2; // Room for blocks that came back and wait to be used again.
static constexpr size_t s_CommitStep = size_t(1) << 20;

static std::byte* TakeAddresses(size_t size)
{
#ifdef _WIN32
	return static_cast<std::byte*>(VirtualAlloc(nullptr, size, MEM_RESERVE, PAGE_NOACCESS));
#else
	void* memory = mmap(nullptr, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	return memory == MAP_FAILED ? nullptr : static_cast<std::byte*>(memory);
#endif
}

static bool Commit(std::byte* at, size_t size)
{
#ifdef _WIN32
	return VirtualAlloc(at, size, MEM_COMMIT, PAGE_READWRITE) != nullptr;
#else
	return mprotect(at, size, PROT_READ | PROT_WRITE) == 0;
#endif
}

ScriptMemory::ScriptMemory()
	: m_Reserved(TakeAddresses(s_Alignment + s_Region))
{
	if (m_Reserved)
		m_Base = m_Reserved + (s_Alignment - reinterpret_cast<uintptr_t>(m_Reserved) % s_Alignment) % s_Alignment;
}

ScriptMemory::~ScriptMemory()
{
	if (!m_Reserved)
		return;
#ifdef _WIN32
	VirtualFree(m_Reserved, 0, MEM_RELEASE);
#else
	munmap(m_Reserved, s_Alignment + s_Region);
#endif
}

// Steps of 16 bytes up to 1 KB, and above that four sizes to each doubling.
ScriptMemory::SizeClass ScriptMemory::ClassOf(size_t size)
{
	if (size <= 1024)
	{
		const size_t steps = std::max<size_t>((size + 15) / 16, 1);
		return {steps, steps * 16};
	}
	const size_t half = std::bit_floor(size - 1), step = half / 4;
	const size_t steps = (size - half + step - 1) / step;
	return {64 + (std::bit_width(half) - 11) * 4 + steps, half + steps * step};
}

// A block that came back is only ever used for others of its size, so scripts can use up the addresses with little
// memory in use. The last ones are kept for the engine as well.
size_t ScriptMemory::End() const
{
	return m_Most > Most ? s_Region : s_Region - Reserve;
}

void* ScriptMemory::Take(const SizeClass& size)
{
	if (!m_Base || m_Used + size.Bytes > m_Most)
		return nullptr;
	if (void*& free = m_Free[size.Index])
	{
		void* block = free;
		std::memcpy(&free, block, sizeof(free));
		m_Used += size.Bytes;
		return block;
	}
	if (m_Next + size.Bytes > End())
		return nullptr;
	if (m_Next + size.Bytes > m_Committed)
	{
		const size_t end = std::min((m_Next + size.Bytes + s_CommitStep - 1) / s_CommitStep * s_CommitStep, s_Region);
		if (!Commit(m_Base + m_Committed, end - m_Committed))
			return nullptr;
		m_Committed = end;
	}
	void* block = m_Base + m_Next;
	m_Next += size.Bytes;
	m_Used += size.Bytes;
	return block;
}

void* ScriptMemory::Change(void* block, size_t oldSize, size_t newSize)
{
	if (block && newSize > 0 && ClassOf(oldSize).Index == ClassOf(newSize).Index)
		return block;
	void* now = nullptr;
	if (newSize > 0)
	{
		if (newSize > Most)
			return nullptr;
		now = Take(ClassOf(newSize));
		if (!now)
			return nullptr;
		if (block)
			std::memcpy(now, block, std::min(oldSize, newSize));
	}
	if (block)
	{
		const SizeClass old = ClassOf(oldSize);
		std::memcpy(block, &m_Free[old.Index], sizeof(void*));
		m_Free[old.Index] = block;
		m_Used -= old.Bytes;
	}
	return now;
}

} // namespace Engine
