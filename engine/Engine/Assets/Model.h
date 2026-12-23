#pragma once
#include "Engine/Assets/Asset.h"
#include "Engine/Math/Math.h"
#include "Engine/Render/Components.h"

#include <variant>

namespace Engine
{

struct ModelNode
{
	std::string Name;
	int Parent = -1; // Comes before its children.
	Placement Place;
	std::string Joint; // Of the model's skeleton, that it follows. Its place is then as the joint rests, in the model.
	AssetId Mesh;
	std::variant<std::monostate, Camera, DirectionalLight, PointLight, SpotLight> Extra;
};

struct ModelAnimation
{
	std::string Name;
	AssetId Clip;
};

// The scene in a file: how its meshes, lights and cameras stand to each other.
struct Model
{
	static constexpr const char* s_AssetKind = "Model";
	std::vector<ModelNode> Nodes;
	AssetId Skeleton; // If there is one.
	std::vector<ModelAnimation> Animations;
};

} // namespace Engine
