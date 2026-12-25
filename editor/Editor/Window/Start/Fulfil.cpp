#include "Editor/Window/Start/Fulfil.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Image.h"
#include "Engine/Core/Log.h"

#include <format>

namespace Engine::Editor::Ui
{

Result<size_t> Fulfil(Session& session, const ProjectWish& wish)
{
	Json arguments = Json::MakeObject({{"Folder", PathToUtf8(wish.Folder)}, {"DiscardChanges", true}});
	const bool isNew = wish.What == ProjectWish::Kind::Create;
	if (isNew)
	{
		arguments.Set("Name", wish.Name);
		arguments.Set("Scene", ToJson(wish.Start));
	}
	const Result<Json> opened = session.Run(isNew ? "Project.Create" : "Project.Open", arguments);
	if (!opened)
		return opened.GetError();
	const Json* problems = opened->Find("Problems");
	const size_t count = problems ? problems->AsArray().size() : 0;

	// Where one was the last time, rather than where the game begins.
	const std::vector<KnownProject>& known = session.UserPreferences().Projects;
	const std::string last = known.empty() ? std::string() : known.front().LastScene;
	if (last.empty())
		return count;
	std::error_code code;
	const Result<std::filesystem::path> scene = session.FindFile(last);
	if (scene && *scene != session.ScenePath() && std::filesystem::exists(*scene, code))
		if (const Result<Json> shown =
				session.Run("Scene.Open", Json::MakeObject({{"Path", last}, {"DiscardChanges", true}}));
			!shown)
			Log::Warning("Project", "The scene of the last time is left out. {}", shown.GetError().Describe());
	return count;
}

std::string ProblemsText(size_t count)
{
	return std::format(
		"{} could not be read. The Output Log says more", count == 1 ? "Something" : std::format("{} things", count));
}

void KeepPicture(Session& session)
{
	const std::filesystem::path folder = session.ProjectPictures();
	if (!session.Project() || folder.empty() || session.OpenPrefab()) // One thing out of it does not stand for it all.
		return;
	const Result<SceneRenderer*> renderer = session.Renderer();
	if (!renderer)
		return;
	session.Shaders().Finish(); // The picture stays, so nothing in it may be there only for the time being.
	RenderScene scene;
	session.GatherShown(scene);
	const RenderCamera eye = session.View().Eye(session.Shapes().BoundsOf(scene));
	const Result<Image> picture = (*renderer)->Picture(scene, eye, uvec2(704, 528));
	const Result<void> kept =
		picture ? WriteFile(PictureOfProject(folder, PathToUtf8(session.ProjectFolder())), EncodePng(*picture))
				: Result<void>(picture.GetError());
	if (!kept)
		Log::Warning(
			"Editor", "The list of projects will show an older picture of this one. {}", kept.GetError().Describe());
}

} // namespace Engine::Editor::Ui
