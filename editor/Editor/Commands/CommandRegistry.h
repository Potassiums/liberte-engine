#pragma once
// Everything that can be done in the editor. A command is registered once, with its arguments as a described struct;
// from that come the menu entry, the automation method and, for edits, the undo step. There is no way to have one of
// them without the others, and no other way to change anything. Queries are here as well: they have no menu entry.
#include "Editor/Commands/EditContext.h"
#include "Engine/Reflect/Value.h"

#include <functional>

namespace Engine::Editor
{

enum class CommandKind : uint8_t
{
	Edit,   // Changes the scene or the project's settings through an EditContext. Undone as one step.
	Action, // Does something that is no step of the history: opening, saving, undoing, playing.
	Query,  // Only tells something.
};

struct Command
{
	std::string Id;    // "Entity.Create"
	std::string Label; // "Create entity": menus and history.
	std::string Note;  // One or two sentences: tooltips and the automation interface.
	CommandKind Kind = CommandKind::Edit;
	const Type* Arguments = nullptr;
	// The edit context is there for edits only. What it returns goes to whoever ran it.
	std::function<Result<Json>(EditContext* edit, const void* arguments)> Run;
};

const char* ToString(CommandKind kind);

struct NoArguments
{
};
void Describe(StructBuilder<NoArguments>& type);

struct CommandText
{
	std::string_view Id;
	std::string_view Label;
	std::string_view Note;
};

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

private:
	void Add(const CommandText& text, CommandKind kind, const Type& arguments,
		std::function<Result<Json>(EditContext*, const void*)> run);

	std::vector<std::unique_ptr<Command>> m_Commands;
};

} // namespace Engine::Editor
