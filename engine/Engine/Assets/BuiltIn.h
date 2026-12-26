#pragma once
// Assets the engine brings along: simple shapes, a metre in size, a grey material, one with lines that show how large
// things are, and the font Inter.
#include "Engine/Assets/Asset.h"

namespace Engine
{

// The parts of a file that does not exist. Its id is the same for all time, and so are theirs.
inline constexpr AssetId s_BuiltInFile = {0x656e67696e650001};
inline AssetId BuiltInMesh(std::string_view name) // Cube, Sphere, Plane, Cylinder or Cone.
{
	return PartId(s_BuiltInFile, "Mesh", name);
}
inline AssetId BuiltInFont(std::string_view name) // "Inter" or "Inter SemiBold".
{
	return PartId(s_BuiltInFile, "Font", name);
}

std::unique_ptr<AssetFile> OpenBuiltIn();

} // namespace Engine
