#include "Editor/Commands/SessionCommands.h"

#include "Editor/Session.h"
#include "Engine/Core/File.h"

#include <format>

namespace Engine::Editor
{

namespace
{

struct GroupArguments
{
	std::string Label;
};
void Describe(StructBuilder<GroupArguments>& type)
{
	type.Name("GroupArguments")
		.Field("Label", &GroupArguments::Label, {.Note = "What the history calls it", .IsRequired = true});
}

constexpr std::string_view s_DiscardNote = "True: unsaved changes may be lost";

struct NewArguments
{
	bool DiscardChanges = false;
};
void Describe(StructBuilder<NewArguments>& type)
{
	type.Name("NewArguments").Field("DiscardChanges", &NewArguments::DiscardChanges, {.Note = s_DiscardNote});
}

struct OpenArguments
{
	std::string Path;
	bool DiscardChanges = false;
};
void Describe(StructBuilder<OpenArguments>& type)
{
	type.Name("OpenArguments").Field("Path", &OpenArguments::Path, {.IsRequired = true});
	type.Field("DiscardChanges", &OpenArguments::DiscardChanges, {.Note = s_DiscardNote});
}

struct SaveArguments
{
	std::string Path;
};
void Describe(StructBuilder<SaveArguments>& type)
{
	type.Name("SaveArguments")
		.Field("Path", &SaveArguments::Path, {.Note = "Without it: where it was opened from or last saved"});
}

Result<Json> Labelled(const Result<std::string>& label)
{
	if (!label)
		return label.GetError();
	return Json::MakeObject({{"Label", *label}});
}

Result<Json> Nothing(const Result<void>& result)
{
	if (!result)
		return result.GetError();
	return Json::MakeObject();
}

Result<void> CheckNothingIsLost(const Session& session, bool mayDiscard, std::string_view command)
{
	if (session.IsModified() && !mayDiscard)
		return Error{std::format(
			"the scene has unsaved changes. Save it with Scene.Save, or give {} DiscardChanges: true", command)};
	return {};
}

} // namespace

void AddSessionCommands(CommandRegistry& commands, Session& session)
{
	commands.AddAction<NoArguments>({"Edit.Undo", "Undo", "Takes back the last step and returns its Label."},
		[&](const NoArguments&) { return Labelled(session.Undo()); });
	commands.AddAction<NoArguments>(
		{"Edit.Redo", "Redo", "Does the step again that was undone last and returns its Label."},
		[&](const NoArguments&) { return Labelled(session.Redo()); });
	commands.AddAction<GroupArguments>(
		{"Edit.BeginGroup", "Begin group", "All edits until Edit.EndGroup become one step of the history."},
		[&](const GroupArguments& arguments) -> Result<Json>
		{
			session.BeginGroup(arguments.Label);
			return Json::MakeObject();
		});
	commands.AddAction<NoArguments>({"Edit.EndGroup", "End group", "Closes the group that was opened last."},
		[&](const NoArguments&) { return Nothing(session.EndGroup()); });
	commands.AddAction<NoArguments>(
		{"Edit.CancelGroup", "Cancel group", "Takes back everything since the group was begun, and closes it."},
		[&](const NoArguments&) { return Nothing(session.CancelGroup()); });

	commands.AddAction<NewArguments>({"Scene.New", "New scene", "Starts an empty scene."},
		[&](const NewArguments& arguments) -> Result<Json>
		{
			if (const Result<void> good = CheckNothingIsLost(session, arguments.DiscardChanges, "Scene.New"); !good)
				return good.GetError();
			session.NewScene();
			return Json::MakeObject();
		});
	commands.AddAction<OpenArguments>(
		{"Scene.Open", "Open scene",
			"Opens a scene file. Problems names what could not be read; that is kept and saved again as it was."},
		[&](const OpenArguments& arguments) -> Result<Json>
		{
			if (const Result<void> good = CheckNothingIsLost(session, arguments.DiscardChanges, "Scene.Open"); !good)
				return good.GetError();
			const Result<std::vector<Error>> problems = session.OpenScene(PathFromUtf8(arguments.Path));
			if (!problems)
				return problems.GetError();
			Json list = Json::MakeArray();
			for (const Error& problem : *problems)
				list.Append(problem.Describe());
			return Json::MakeObject({{"Problems", std::move(list)}});
		});
	commands.AddAction<SaveArguments>(
		{"Scene.Save", "Save scene", "Writes the scene to its file, or to another with Path."},
		[&](const SaveArguments& arguments) -> Result<Json>
		{
			if (arguments.Path.empty() && session.ScenePath().empty())
				return Error{"the scene has no file yet, so Scene.Save needs a Path"};
			return Nothing(
				session.SaveScene(arguments.Path.empty() ? session.ScenePath() : PathFromUtf8(arguments.Path)));
		});
}

} // namespace Engine::Editor
