#pragma once
#include "Engine/Reflect/Type.h"

#include <cstdint>
#include <string_view>

namespace Engine::Editor
{

enum class CommandKind : uint8_t
{
	Edit,   // Changes the scene or the project's settings through an EditContext. Undone as one step.
	Action, // Does something that is no step of the history: opening, saving, undoing, playing.
	Query,  // Only tells something.
};

struct CommandText
{
	std::string_view Id;    // "Entity.Create"
	std::string_view Label; // "Create entity": menus and history.
	std::string_view Note;  // One or two sentences: tooltips and the automation interface.
	// Of an edit: it may also be done while a game is played, because it changes only files that the game takes over.
	bool WorksWhilePlaying = false;
};

struct NoArguments
{
};
inline void Describe(StructBuilder<NoArguments>& type)
{
	type.Name("NoArguments");
}

} // namespace Engine::Editor
