#pragma once
// Assets the engine brings along: simple shapes, a metre in size, a grey material, and one with lines that show how
// large things are.
#include "Engine/Assets/Asset.h"

namespace Engine
{

// The parts of a file that does not exist. Its id is the same for all time, and so are theirs.
inline constexpr AssetId s_BuiltInFile = {0x656e67696e650001};
inline AssetId BuiltInMesh(std::string_view name) // Cube, Sphere, Plane, Cylinder or Cone.
{
	return PartId(s_BuiltInFile, "Mesh", name);
}

std::unique_ptr<AssetFile> OpenBuiltIn();

} // namespace Engine
