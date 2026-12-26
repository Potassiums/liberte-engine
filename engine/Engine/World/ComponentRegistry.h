#pragma once
// Which kinds of components there are. Each is registered once, by its description (Reflect/Type.h); files, inspector,
// Lua and the automation interface all follow from that.
#include "Engine/Reflect/Type.h"

#include <memory>
#include <unordered_map>

namespace Engine
{

struct ComponentType
{
	std::string Name;   // "Light", or "example.terrain/Brush" when a plugin brought it.
	std::string Owner;  // The plugin's id; empty for the engine's own.
	uint32_t Index = 0; // Never used again for another, so it can name a place in an array.
	Type Description;
};

class ComponentRegistry
{
public:
	ComponentRegistry() = default;
	ComponentRegistry(const ComponentRegistry&) = delete;
	ComponentRegistry& operator=(const ComponentRegistry&) = delete;

	// T has to be a described struct.
	template <class T>
	Result<const ComponentType*> Add(std::string_view owner = {})
	{
		return Add(TypeOf<T>(), owner);
	}
	Result<const ComponentType*> Add(const Type& type, std::string_view owner = {});
	// Every World has to let go of the type first: World::KeepAll.
	void Remove(const ComponentType& type);

	// By the name it has, or had.
	const ComponentType* Find(std::string_view name) const;
	// The one it has now. What nobody here knows keeps its name.
	std::string NameNow(std::string_view name) const;
	static std::string FormerNameOf(const ComponentType& type); // Empty: it has always had the one it has.
	template <class T>
	const ComponentType* Find() const
	{
		return FindKey(TypeKey<T>);
	}
	const ComponentType* FindKey(uint64_t key) const; // TypeKey<T>
	// In order of their names.
	std::vector<const ComponentType*> All() const;
	// "unknown component 'Lihgt'. Did you mean 'Light'? There are ..."
	std::string DescribeUnknown(std::string_view name) const;

private:
	std::vector<std::unique_ptr<ComponentType>> m_Types; // By index; empty where one was removed.
	std::unordered_map<uint64_t, uint32_t> m_ByKey;
};

} // namespace Engine
