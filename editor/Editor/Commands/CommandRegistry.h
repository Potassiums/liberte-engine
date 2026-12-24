#pragma once
// Everything that can be done in the editor. A command is registered once, with its arguments as a described struct;
// from that come the menu entry, the automation method and, for edits, the undo step. There is no way to have one of
// them without the others, and no other way to change anything. Queries are here as well: they have no menu entry.
#include "Editor/Commands/CommandText.h"
#include "Editor/Commands/EditContext.h"
#include "Engine/Reflect/Value.h"

#include <functional>

namespace Engine::Editor
{

struct Command
{
	std::string Id; // See CommandText.
	std::string Label;
	std::string Note;
	std::string Owner; // The plugin's id; empty for the editor's own.
	CommandKind Kind = CommandKind::Edit;
	bool WorksWhilePlaying = false;
	const Type* Arguments = nullptr;
	// The edit context is there for edits only. What it returns goes to whoever ran it.
	std::function<Result<Json>(EditContext* edit, const void* arguments)> Run;
};

const char* ToString(CommandKind kind);
// What a command is called as a tool of the MCP server, whose clients take letters, digits, _ and - only, and not many.
std::string ToolNameOf(std::string id);
inline constexpr size_t s_LongestToolName = 64;

class CommandRegistry
{
public:
	// run(EditContext&, const A&) -> Result<Json>
	template <class A, class Run>
	void AddEdit(const CommandText& text, Run run)
	{
		Add(text, CommandKind::Edit, TypeOf<A>(),
			[run = std::move(run)](EditContext* edit, const void* arguments) -> Result<Json>
			{ return run(*edit, *static_cast<const A*>(arguments)); });
	}
	// run(const A&) -> Result<Json>
	template <class A, class Run>
	void AddAction(const CommandText& text, Run run)
	{
		Add(text, CommandKind::Action, TypeOf<A>(),
			[run = std::move(run)](EditContext*, const void* arguments) -> Result<Json>
			{ return run(*static_cast<const A*>(arguments)); });
	}

	// run(const A&) -> Result<Json>. It must change nothing.
	template <class A, class Run>
	void AddQuery(const CommandText& text, Run run)
	{
		Add(text, CommandKind::Query, TypeOf<A>(),
			[run = std::move(run)](EditContext*, const void* arguments) -> Result<Json>
			{ return run(*static_cast<const A*>(arguments)); });
	}

	const Command* Find(std::string_view id) const;
	const std::vector<std::unique_ptr<Command>>& All() const { return m_Commands; } // As they were registered.
	std::string DescribeUnknown(std::string_view id) const;

	// For a plugin, whose mistakes are told instead of being asserted. The command is called "<owner>/<id>".
	Result<void> AddOf(std::string_view owner, const CommandText& text, CommandKind kind, const Type& arguments,
		std::function<Result<Json>(EditContext* edit, const void* arguments)> run);
	void RemoveOwner(std::string_view owner);
	int Revision() const { return m_Revision; } // Another number when a plugin added commands or took them away.

private:
	void Add(const CommandText& text, CommandKind kind, const Type& arguments,
		std::function<Result<Json>(EditContext*, const void*)> run);

	std::vector<std::unique_ptr<Command>> m_Commands;
	int m_Revision = 1;
};

} // namespace Engine::Editor
