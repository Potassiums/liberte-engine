#pragma once
// A small project with scripts in it, and a game that plays them.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Game/Simulation.h"
#include "Engine/Physics/PhysicsComponents.h"
#include "Engine/Script/Script.h"
#include "Engine/World/Scene.h"
#include "Engine/World/Transform.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

namespace Engine
{

struct Scripted
{
	Scripted()
		: Scene(Registry)
	{
		AddEngineComponents(Registry);
		Assets.Open(Folder.Path());
	}
	// "Player" becomes Scripts/Player.lua.
	AssetId Write(const std::string& name, const std::string& text)
	{
		const std::string path = "Scripts/" + name + ".lua";
		REQUIRE(WriteTextFile(Folder / path, text));
		Assets.Refresh();
		const AssetEntry* entry = Assets.FindFile(path);
		REQUIRE(entry);
		return entry->Id;
	}
	Entity Put(const std::string& name, const std::vector<ScriptUse>& scripts, Entity parent = Entity::None)
	{
		const Entity entity = Scene.Create(name, parent);
		Scene.Add(entity, Transform());
		if (!scripts.empty())
			Scene.Add(entity, Scripts{scripts});
		return entity;
	}
	// The only entity at the top of a world becomes Prefabs/Shot.prefab, say.
	AssetId WritePrefab(const std::string& name, const World& content)
	{
		AnyValue value(TypeOf<Prefab>());
		*static_cast<Prefab*>(value.Data()) = SavePrefab(content);
		const std::string path = "Prefabs/" + name + ".prefab";
		if (const AssetEntry* entry = Assets.FindFile(path))
		{
			REQUIRE(Assets.WriteValues(entry->Id, value));
			return entry->Id;
		}
		const Result<AssetId> made = Assets.Create(path, value);
		REQUIRE(made);
		return *made;
	}
	// An entity "Thing" whose script has this text.
	Entity PutText(const std::string& text) { return Put("Thing", {{.Script = Write("Thing", text)}}); }

	Simulation& Play(ScriptOptions options = {})
	{
		Game = std::make_unique<Simulation>(Scene.Copy(), Assets, Settings, MakeEngineSystems(), std::move(options));
		return *Game;
	}
	void Step(int count = 1)
	{
		for (int i = 0; i < count; i++)
			Game->Step();
	}
	// What a line of Lua gives in the game. A mistake in it fails the test.
	Json Run(const std::string& line, Entity ofScene = Entity::None)
	{
		const ScriptWorld::Answer answer =
			Game->Scripts().Evaluate(line, ofScene == Entity::None ? EntityId() : Scene.IdOf(ofScene));
		INFO(line);
		if (!answer.Problem.empty())
			FAIL_CHECK(answer.Problem.front().Describe());
		return answer.Value;
	}
	// What is wrong with such a line.
	std::string Refuse(const std::string& line, Entity ofScene = Entity::None)
	{
		const ScriptWorld::Answer answer =
			Game->Scripts().Evaluate(line, ofScene == Entity::None ? EntityId() : Scene.IdOf(ofScene));
		INFO(line);
		CHECK_FALSE(answer.Problem.empty());
		return answer.Problem.empty() ? "" : answer.Problem.front().What.Message;
	}
	void ExpectNoProblems()
	{
		for (const ScriptProblem& problem : Game->Scripts().Problems())
			FAIL_CHECK(problem.What.Describe());
	}
	Entity Playing(Entity ofScene) const { return Game->Content().Find(Scene.IdOf(ofScene)); }

	Tests::TemporaryFolder Folder;
	ComponentRegistry Registry;
	AssetDatabase Assets;
	ProjectSettings Settings;
	World Scene;
	std::unique_ptr<Simulation> Game;
};

inline bool Contains(const std::string& text, std::string_view part)
{
	return text.find(part) != std::string::npos;
}
#define CHECK_CONTAINS(text, part)                                                                                     \
	do                                                                                                                 \
	{                                                                                                                  \
		const std::string found = (text);                                                                              \
		INFO(found);                                                                                                   \
		CHECK(Engine::Contains(found, part));                                                                          \
	} while (false)

} // namespace Engine
