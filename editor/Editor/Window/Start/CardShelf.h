#pragma once
// Pictures from files as textures. They are read and brought to their size on other threads, so nothing waits for them.
#include "Editor/Window/Start/ProjectsMenu.h"
#include "Engine/Core/Image.h"

#include <nvrhi/nvrhi.h>

#include <filesystem>
#include <optional>
#include <tuple>

namespace Engine::Editor::Ui
{

class CardShelf final : public PictureShelf
{
public:
	explicit CardShelf(nvrhi::IDevice* device)
		: m_Device(device)
	{
	}

	ImTextureID Find(const std::filesystem::path& file, uvec2 size, vec2 cut) override;
	bool IsBusy() const override;
	// Puts what has been read onto the card. Before the interface is drawn that has it in it.
	void Upload(nvrhi::ICommandList* commands);

private:
	struct Entry
	{
		std::optional<std::filesystem::file_time_type> Written; // Of the file that was read last.
		std::future<Result<Image>> Reading;
		nvrhi::TextureHandle Texture; // Null: it is being read, or there is none.
		nvrhi::TextureHandle Before;  // The interface that is drawn now may still have this one in it.
	};

	nvrhi::IDevice* m_Device;
	std::map<std::tuple<std::filesystem::path, uint32_t, uint32_t>, Entry> m_Entries;
};

} // namespace Engine::Editor::Ui
