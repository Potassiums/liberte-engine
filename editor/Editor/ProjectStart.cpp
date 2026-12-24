#include "Editor/ProjectStart.h"

#include "Editor/SceneStart.h"
#include "Engine/Core/File.h"
#include "Engine/Platform/Folders.h"
#include "Engine/World/Scene.h"

#include <format>

namespace Engine::Editor
{

namespace
{

constexpr const char* s_StartScene = "Scenes/Main.scene";

Error IsThereAlready(const std::filesystem::path& path)
{
	return Error{"is there already, so the project cannot begin with a new one", PathToUtf8(path)};
}

// All or nothing, as far as that can be known before.
Result<void> CopyStarter(const std::filesystem::path& from, const std::filesystem::path& to)
{
	std::error_code code;
	std::vector<std::filesystem::path> files;
	std::filesystem::recursive_directory_iterator file(from, code);
	for (; !code && file != std::filesystem::end(file); file.increment(code))
		if (std::error_code gone; file->is_regular_file(gone))
			files.push_back(file->path().lexically_relative(from));
	if (code || files.empty())
		return Error{"is not there, though it belongs to the program", PathToUtf8(from)};
	for (const std::filesystem::path& path : files)
		if (std::filesystem::exists(to / path, code))
			return IsThereAlready(to / path);
	for (const std::filesystem::path& path : files)
	{
		std::filesystem::create_directories((to / path).parent_path(), code);
		if (!code)
			std::filesystem::copy_file(from / path, to / path, code);
		if (code)
			return Error{std::format("cannot be written: {}", code.message()), PathToUtf8(to / path)};
	}
	return {};
}

} // namespace

void Describe(EnumBuilder<ProjectStart>& type)
{
	type.Name("ProjectStart");
	type.Value("Empty", ProjectStart::Empty, "Nothing at all");
	type.Value("Flat", ProjectStart::Flat, "The scene that Scene.New makes with Start: Flat, for a 2D game");
	type.Value("PlayArea", ProjectStart::PlayArea,
		"A 3D scene to try things out in: a floor, walls, stairs, ramps, boxes, gaps, a tunnel, a doorway, balls that "
		"roll and three figures that stand, all of it solid, with a sky and a Camera. Its models and materials are "
		"copied into the project");
}

Result<std::string> MakeProjectStart(
	const std::filesystem::path& folder, ProjectStart start, const ComponentRegistry& components)
{
	switch (start)
	{
	case ProjectStart::Empty:
		return std::string();
	case ProjectStart::Flat:
	{
		const std::filesystem::path scene = folder / s_StartScene;
		if (std::error_code code; std::filesystem::exists(scene, code))
			return IsThereAlready(scene);
		World world(components);
		Begin(world, SceneStart::Flat);
		if (const Result<void> good = SaveSceneFile(scene, world); !good)
			return good.GetError();
		return std::string(s_StartScene);
	}
	case ProjectStart::PlayArea:
		if (const Result<void> good = CopyStarter(ProgramFolder() / "Resources/Starters/PlayArea", folder); !good)
			return good.GetError();
		return std::string(s_StartScene);
	}
	return std::string();
}

} // namespace Engine::Editor
