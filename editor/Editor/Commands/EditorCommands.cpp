#include "Editor/Commands/EditorCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Commands/ProjectCommands.h"
#include "Editor/Session.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"
#include "Engine/Reflect/LogTypes.h"
#include "Engine/Reflect/Schema.h"

namespace Engine::Editor
{

namespace
{

struct QuitArguments
{
	bool DiscardChanges = false;
};
void Describe(StructBuilder<QuitArguments>& type)
{
	type.Name("QuitArguments");
	type.Field("DiscardChanges", &QuitArguments::DiscardChanges, {.Note = "True: unsaved changes may be lost"});
}

struct PreferencesArguments
{
	Json Values;
};
void Describe(StructBuilder<PreferencesArguments>& type)
{
	type.Name("PreferencesArguments");
	type.Field("Values", &PreferencesArguments::Values,
		{.Note = "An object: the path of each setting to change with its new value, as in {\"Tool\": \"Move\", "
				 "\"Snapping.MoveStep\": 0.25}",
			.IsRequired = true});
}

Result<Json> SetPreferences(Session& session, const PreferencesArguments& arguments)
{
	Preferences& preferences = session.UserPreferences();
	if (const Result<void> good = SetFields(TypeOf<Preferences>(), &preferences, arguments.Values, "Preferences");
		!good)
		return good.GetError();
	if (const Result<void> good = session.SavePreferences(); !good)
		return good.GetError();
	return ToJson(preferences);
}

struct LogArguments
{
	int64_t After = 0;
	LogLevel Level = LogLevel::Info;
	int Most = 200;
};
void Describe(StructBuilder<LogArguments>& type)
{
	type.Name("LogArguments");
	type.Field(
		"After", &LogArguments::After, {.Note = "The Last of an earlier answer: only what came since", .Min = 0});
	type.Field("Level", &LogArguments::Level, {.Note = "Only lines at least this bad"});
	type.Field("Most", &LogArguments::Most, {.Note = "At most so many lines are returned", .Min = 1});
}

Result<Json> ReadLog(const LogArguments& arguments)
{
	Json lines = Json::MakeArray();
	uint64_t last = static_cast<uint64_t>(arguments.After);
	bool hasMore = false;
	for (const LogEntry& entry : Log::ReadAfter(last))
	{
		if (entry.Level >= arguments.Level)
		{
			if (lines.AsArray().size() == static_cast<size_t>(arguments.Most))
			{
				hasMore = true;
				break;
			}
			lines.Append(Json::MakeObject({{"Number", entry.Number}, {"Level", ToString(entry.Level)},
				{"Seconds", entry.Seconds}, {"Source", entry.Source}, {"Message", entry.Message}}));
		}
		last = entry.Number;
	}
	return Json::MakeObject({{"Lines", std::move(lines)}, {"Last", last}, {"HasMore", hasMore}});
}

Result<Json> ReadState(const Session& session)
{
	Json project;
	if (session.Project())
		project = Json::MakeObject({{"Name", session.Project()->Name}, {"Folder", PathToUtf8(session.ProjectFolder())},
			{"IsModified", session.IsProjectModified()}});
	const std::string scene = session.ScenePath().empty() ? "" : session.NameFile(session.ScenePath());
	const History& history = session.GetHistory();
	return Json::MakeObject({{"Product", ProductName}, {"Version", ProductVersion}, {"Project", std::move(project)},
		{"Scene", Json::MakeObject({{"Path", TextOrNull(scene)}, {"IsModified", session.IsModified()},
					  {"Entities", session.Scene().Count()}})},
		{"Play", !session.Game()      ? "Stopped"
				 : session.IsPaused() ? "Paused"
									  : "Playing"},
		{"Undo", history.CanUndo() ? Json(history.Steps()[history.Position() - 1].Label) : Json()},
		{"Redo", history.CanRedo() ? Json(history.Steps()[history.Position()].Label) : Json()},
		{"OpenGroups", session.OpenGroups()}, {"CommandsRevision", session.Commands().Revision()},
		{"LastLogLine", Log::LastNumber()}});
}

Result<Json> ListCommands(const CommandRegistry& commands)
{
	Json list = Json::MakeArray();
	for (const auto& command : commands.All())
		list.Append(Json::MakeObject({{"Id", command->Id}, {"Label", command->Label}, {"Note", command->Note},
			{"Kind", ToString(command->Kind)}, {"Arguments", MakeSchema(*command->Arguments)}}));
	return Json::MakeObject({{"Commands", std::move(list)}, {"Revision", commands.Revision()}});
}

} // namespace

void AddEditorCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<NoArguments>(
		{"Editor.State", "State of the editor",
			"What is open, whether it is saved, whether a game is played, and what Edit.Undo and Edit.Redo would do. "
			"CommandsRevision is another number when plugins changed what Editor.Commands lists."},
		[&](const NoArguments&) { return ReadState(session); });
	commands.AddQuery<NoArguments>(
		{"Editor.Commands", "Commands there are",
			"Everything the editor can do, with the arguments of each as a JSON Schema. An Edit can be undone, an "
			"Action cannot, a Query only tells something."},
		[&](const NoArguments&) { return ListCommands(session.Commands()); });
	commands.AddAction<QuitArguments>({"Editor.Quit", "Quit", "Ends the editor."},
		[&](const QuitArguments& arguments) -> Result<Json>
		{
			if (const Result<void> good = CheckNothingIsLost(session, arguments.DiscardChanges, "Editor.Quit"); !good)
				return good.GetError();
			session.Quit();
			return Json::MakeObject();
		});
	commands.AddQuery<NoArguments>(
		{"Preferences.Read", "Settings of the editor",
			"What the user has set for themself, in every project: tools, snapping, what lies over the viewport."},
		[&](const NoArguments&) -> Result<Json> { return ToJson(session.UserPreferences()); });
	commands.AddAction<PreferencesArguments>(
		{"Preferences.Set", "Change settings of the editor",
			"Changes some of them, all or none, and returns all as Preferences.Read does."},
		[&](const PreferencesArguments& arguments) { return SetPreferences(session, arguments); });
	commands.AddQuery<LogArguments>(
		{"Log.Read", "Read the log",
			"Lines of the log, the oldest first. Give After the Last of this answer to read on from there."},
		[](const LogArguments& arguments) { return ReadLog(arguments); });
}

} // namespace Engine::Editor
