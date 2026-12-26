#include "Engine/World/ComponentRegistry.h"

#include "Engine/Core/Text.h"

#include <algorithm>
#include <format>

namespace Engine
{

namespace
{

std::string NameFor(std::string_view owner, std::string_view type)
{
	return owner.empty() ? std::string(type) : std::format("{}/{}", owner, type);
}

} // namespace

Result<const ComponentType*> ComponentRegistry::Add(const Type& type, std::string_view owner)
{
	if (type.Kind != TypeKind::Struct)
		return Error{std::format("{} is no struct, so it cannot be a component", type.Name)};
	if (const Result<void> good = CheckType(type); !good)
		return good.GetError();
	const std::string name = NameFor(owner, type.Name);
	if (const ComponentType* other = Find(name); other && other->Name == name)
		return Error{std::format("there already is a component '{}'", name)};
	if (const ComponentType* same = FindKey(type.Key))
		return Error{std::format("'{}' and '{}' are the same C++ type", name, same->Name)};

	const uint32_t index = static_cast<uint32_t>(m_Types.size());
	m_Types.push_back(std::make_unique<ComponentType>(ComponentType{name, std::string(owner), index, type}));
	m_ByKey[type.Key] = index;
	return m_Types.back().get();
}

void ComponentRegistry::Remove(const ComponentType& type)
{
	const uint32_t index = type.Index;
	assert(index < m_Types.size() && m_Types[index].get() == &type);
	m_ByKey.erase(type.Description.Key);
	m_Types[index].reset();
}

const ComponentType* ComponentRegistry::Find(std::string_view name) const
{
	for (const auto& type : m_Types)
		if (type && type->Name == name)
			return type.get();
	for (const auto& type : m_Types)
		if (type && !name.empty() && name == FormerNameOf(*type))
			return type.get();
	return nullptr;
}

std::string ComponentRegistry::FormerNameOf(const ComponentType& type)
{
	return type.Description.FormerName.empty() ? "" : NameFor(type.Owner, type.Description.FormerName);
}

std::string ComponentRegistry::NameNow(std::string_view name) const
{
	const ComponentType* type = Find(name);
	return type ? type->Name : std::string(name);
}

const ComponentType* ComponentRegistry::FindKey(uint64_t key) const
{
	const auto found = m_ByKey.find(key);
	return found == m_ByKey.end() ? nullptr : m_Types[found->second].get();
}

std::vector<const ComponentType*> ComponentRegistry::All() const
{
	std::vector<const ComponentType*> all;
	for (const auto& type : m_Types)
		if (type)
			all.push_back(type.get());
	std::ranges::sort(all, {}, &ComponentType::Name);
	return all;
}

std::string ComponentRegistry::DescribeUnknown(std::string_view name) const
{
	std::vector<std::string> names;
	for (const ComponentType* type : All())
		names.push_back(type->Name);
	return std::format("unknown component '{}'.{} {}", name, Suggest(name, names),
		names.empty() ? "There are none" : "There are " + JoinWords(names));
}

} // namespace Engine
