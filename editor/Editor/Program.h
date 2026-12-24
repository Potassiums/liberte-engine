#pragma once
// The editor as a program: its options, and what it does for each of them.
#include "Engine/Core/Result.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Engine::Editor
{

enum class ProgramMode : uint8_t
{
	Help,
	Version,
	Headless, // Waits for others to ask it, through JSON-RPC.
	Mcp,      // The same, and speaks MCP on its standard input and output.
	Attach,   // Speaks MCP for an editor that is running already.
	Window,   // Opens the editor's window. Others may ask it through JSON-RPC as well.
};

struct ProgramOptions
{
	ProgramMode Mode = ProgramMode::Help;
	std::string Project;              // Its folder. Empty: none is opened.
	std::vector<std::string> Plugins; // Folders in which there may be some, besides the usual ones.
	uint16_t Port = 0;                // 0: any that is free.
	bool IsHidden = false;            // The window exists, but is never shown (tests).
	bool PlaysSound = false;          // Aloud, although there is no window that is seen.
};

Result<ProgramOptions> ReadOptions(const std::vector<std::string>& arguments);
// Returns the program's exit code.
int RunProgram(const ProgramOptions& options);

} // namespace Engine::Editor
