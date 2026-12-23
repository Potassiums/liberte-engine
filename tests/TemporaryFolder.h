#pragma once
#include <filesystem>
#include <format>
#include <random>

namespace Tests
{

// A new, empty folder for the files of one test, deleted with everything in it at the end. No two are the same: the
// tests of two builds may run at the same time.
class TemporaryFolder
{
public:
	TemporaryFolder()
	{
		std::random_device random;
		const std::filesystem::path parent = std::filesystem::temp_directory_path();
		do
			m_Path = parent / std::format("EngineTest-{:08x}{:08x}", random(), random());
		while (!std::filesystem::create_directory(m_Path));
	}
	~TemporaryFolder()
	{
		std::error_code ignored; // A test that failed may have a file open still.
		std::filesystem::remove_all(m_Path, ignored);
	}
	TemporaryFolder(const TemporaryFolder&) = delete;
	TemporaryFolder& operator=(const TemporaryFolder&) = delete;

	const std::filesystem::path& Path() const { return m_Path; }
	std::filesystem::path operator/(const std::filesystem::path& name) const { return m_Path / name; }

private:
	std::filesystem::path m_Path;
};

} // namespace Tests
