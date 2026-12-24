#include "Editor/Commands/CommandRegistry.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Text.h"

#include <algorithm>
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
	m_Commands.push_back(std::make_unique<Command>(Command{std::string(text.Id), std::string(text.Label),
		std::string(text.Note), "", kind, text.WorksWhilePlaying, &arguments, std::move(run)}));
}

Result<void> CommandRegistry::AddOf(std::string_view owner, const CommandText& text, CommandKind kind,
	const Type& arguments, std::function<Result<Json>(EditContext*, const void*)> run)
{
	const std::string id = std::format("{}/{}", owner, text.Id);
	if (!IsGoodName(text.Id))
		return Error{
			std::format("'{}' is no name for a command: it takes letters and digits, a letter first", text.Id)};
	if (id.size() > s_LongestToolName)
		return Error{std::format("'{}' is too long: the names of tools end at {} letters", id, s_LongestToolName)};
	if (text.Label.empty() || text.Note.empty())
		return Error{std::format("{} needs a Label and a Note", id)};
	for (const auto& other : m_Commands)
		if (ToolNameOf(other->Id) == ToolNameOf(id))
			return Error{std::format("there already is a command '{}'", other->Id)};
	if (const Result<void> good = CheckType(arguments); !good)
		return Error{std::format("{}: {}", id, good.GetError().Message)};
	m_Commands.push_back(std::make_unique<Command>(Command{id, std::string(text.Label), std::string(text.Note),
		std::string(owner), kind, text.WorksWhilePlaying, &arguments, std::move(run)}));
	m_Revision++;
	return {};
}

void CommandRegistry::RemoveOwner(std::string_view owner)
{
	if (std::erase_if(m_Commands, [&](const auto& command) { return command->Owner == owner; }) > 0)
		m_Revision++;
}

std::string ToolNameOf(std::string id)
{
	std::ranges::replace_if(id, [](char c) { return c == '.' || c == '/'; }, '_');
	return id;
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
