#pragma once
// For panels that show something as a picture of their own, which belongs to no scene.
#include "Engine/Math/Math.h"

#include <nvrhi/nvrhi.h>

#include <memory>

namespace Engine
{
struct Texture;
}

namespace Engine::Editor::Ui
{

// Light from all around, as in a photographer's room: a large soft light above, a narrow one at the right, dark walls.
std::shared_ptr<const Texture> MakeRoom();

// A picture in the screen's numbers, as the interface that shows it. False: there is no memory left.
bool MakePicture(nvrhi::IDevice* device, uvec2 size, nvrhi::TextureHandle& texture, nvrhi::FramebufferHandle& target);

} // namespace Engine::Editor::Ui
