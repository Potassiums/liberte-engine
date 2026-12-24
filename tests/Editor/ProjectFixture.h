#pragma once
// The projects in tests/Projects, played as an agent would play them. Each test has a copy of its own.
#include "Editor/SessionFixture.h"
#include "Engine/Core/File.h"
#include "Engine/Script/ScriptWorld.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <initializer_list>
#include <set>
#include <string>

namespace Engine::Editor
{

struct ProjectFixture : SessionFixture
{
	explicit ProjectFixture(const std::string& name)
		: SessionFixture(MakeEngineSystems()),
		  Name(name)
	{
		std::filesystem::copy(
			PathFromUtf8(TESTS_FOLDER) / "Projects" / name, Temporary / name, std::filesystem::copy_options::recursive);
		Run("Project.Open", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder())}})));
		Run("Scene.Open", R"({"Path": "Scenes/Main.scene"})");
	}
	std::filesystem::path Folder() const { return Temporary / Name; }

	void Start(uint64_t seed = 1)
	{
		Held.clear();
		Run("Play.Start", WriteJson(Json::MakeObject({{"Paused", true}, {"Seed", seed}})));
	}
	Json Step(int frames)
	{
		return Run("Play.Step", WriteJson(Json::MakeObject({{"Frames", static_cast<int64_t>(frames)}})));
	}
	// Holds these keys and no others.
	void Hold(const std::set<std::string>& keys)
	{
		std::vector<Json> controls;
		for (const std::string& key : Held)
			if (!keys.contains(key))
				controls.push_back(Json::MakeObject({{"Control", key}, {"Value", 0}}));
		for (const std::string& key : keys)
			if (!Held.contains(key))
				controls.push_back(Json::MakeObject({{"Control", key}, {"Value", 1}}));
		Run("Play.Press", WriteJson(Json::MakeObject({{"Controls", Json(std::move(controls))}})));
		Held = keys;
	}
	// What some Lua gives in the game that is played.
	Json Ask(const std::string& lua)
	{
		return *Run("Script.Run", WriteJson(Json::MakeObject({{"Text", lua}}))).Find("Value");
	}
	void ExpectNoProblems()
	{
		for (const ScriptProblem& problem : Editor->Game()->Scripts().Problems())
			FAIL_CHECK(problem.What.Describe());
	}

	Tests::TemporaryFolder Temporary;
	std::string Name;
	std::set<std::string> Held;
};

} // namespace Engine::Editor
