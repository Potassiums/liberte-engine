#pragma once
// glTF 2.0 files, as text (.gltf) or in one piece (.glb).
#include "Engine/Assets/Asset.h"

namespace Engine
{

// Meshes, the tree of nodes, materials, textures, cameras and lights. Of the extensions: KHR_lights_punctual,
// KHR_materials_emissive_strength, KHR_materials_unlit, KHR_mesh_quantization and KHR_texture_transform.
AssetImporter MakeGltfImporter();

} // namespace Engine
