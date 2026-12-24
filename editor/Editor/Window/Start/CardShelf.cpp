#include "Editor/Window/Start/CardShelf.h"

#include "Editor/Window/InterfaceRenderer.h"
#include "Engine/Core/Log.h"

#include <algorithm>
#include <chrono>

namespace Engine::Editor::Ui
{

ImTextureID CardShelf::Find(const std::filesystem::path& file, uvec2 size, vec2 cut)
{
	Entry& entry = m_Entries[{file, size.x, size.y}];
	std::error_code code;
	const std::filesystem::file_time_type written = std::filesystem::last_write_time(file, code);
	// A project that was never closed has no picture yet, which is nothing to complain about. One that is drawn anew is
	// seen as it was until it has been read.
	if (!code && entry.Written != written && !entry.Reading.valid())
	{
		entry.Written = written;
		entry.Reading = std::async(std::launch::async,
			[=]() -> Result<Image>
			{
				const Result<Image> image = LoadPicture(file);
				if (!image)
					return image.GetError();
				return Scaled(*image, size.x, size.y, cut.x, cut.y);
			});
	}
	return entry.Texture ? IdOf(entry.Texture) : ImTextureID(0);
}

bool CardShelf::IsBusy() const
{
	return std::ranges::any_of(m_Entries, [](const auto& entry) { return entry.second.Reading.valid(); });
}

void CardShelf::Upload(nvrhi::ICommandList* commands)
{
	for (auto& [key, entry] : m_Entries)
	{
		if (!entry.Reading.valid() || entry.Reading.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
			continue;
		const Result<Image> image = entry.Reading.get();
		if (!image)
		{
			Log::Warning("Editor", "A picture is left out. {}", image.GetError().Describe());
			continue;
		}
		nvrhi::TextureDesc desc;
		desc.width = image->Width;
		desc.height = image->Height;
		desc.format = nvrhi::Format::RGBA8_UNORM; // In the screen's numbers, as the interface is mixed.
		desc.debugName = "Menu picture";
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;
		entry.Before = std::exchange(entry.Texture, m_Device->createTexture(desc));
		if (entry.Texture)
			commands->writeTexture(entry.Texture, 0, 0, image->Pixels.data(), size_t(image->Width) * 4);
	}
}

} // namespace Engine::Editor::Ui
