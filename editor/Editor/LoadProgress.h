#pragma once
// What the editor is busy with from its start until a project can be worked on, for whoever shows it to the user.
#include <cstdint>
#include <string>

namespace Engine::Editor
{

enum class LoadStep : uint8_t
{
	Graphics,
	Shaders,
	Plugins,
	Assets,
	Scene,
	Ready,
};

struct LoadProgress
{
	LoadStep Step = LoadStep::Graphics;
	size_t Done = 0, All = 0; // None at all: nothing is counted.
	std::string Detail = {};  // Seen where there is no count: the scene's name.
};

} // namespace Engine::Editor
