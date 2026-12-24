#pragma once
// What went wrong in a script, for people and for programs.
#include "Engine/Core/Json.h"
#include "Engine/Core/Result.h"

#include <string>
#include <vector>

namespace Engine
{

struct ScriptPlace
{
	std::string File; // From the project's folder. Empty: a function of the engine.
	int Line = 0;
	std::string Function; // "Jump", or what else it is: "the file itself".

	bool operator==(const ScriptPlace&) const = default;
};

struct ScriptError
{
	Error What;
	std::vector<ScriptPlace> Trace; // Where it happened first, then who had called that.

	// "Scripts/Player.lua:12: there is no action 'Jmp'", and below it a line for each place.
	std::string Describe() const;
	Json ToAnswer() const;
};

} // namespace Engine
