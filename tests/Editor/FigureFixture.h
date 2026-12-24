#pragma once
#include "Editor/SessionFixture.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

#include <map>

namespace Engine::Editor
{

// A project with the figure of the tests.
struct FigureFixture : SessionFixture
{
	FigureFixture()
	{
		Editor = std::make_unique<Session>(Components, MakeEngineSystems());
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
		const std::string source = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin/Mannequin.glb");
		const Json imported = Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})));
		const Json& file = imported.Find("Assets")->AsArray().at(0);
		Model = file.Find("Asset")->AsString();
		for (const Json& part : file.Find("Parts")->AsArray())
			Parts[part.Find("Kind")->AsString() + " " + part.Find("Name")->AsString()] = part.Find("Asset")->AsString();
	}
	std::string MakeClip(std::string_view path, const std::string& from)
	{
		const Json arguments = Json::MakeObject({{"Path", path}, {"From", from}});
		return Run("Asset.Create", WriteJson(arguments)).Find("Asset")->AsString();
	}
	Json Read(const std::string& asset)
	{
		return Run("Asset.Read", With(R"({"Assets": [$1]})", {asset})).Find("Assets")->AsArray().at(0);
	}
	// What there is of one joint in an animation, in the way of its file.
	std::string Joint(const std::string& animation, const char* joint)
	{
		const Json read = Run("Animation.Read", With(R"({"Animation": $1, "Joint": $2})", {animation, joint}));
		const Json::Array& joints = read.Find("Joints")->AsArray();
		return joints.empty() ? "none" : WriteJson(joints[0], JsonStyle::Compact);
	}

	Tests::TemporaryFolder Folder;
	std::string Model;
	std::map<std::string, std::string> Parts; // "Animation Walk"
};

} // namespace Engine::Editor
