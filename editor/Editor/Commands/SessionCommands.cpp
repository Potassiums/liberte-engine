#include "Editor/Commands/SessionCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"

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

struct HistoryArguments
{
	int Most = 50;
};
void Describe(StructBuilder<HistoryArguments>& type)
{
	type.Name("HistoryArguments")
		.Field("Most", &HistoryArguments::Most, {.Note = "How many steps before and after now", .Min = 1});
}

Result<Json> Labelled(const Result<std::string>& label)
{
	if (!label)
		return label.GetError();
	return Json::MakeObject({{"Label", *label}});
}

Result<Json> ReadHistory(const History& history, const HistoryArguments& arguments)
{
	const size_t most = static_cast<size_t>(arguments.Most), now = history.Position();
	Json done = Json::MakeArray(), undone = Json::MakeArray();
	for (size_t i = now; i > 0 && now - i < most; i--)
		done.Append(history.Steps()[i - 1].Label);
	for (size_t i = now; i < history.Steps().size() && i - now < most; i++)
		undone.Append(history.Steps()[i].Label);
	return Json::MakeObject({{"Done", std::move(done)}, {"Undone", std::move(undone)}});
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
		[&](const NoArguments&) { return EmptyOr(session.EndGroup()); });
	commands.AddAction<NoArguments>(
		{"Edit.CancelGroup", "Cancel group", "Takes back everything since the group was begun, and closes it."},
		[&](const NoArguments&) { return EmptyOr(session.CancelGroup()); });
	commands.AddQuery<HistoryArguments>(
		{"Edit.History", "History",
			"The labels of the steps: Done, the latest first, which Edit.Undo takes back, and Undone, the next first, "
			"which Edit.Redo does again."},
		[&](const HistoryArguments& arguments) { return ReadHistory(session.GetHistory(), arguments); });
}

} // namespace Engine::Editor
