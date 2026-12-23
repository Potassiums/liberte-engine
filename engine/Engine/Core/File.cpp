#include "Engine/Core/File.h"

#include <fstream>

namespace Engine
{
namespace
{

template <class Container>
Result<Container> ReadWhole(const std::filesystem::path& path)
{
	std::error_code code;
	if (std::filesystem::is_directory(path, code))
		return Error{"is a folder, not a file", PathToUtf8(path)};
	std::ifstream stream(path, std::ios::binary | std::ios::ate);
	if (!stream)
		return Error{"cannot be opened", PathToUtf8(path)};
	const std::streamoff size = stream.tellg();
	Container content(size_t(size), typename Container::value_type{});
	stream.seekg(0);
	stream.read(reinterpret_cast<char*>(content.data()), size);
	if (!stream)
		return Error{"cannot be read to its end", PathToUtf8(path)};
	return content;
}

} // namespace

std::filesystem::path PathFromUtf8(std::string_view text)
{
	return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::string PathToUtf8(const std::filesystem::path& path)
{
	const std::u8string text = path.generic_u8string();
	return std::string(text.begin(), text.end());
}

Result<std::vector<std::byte>> ReadFile(const std::filesystem::path& path)
{
	return ReadWhole<std::vector<std::byte>>(path);
}

Result<std::string> ReadTextFile(const std::filesystem::path& path)
{
	return ReadWhole<std::string>(path);
}

Result<void> WriteFile(const std::filesystem::path& path, std::span<const std::byte> bytes)
{
	std::error_code code;
	if (path.has_parent_path())
		std::filesystem::create_directories(path.parent_path(), code);

	std::filesystem::path beside = path;
	beside += ".writing";
	{
		std::ofstream stream(beside, std::ios::binary | std::ios::trunc);
		stream.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
		stream.close();
		if (!stream)
		{
			std::filesystem::remove(beside, code);
			return Error{"cannot be written", PathToUtf8(path)};
		}
	}
	std::filesystem::rename(beside, path, code);
	if (code)
	{
		const std::string reason = code.message();
		std::filesystem::remove(beside, code);
		return Error{"cannot be replaced: " + reason, PathToUtf8(path)};
	}
	return {};
}

Result<void> WriteTextFile(const std::filesystem::path& path, std::string_view text)
{
	return WriteFile(path, std::as_bytes(std::span(text.data(), text.size())));
}

} // namespace Engine
