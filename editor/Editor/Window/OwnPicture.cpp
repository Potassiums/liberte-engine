#include "Editor/Window/OwnPicture.h"

#include "Engine/Assets/Texture.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Engine::Editor::Ui
{

std::shared_ptr<const Texture> MakeRoom()
{
	const auto edge = [](float value, float at, float softness)
	{ return std::clamp((value - at) / softness + 0.5f, 0.0f, 1.0f); };
	const auto room = std::make_shared<Texture>();
	room->Light = HdrImage(512, 256);
	for (uint32_t y = 0; y < room->Light.Height; y++)
		for (uint32_t x = 0; x < room->Light.Width; x++)
		{
			constexpr float pi = std::numbers::pi_v<float>;
			const float around = (float(x) + 0.5f) / float(room->Light.Width) * 2 * pi - pi,
						down = (float(y) + 0.5f) / float(room->Light.Height) * pi;
			const vec3 to(std::sin(around) * std::sin(down), std::cos(down), -std::cos(around) * std::sin(down));
			float light = 0.1f + 0.16f * (to.y * 0.5f + 0.5f);
			if (to.y > 0.05f)
				light += 2.6f * edge(0.62f - std::abs(to.x / to.y + 0.35f), 0, 0.12f) *
						 edge(0.5f - std::abs(to.z / to.y - 0.55f), 0, 0.12f);
			if (to.x > 0.05f)
				light += 1.1f * edge(0.16f - std::abs(to.z / to.x - 0.35f), 0, 0.06f) *
						 edge(0.9f - std::abs(to.y / to.x), 0, 0.1f);
			const float color[] = {light, light, light * 1.03f};
			std::ranges::copy(color, room->Light.Pixels.begin() + std::ptrdiff_t(y * room->Light.Width + x) * 3);
		}
	return room;
}

bool MakePicture(nvrhi::IDevice* device, uvec2 size, nvrhi::TextureHandle& texture, nvrhi::FramebufferHandle& target)
{
	texture = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("Picture of a panel")
			.setWidth(size.x)
			.setHeight(size.y)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	if (!texture)
		return false;
	target = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(texture));
	return true;
}

} // namespace Engine::Editor::Ui
