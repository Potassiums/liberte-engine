#include "Editor/Commands/CommandRegistry.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Text.h"

#include <format>

namespace Engine::Editor
{

const char* ToString(CommandKind kind)
{
	switch (kind)
	{
	case CommandKind::Edit:
		return "Edit";
	case CommandKind::Action:
		return "Action";
	case CommandKind::Query:
		return "Query";
	}
	return "";
}

void Describe(StructBuilder<NoArguments>& type)
{
	type.Name("NoArguments");
}

void CommandRegistry::Add(const CommandText& text, CommandKind kind, const Type& arguments,
	std::function<Result<Json>(EditContext*, const void*)> run)
{
	assert(!Find(text.Id));
	if ([[maybe_unused]] const Result<void> good = CheckType(arguments); !good)
	{
		Log::Error("Command", "{}: {}", text.Id, good.GetError().Message);
		assert(false);
	}
	assert(!text.Label.empty() && !text.Note.empty());
	m_Commands.push_back(std::make_unique<Command>(Command{
		std::string(text.Id), std::string(text.Label), std::string(text.Note), kind, &arguments, std::move(run)}));
}

const Command* CommandRegistry::Find(std::string_view id) const
{
	for (const auto& command : m_Commands)
		if (command->Id == id)
			return command.get();
	return nullptr;
}

std::string CommandRegistry::DescribeUnknown(std::string_view id) const
{
	std::vector<std::string> ids;
	for (const auto& command : m_Commands)
		ids.push_back(command->Id);
	return std::format("unknown command '{}'.{} There are {}", id, Suggest(id, ids), JoinWords(ids));
}

} // namespace Engine::Editor
