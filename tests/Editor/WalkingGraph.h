#pragma once
// A character in the scene that plays an Animation Graph, for the tests of the panels that show one.
#include "Editor/WindowFixture.h"
#include "Engine/Animation/AnimationGraph.h"

#include <map>

namespace Engine::Editor
{

struct WalkingGraph
{
	std::string Figure, Graph;                // The entity, and what it plays: Hero.animationgraph.
	std::map<std::string, std::string> Clips; // Idle, Walk, Run and Wave.
};

inline void PlaceMannequin(WindowFixture& window, WalkingGraph& made)
{
	const std::string source = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin/Mannequin.glb");
	const Json imported =
		window.Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})));
	const Json& file = imported.Find("Assets")->AsArray().at(0);
	for (const Json& part : file.Find("Parts")->AsArray())
		if (part.Find("Kind")->AsString() == "Animation")
			made.Clips[part.Find("Name")->AsString()] = part.Find("Asset")->AsString();
	made.Figure = window.Run("Model.Place", window.With(R"({"Model": $1})", {file.Find("Asset")->AsString()}))
					  .Find("Entity")
					  ->AsString();
	window.Run("Selection.Set", window.With(R"({"Entities": [$1]})", {made.Figure}));
}

// Places a character whose model has no clips, although the one it is made of has: `path` below tests/. Gives the
// entity.
inline std::string PlaceStill(WindowFixture& window, const char* path, const std::string& name)
{
	std::string model = ReadTextFile(PathFromUtf8(TESTS_FOLDER) / path).Take();
	const std::string clips = "\"animations\"";
	const size_t at = model.find(clips);
	REQUIRE_NE(at, std::string::npos);
	model.replace(at, clips.size(), "\"extraClips\""); // Nobody reads that.
	const std::filesystem::path file = window.Folder / PathFromUtf8(name + ".glb");
	REQUIRE(WriteTextFile(file, model));
	const Json imported =
		window.Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({PathToUtf8(file)})}})));
	const std::string made =
		window
			.Run("Model.Place",
				window.With(R"({"Model": $1})", {imported.Find("Assets")->AsArray().at(0).Find("Asset")->AsString()}))
			.Find("Entity")
			->AsString();
	window.Run("Entity.Rename", window.With(R"({"Entity": $1, "Name": $2})", {made, name}));
	return made;
}

// It stands (20), moves (21) as fast as Speed says and greets (22) when Wave is set off, in the machine Moves (10).
// Over all of that it can nod: a One Shot (13) of the clip Idle (14), set off by Nod (15).
inline WalkingGraph PlaceWalkingFigure(WindowFixture& window)
{
	WalkingGraph made;
	PlaceMannequin(window, made);
	made.Graph = window.Run("AnimationGraph.Create", R"({"Path": "Hero.animationgraph"})").Find("Asset")->AsString();
	window.Run("AnimationGraph.Add",
		window.With(R"({"Graph": $5,
		"Parameters": [{"Name": "Speed", "Max": 4, "Unit": "m/s"}, {"Name": "Wave", "Kind": "Trigger"},
			{"Name": "Nod", "Kind": "Trigger"}],
		"Nodes": [{"Id": 10, "Kind": "StateMachine", "Label": "Moves"}, {"Id": 13, "Kind": "OneShot"},
			{"Id": 14, "Kind": "Clip", "Clip": $1}, {"Id": 15, "Kind": "Parameter", "Parameter": "Nod"}],
		"States": [{"Id": 20, "Machine": 10, "Name": "Stand", "Clip": $1}, {"Id": 21, "Machine": 10, "Name": "Move"},
			{"Id": 22, "Machine": 10, "Name": "Greet", "Clip": $4}],
		"Transitions": [{"Id": 30, "Machine": 10, "From": 20, "To": 21, "Condition": "Speed > 0.1"},
			{"Id": 31, "Machine": 10, "From": 21, "To": 20, "Condition": "Speed <= 0.1"},
			{"Id": 32, "Machine": 10, "From": 0, "To": 22, "Condition": "Wave"},
			{"Id": 33, "Machine": 10, "From": 22, "To": 20, "Wait": "Finished"}],
		"Wires": [[10, 13, "Pose"], [14, 13, "Once"], [15, 13, "Trigger"], [13, 1, "Pose"]]})",
			{made.Clips["Idle"], made.Clips["Walk"], made.Clips["Run"], made.Clips["Wave"], made.Graph}));
	window.Run("AnimationGraph.Add", window.With(R"({"Graph": $3,
		"Nodes": [{"Id": 40, "Kind": "Blend1D", "State": 21, "Points": [[1.3, 0], [3.2, 0]]},
			{"Id": 41, "Kind": "Clip", "State": 21, "Clip": $1}, {"Id": 42, "Kind": "Clip", "State": 21, "Clip": $2},
			{"Id": 43, "Kind": "Parameter", "State": 21, "Parameter": "Speed"}]})",
										 {made.Clips["Walk"], made.Clips["Run"], made.Graph}));
	const auto graph = window.Editor->Assets().Load<AnimationGraph>(*AssetId::Parse(made.Graph));
	const std::string output = std::to_string((*graph)->OutputOf(21)->Id);
	window.Run("AnimationGraph.Connect",
		window.With("{\"Graph\": $1, \"Wires\": [[41, 40, \"1\"], [42, 40, \"2\"], [43, 40, \"Position\"], [40, " +
						output + ", \"Pose\"]]}",
			{made.Graph}));
	window.Run("AnimationGraph.Arrange", window.With(R"({"Graph": $1})", {made.Graph}));
	window.Run("Component.Set", window.With(R"({"Entities": [$1], "Component": "Animator", "Values": {"Graph": $2}})",
									{made.Figure, made.Graph}));
	return made;
}

} // namespace Engine::Editor
