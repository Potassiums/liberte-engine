#pragma once
// Turns a model into entities: one with the model's name, and below it one for each of its nodes.
#include "Engine/Assets/Model.h"
#include "Engine/World/Transform.h"

namespace Engine
{

// `create(name, parent)` makes an entity and returns it, `add(entity, component)` gives it a component. So the editor
// can do it as a step that can be undone, and a game directly.
template <class Create, class Add>
Entity PlaceModel(const Model& model, const std::string& name, Create&& create, Add&& add)
{
	const Entity whole = create(name, Entity::None);
	add(whole, Transform{});
	std::vector<Entity> entities;
	for (const ModelNode& node : model.Nodes)
	{
		const Entity parent = node.Parent < 0 ? whole : entities[static_cast<size_t>(node.Parent)];
		const Entity entity = create(node.Name, parent);
		entities.push_back(entity);
		add(entity, Transform{node.Place.Position, node.Place.Rotation, node.Place.Scale});
		if (node.Mesh)
			add(entity, MeshRenderer{node.Mesh, {}, true});
		std::visit(
			[&](const auto& extra)
			{
				if constexpr (!std::is_same_v<std::decay_t<decltype(extra)>, std::monostate>)
					add(entity, extra);
			},
			node.Extra);
	}
	return whole;
}

inline Entity PlaceModel(World& world, const Model& model, const std::string& name)
{
	return PlaceModel(
		model, name, [&](const std::string& called, Entity parent) { return world.Create(called, parent); },
		[&](Entity entity, const auto& component) { world.Add(entity, component); });
}

} // namespace Engine
