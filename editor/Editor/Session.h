#pragma once
// The open scene with its history, and the one door through which it is changed: Run. The windows, the menus and the
// automation interface all come through here.
#include "Editor/Commands/CommandRegistry.h"
#include "Editor/Commands/History.h"

#include <filesystem>

namespace Engine::Editor
{

struct RunOptions
{
	std::string MergeKey = {}; // See History::Step.
};

class Session
{
public:
	explicit Session(const ComponentRegistry& components);
	Session(const Session&) = delete;
	Session& operator=(const Session&) = delete;

	const World& Scene() const { return *m_World; }
	const std::filesystem::path& ScenePath() const { return m_ScenePath; } // Empty: never saved.
	bool IsModified() const;
	const History& GetHistory() const { return m_History; }

	CommandRegistry& Commands() { return m_Commands; }
	const CommandRegistry& Commands() const { return m_Commands; }

	// Runs a command with its arguments as an object. An edit that fails has changed nothing.
	Result<Json> Run(
		std::string_view command, const Json& arguments = Json::MakeObject(), const RunOptions& options = {});

	// --- what the commands for files and history do ---
	void NewScene();
	// Returns what could not be read and was kept.
	Result<std::vector<Error>> OpenScene(const std::filesystem::path& path);
	Result<void> SaveScene(const std::filesystem::path& path);
	Result<std::string> Undo(); // The label of the step.
	Result<std::string> Redo();
	// Everything run until EndGroup is one step. Groups may be nested: the outermost counts.
	void BeginGroup(std::string label);
	Result<void> EndGroup();
	Result<void> CancelGroup(); // Takes back what was done in all open groups.

private:
	Error GroupIsOpen(std::string_view what) const;

	const ComponentRegistry& m_Components;
	CommandRegistry m_Commands;
	std::unique_ptr<World> m_World;
	std::filesystem::path m_ScenePath;
	History m_History;
	uint64_t m_SavedState = 0;

	int m_OpenGroups = 0;
	std::string m_GroupLabel;
	ChangeList m_GroupChanges;
};

} // namespace Engine::Editor
