#pragma once
// What a prefab is as an asset. Plugins may have some of their own, such as the levels of another program.
#include "Engine/Assets/Asset.h"
#include "Engine/Core/Json.h"
#include "Engine/Reflect/Type.h"

namespace Engine
{

// The same as in a scene's file, with one entity above all others (docs/PREFABS.md, "In files").
struct Prefab
{
	static constexpr const char* s_AssetKind = "Prefab";
	Json Versions = Json::MakeObject(); // Of each component in it: {"Transform": 1}.
	Json Entities = Json::MakeArray();
};
void Describe(StructBuilder<Prefab>& type);

} // namespace Engine
