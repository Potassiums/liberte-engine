#include "Editor/Commands/FileCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Core/File.h"

#include <format>

namespace Engine::Editor
{

namespace
{

constexpr std::string_view s_PathNote = "From the project's folder: Models/Crate.glb, or Models for a whole folder";

struct FolderArguments
{
	std::string Path;
};
void Describe(StructBuilder<FolderArguments>& type)
{
	type.Name("FolderArguments");
	type.Field("Path", &FolderArguments::Path, {.Note = "From the project's folder: Models/Trees", .IsRequired = true});
}

struct FromToArguments
{
	std::string Path;
	std::string To;
};
void Describe(StructBuilder<FromToArguments>& type)
{
	type.Name("FromToArguments");
	type.Field("Path", &FromToArguments::Path, {.Note = s_PathNote, .IsRequired = true});
	type.Field("To", &FromToArguments::To,
		{.Note = "Its new path, with its name. Folders on the way are made", .IsRequired = true});
}

struct PathsArguments
{
	std::vector<std::string> Paths;
};
void Describe(StructBuilder<PathsArguments>& type)
{
	type.Name("PathsArguments").Field("Paths", &PathsArguments::Paths, {.Note = s_PathNote, .IsRequired = true});
}

Result<Json> MakeFolder(Session& session, const FolderArguments& arguments)
{
	const Result<std::filesystem::path> folder = session.PlaceOfFile(arguments.Path);
	if (!folder)
		return folder.GetError();
	std::error_code code;
	if (std::filesystem::exists(*folder, code))
		return Error{"is there already", arguments.Path};
	std::filesystem::create_directories(*folder, code);
	if (code)
		return Error{"cannot be made: " + code.message(), arguments.Path};
	return Json::MakeObject({{"Path", session.NameFile(*folder)}});
}

} // namespace

void AddFileCommands(CommandRegistry& commands, Session& session)
{
	commands.AddAction<FolderArguments>(
		{"File.MakeFolder", "New folder", "Makes a folder in the project, with those on the way to it."},
		[&](const FolderArguments& arguments) { return MakeFolder(session, arguments); });
	commands.AddAction<FromToArguments>(
		{"File.Move", "Move or rename",
			"Moves a file or a whole folder inside the project, or gives it another name. What uses the assets in it "
			"goes on finding them. It is not a step of the history: to undo it, move it back."},
		[&](const FromToArguments& arguments) { return EmptyOr(session.MoveFile(arguments.Path, arguments.To)); });
	commands.AddAction<FromToArguments>({"File.Copy", "Copy",
											"Copies a file or a whole folder inside the project, with how its assets "
											"are imported. The copies are assets "
											"of their own."},
		[&](const FromToArguments& arguments) { return EmptyOr(session.CopyFile(arguments.Path, arguments.To)); });
	commands.AddAction<PathsArguments>(
		{"File.Delete", "Delete",
			"Puts files and folders of the project into the system's Recycle Bin, where the user can restore them. "
			"What uses an asset in them no longer finds it. The scene that is open cannot be deleted."},
		[&](const PathsArguments& arguments) { return EmptyOr(session.DeleteFiles(arguments.Paths)); });
}

} // namespace Engine::Editor
