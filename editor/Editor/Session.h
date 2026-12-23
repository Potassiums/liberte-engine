#pragma once
// The open project and scene with their history and the game that is being played, and the one door through which all
// of it is changed: Run. The windows, the menus and the automation interface all come through here.
#include "Editor/Commands/CommandRegistry.h"
#include "Editor/Commands/History.h"
#include "Engine/Game/Simulation.h"
#include "Engine/Render/SceneRenderer.h"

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
	// The systems are those of the games that are played here.
	explicit Session(const ComponentRegistry& components, std::vector<System> systems = {});
	Session(const Session&) = delete;
	Session& operator=(const Session&) = delete;

	const ProjectSettings* Project() const { return m_Project ? &*m_Project : nullptr; } // Null: none is open.
	const std::filesystem::path& ProjectFolder() const { return m_ProjectFolder; }
	bool IsProjectModified() const;

	// The project's and, without one, those the engine brings.
	const AssetDatabase& Assets() const { return m_Assets; }
	AssetDatabase& Assets() { return m_Assets; }

	const World& Scene() const { return *m_World; }
	const std::filesystem::path& ScenePath() const { return m_ScenePath; } // Empty: never saved.
	bool IsModified() const;                                               // The scene.
	const History& GetHistory() const { return m_History; }
	int OpenGroups() const { return m_OpenGroups; }

	CommandRegistry& Commands() { return m_Commands; }
	const CommandRegistry& Commands() const { return m_Commands; }

	// Runs a command with its arguments as an object. An edit that fails has changed nothing.
	Result<Json> Run(
		std::string_view command, const Json& arguments = Json::MakeObject(), const RunOptions& options = {});
	// The same in two steps, for whoever has to tell wrong arguments from a command that failed.
	static Result<AnyValue> ReadArguments(const Command& command, const Json& arguments);
	Result<Json> Run(const Command& command, const AnyValue& arguments, const RunOptions& options = {});

	// --- the game that is played. It has a world of its own, so the scene stays exactly as it was ---
	const Simulation* Game() const { return m_Game.get(); } // Null: nothing is played.
	bool IsPaused() const { return m_IsPaused; }
	// The world on the screen: the game's while it is played, else the scene.
	const World& Shown() const { return m_Game ? m_Game->Content() : *m_World; }
	// To be called again and again with the time that has passed; the game runs on unless it is paused.
	void Advance(double seconds);

	// Draws the scene and the game. The graphics card is only opened when this is called for the first time, so that
	// everything else works on a computer without one.
	Result<SceneRenderer*> Renderer();

	bool WantsToQuit() const { return m_WantsToQuit; }

	// --- what the commands for projects, scenes, history and playing do ---
	// Makes the folder if need be, and opens the project.
	Result<void> CreateProject(const std::filesystem::path& folder, const std::string& name);
	// The folder, or the project file in it. Returns what could not be read of the start scene.
	Result<std::vector<Error>> OpenProject(const std::filesystem::path& path);
	Result<void> SaveProject();
	Result<void> NewScene();
	// Returns what could not be read and was kept.
	Result<std::vector<Error>> OpenScene(const std::filesystem::path& path);
	Result<void> SaveScene(const std::filesystem::path& path);
	// The whole path of a file a command names. With a project it has to be inside it.
	Result<std::filesystem::path> FindFile(const std::string& path) const;
	// How a file is called in answers: by its path in the project, if one is open.
	std::string NameFile(const std::filesystem::path& path) const;

	Result<std::string> Undo(); // The label of the step.
	Result<std::string> Redo();
	// Everything run until EndGroup is one step. Groups may be nested: the outermost counts.
	void BeginGroup(std::string label);
	Result<void> EndGroup();
	Result<void> CancelGroup(); // Takes back what was done in all open groups.

	Result<void> StartGame(bool isPaused);
	Result<void> StopGame();
	Result<void> PauseGame(bool isPaused);
	Result<void> StepGame(int frames); // Pauses it as well.
	Result<void> SendInput(const std::vector<InputEvent>& events);
	Result<void> MovePointer(vec2 to);
	void Quit() { m_WantsToQuit = true; }

private:
	void Reset(std::unique_ptr<World> world);
	Document Edited() { return {*m_World, m_Assets, m_Project ? &*m_Project : nullptr}; }
	Result<void> CheckNoGroupIsOpen(std::string_view before) const;
	Result<void> CheckNotPlaying(std::string_view before) const;
	Result<void> CheckPlaying() const;

	const ComponentRegistry& m_Components;
	std::vector<System> m_Systems;
	CommandRegistry m_Commands;

	std::optional<ProjectSettings> m_Project;
	std::filesystem::path m_ProjectFolder;
	Json m_SavedProject; // The settings as they are in the file.
	AssetDatabase m_Assets;

	std::unique_ptr<World> m_World;
	std::filesystem::path m_ScenePath;
	History m_History;
	uint64_t m_SavedState = 0;

	int m_OpenGroups = 0;
	std::string m_GroupLabel;
	ChangeList m_GroupChanges;

	std::unique_ptr<Simulation> m_Game;
	bool m_IsPaused = false;
	bool m_WantsToQuit = false;

	std::unique_ptr<GraphicsDevice> m_Card;
	std::unique_ptr<SceneRenderer> m_Renderer;
};

} // namespace Engine::Editor
