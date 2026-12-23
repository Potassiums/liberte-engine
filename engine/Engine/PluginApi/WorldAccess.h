#pragma once
// How a plugin sees a world: entities, their tree and their components, by C++ type. Its own components and the
// engine's (Engine/World/Transform.h, Engine/Render/Components.h, ...) are asked for in the same way.
#include "Engine/Core/Id.h"
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"
#include "Engine/World/Entity.h"

#include <array>
#include <functional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace Engine
{

// To look only.
class WorldView
{
public:
	virtual ~WorldView() = default;

	virtual Entity Find(EntityId id) const = 0; // None if there is none.
	virtual EntityId IdOf(Entity entity) const = 0;
	virtual const std::string& NameOf(Entity entity) const = 0;
	virtual Entity ParentOf(Entity entity) const = 0; // None: a root.
	// In the order of the outliner. Entity::None: the roots.
	virtual std::vector<Entity> ChildrenOf(Entity entity) const = 0;
	// The entity and everything below it, parents first. None: the whole world.
	virtual std::vector<Entity> InOrder(Entity from = Entity::None) const = 0;
	// From its own space to the world's, through all its parents.
	virtual mat4 PlaceOf(Entity entity) const = 0;

	// Null when it has none, or when no such component is registered.
	template <class T>
	const T* TryGet(Entity entity) const
	{
		return static_cast<const T*>(TryGetComponent(entity, TypeKey<T>));
	}
	// Calls run(entity, const First&, const Rest&...) for every entity that has all of them.
	template <class First, class... Rest, class Run>
	void Each(Run&& run) const
	{
		const std::array<uint64_t, 1 + sizeof...(Rest)> types = {TypeKey<First>, TypeKey<Rest>...};
		EachComponent(types, [&](Entity entity, std::span<void* const> components)
			{ Call<const First, const Rest...>(run, entity, components, std::index_sequence_for<First, Rest...>()); });
	}

protected:
	virtual const void* TryGetComponent(Entity entity, uint64_t type) const = 0;
	virtual void EachComponent(std::span<const uint64_t> types,
		const std::function<void(Entity entity, std::span<void* const> components)>& run) const = 0;

	template <class... T, class Run, size_t... I>
	static void Call(Run& run, Entity entity, std::span<void* const> components, std::index_sequence<I...>)
	{
		run(entity, *static_cast<T*>(components[I])...);
	}
};

// The world of a game that runs. A scene in the editor is not changed like this but by commands: EditorPlugin.h.
class WorldAccess : public WorldView
{
public:
	using WorldView::Each;
	using WorldView::TryGet;

	virtual Entity Create(std::string name, Entity parent = Entity::None) = 0;
	virtual void Destroy(Entity entity) = 0; // With everything below it.

	template <class T>
	T* TryGet(Entity entity)
	{
		return const_cast<T*>(std::as_const(*this).template TryGet<T>(entity));
	}
	// Null when no such component is registered. One that is there already is replaced.
	template <class T>
	T* Set(Entity entity, T value = {})
	{
		T* component = static_cast<T*>(AddComponent(entity, TypeKey<T>));
		if (component)
			*component = std::move(value);
		return component;
	}
	template <class T>
	void Remove(Entity entity)
	{
		RemoveComponent(entity, TypeKey<T>);
	}
	// run(entity, First&, Rest&...). It may add components and remove those of the entity it was called with, but not
	// of others, and it must not destroy entities.
	template <class First, class... Rest, class Run>
	void Each(Run&& run)
	{
		const std::array<uint64_t, 1 + sizeof...(Rest)> types = {TypeKey<First>, TypeKey<Rest>...};
		EachComponent(types, [&](Entity entity, std::span<void* const> components)
			{ Call<First, Rest...>(run, entity, components, std::index_sequence_for<First, Rest...>()); });
	}

protected:
	virtual void* AddComponent(Entity entity, uint64_t type) = 0; // The one that is there, if there is one.
	virtual void RemoveComponent(Entity entity, uint64_t type) = 0;
};

} // namespace Engine
