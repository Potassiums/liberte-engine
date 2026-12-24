#pragma once
// The scripts of one game: which there are, and when they are called. docs/LUA.md has the order in which everything
// happens in a step.
//
// Nothing in here shows Lua, and nothing asks the clock: with the same seed and the same input the same game comes out.
#include "Engine/Core/Id.h"
#include "Engine/Core/Json.h"
#include "Engine/Script/ScriptError.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Engine
{

class AssetDatabase;
class AudioWorld;
class InputReader;
class PhysicsWorld;
class ScriptGame;
class World;

// Something that went wrong while the game was played. The script it happened in is not called any more until its file
// is changed; everything else goes on.
struct ScriptProblem
{
	ScriptError What;
	AssetId Script;
	std::string Path; // Of the script.
	EntityId Entity;  // The first it happened with. None: the file itself cannot be used.
	std::string EntityName;
	std::string Function; // Which one the engine had called: "Update".
	uint64_t Step = 0;
	uint64_t Times = 1; // How many scripts it has stopped.
};

struct ScriptCounts
{
	size_t Running = 0;
	size_t Stopped = 0;
	size_t Bytes = 0; // All of them together.
};

struct ScriptOptions
{
	uint64_t Seed = 1; // Another one gives other random numbers.
	// The path of the scene that is played, and how to get one. Without a function they are read from the project.
	std::string Scene;
	std::function<Result<std::unique_ptr<World>>(const std::string& path)> OpenScene;
};

class ScriptWorld
{
public:
	struct Parts // Of the game. They have to be there for as long as this is.
	{
		World& Content;
		AssetDatabase& Assets;
		const InputReader& Input;
		const PhysicsWorld& Physics;
		AudioWorld& Audio;
	};
	ScriptWorld(const Parts& parts, double secondsPerStep, ScriptOptions options);
	~ScriptWorld();

	// The two halves of a step: before characters and bodies are moved, and after.
	void StepBefore(uint64_t step);
	void StepAfter(uint64_t step);

	const std::vector<ScriptProblem>& Problems() const;
	ScriptCounts Counts() const;
	const std::string& Scene() const; // The path of the one that is played now.
	bool WantsToQuit() const;         // A script said that the game is over.
	// Runs a line of Lua between two steps, and gives back what it returns. `self` is the first script of the entity
	// and `entity` the entity, if one is named.
	struct Answer
	{
		Json Value;
		std::vector<ScriptError> Problem; // One or none.
	};
	Answer Evaluate(const std::string& text, EntityId entity);

private:
	// Made when the first script is needed: a game without any pays nothing.
	ScriptGame& Wake();

	Parts m_Parts;
	double m_SecondsPerStep;
	ScriptOptions m_Options;
	std::unique_ptr<ScriptGame> m_Game;
	uint64_t m_Step = 0;
	uint64_t m_SeenWorld = ~0ull;
};

} // namespace Engine
