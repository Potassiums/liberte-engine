#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Platform/Window.h"
#include "Engine/Render/GraphicsDevice.h"
#include "Engine/Render/Swapchain.h"
#include "Engine/Render/VulkanFunctions.h"
#include "Engine/Render/VulkanHandles.h"
#include "Render/LitTriangle.h"
#include "Render/ReferenceImage.h"

#include <doctest/doctest.h>

#include <cstdlib>

using namespace Engine;

TEST_SUITE_BEGIN("Render");

TEST_CASE("A lit triangle is drawn without a window")
{
	Result<std::unique_ptr<GraphicsDevice>> device =
		GraphicsDevice::Create({.Adapter = "", .Validation = true, .SurfaceExtensions = {}});
	REQUIRE_MESSAGE(device.IsOk(), device.GetError().Describe());
	nvrhi::IDevice* nvrhi = (*device)->Nvrhi();

	nvrhi::TextureDesc desc;
	desc.width = 640;
	desc.height = 360;
	desc.format = nvrhi::Format::SRGBA8_UNORM;
	desc.isRenderTarget = true;
	desc.debugName = "Picture";
	desc.initialState = nvrhi::ResourceStates::RenderTarget;
	desc.keepInitialState = true;
	const nvrhi::TextureHandle picture = nvrhi->createTexture(desc);
	const nvrhi::FramebufferHandle target =
		nvrhi->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(picture));

	Tests::LitTriangle triangle;
	const Result<void> created = triangle.Create(nvrhi, target->getFramebufferInfo());
	REQUIRE_MESSAGE(created.IsOk(), created.GetError().Describe());
	const nvrhi::CommandListHandle commands = nvrhi->createCommandList();
	commands->open();
	triangle.Draw(commands, target);
	commands->close();
	nvrhi->executeCommandList(commands);

	Result<Image> image = (*device)->ReadBack(picture);
	REQUIRE_MESSAGE(image.IsOk(), image.GetError().Describe());
	CHECK_EQ(Tests::CheckAgainstReference("LitTriangle", *image), "");
	CHECK_EQ((*device)->ErrorCount(), 0);
}

TEST_CASE("An adapter that is not there is refused by name")
{
	const auto device =
		GraphicsDevice::Create({.Adapter = "no such card", .Validation = false, .SurfaceExtensions = {}});
	REQUIRE_FALSE(device.IsOk());
	CHECK(device.GetError().Message.find("no such card") != std::string::npos);
	CHECK(device.GetError().Message.find("Found: ") != std::string::npos);
}

TEST_CASE("Mistakes in drawing are counted, so that the other tests can rely on none being there")
{
	Log::SetEcho(false);
	const auto device = GraphicsDevice::Create({.Adapter = "", .Validation = true, .SurfaceExtensions = {}});
	REQUIRE_MESSAGE(device.IsOk(), device.GetError().Describe());
	nvrhi::TextureDesc nothing;
	nothing.width = 0;
	CHECK_FALSE((*device)->Nvrhi()->createTexture(nothing));
	CHECK_EQ((*device)->ErrorCount(), 1);

	if ((*device)->ValidationActive())
	{
		VkSemaphoreCreateInfo wrong{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
		wrong.flags = 1; // Has to be zero.
		VkSemaphore semaphore = VK_NULL_HANDLE;
		const VkDevice handle = (*device)->Handles().Device;
		(*device)->Functions().vkCreateSemaphore(handle, &wrong, nullptr, &semaphore);
		(*device)->Functions().vkDestroySemaphore(handle, semaphore, nullptr);
		CHECK_EQ((*device)->ErrorCount(), 2);
	}
	Log::SetEcho(true);
}

TEST_CASE("The validation layers are there where they are required")
{
	// CI and a developer's own setup set this, so that a missing layer does not pass for a clean run.
	if (!std::getenv("ENGINE_REQUIRE_VALIDATION"))
		return;
	const auto device = GraphicsDevice::Create({.Adapter = "", .Validation = true, .SurfaceExtensions = {}});
	REQUIRE_MESSAGE(device.IsOk(), device.GetError().Describe());
	CHECK((*device)->ValidationActive());
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("Window");

TEST_CASE("The triangle goes to a window's pictures")
{
	// The window exists but is never shown.
	Result<std::unique_ptr<Window>> window =
		Window::Create({.Title = "Test", .Width = 640, .Height = 360, .Visible = false});
	REQUIRE_MESSAGE(window.IsOk(), window.GetError().Describe());
	Result<std::vector<std::string>> extensions = Window::RequiredExtensions();
	REQUIRE_MESSAGE(extensions.IsOk(), extensions.GetError().Describe());
	Result<std::unique_ptr<GraphicsDevice>> device =
		GraphicsDevice::Create({.Adapter = "", .Validation = true, .SurfaceExtensions = *extensions});
	REQUIRE_MESSAGE(device.IsOk(), device.GetError().Describe());
	{
		Result<std::unique_ptr<Swapchain>> chain = Swapchain::Create(**device, **window, {.VerticalSync = false});
		REQUIRE_MESSAGE(chain.IsOk(), chain.GetError().Describe());

		Tests::LitTriangle triangle;
		const nvrhi::CommandListHandle commands = (*device)->Nvrhi()->createCommandList();
		for (int frame = 0; frame < 6; ++frame)
		{
			Window::PollEvents();
			nvrhi::IFramebuffer* target = (*chain)->Begin();
			REQUIRE(target != nullptr);
			if (frame == 0)
			{
				const Result<void> created = triangle.Create((*device)->Nvrhi(), target->getFramebufferInfo());
				REQUIRE_MESSAGE(created.IsOk(), created.GetError().Describe());
			}
			commands->open();
			triangle.Draw(commands, target);
			commands->close();
			(*device)->Nvrhi()->executeCommandList(commands);
			if (frame == 5 && (*chain)->Size() == uvec2(640, 360))
			{
				Result<Image> image = (*device)->ReadBack(target->getDesc().colorAttachments[0].texture);
				REQUIRE_MESSAGE(image.IsOk(), image.GetError().Describe());
				const Result<Image> reference = LoadPng(PathFromUtf8(TESTS_FOLDER) / "References" / "LitTriangle.png");
				REQUIRE_MESSAGE(reference.IsOk(), reference.GetError().Describe());
				CHECK_LE(Compare(*image, *reference, 6).Share, 0.002);
			}
			(*chain)->Present();
		}
		CHECK_EQ((*chain)->Size(), (*window)->PixelSize());
	}
	CHECK_EQ((*device)->ErrorCount(), 0);
}

TEST_SUITE_END();
