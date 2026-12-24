#pragma once
// What the scripts of a project want to be given, and whether they can be used at all. It is found out by running their
// files, but without a game: for the editor, for checks and for lists.
#include "Engine/Script/Script.h"
#include "Engine/Script/ScriptError.h"
#include "Engine/Script/ScriptFunction.h"

#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Engine
{

class AssetDatabase;
struct Scripts;

struct ScriptPage // What is known of one script.
{
	std::vector<ScriptValueInfo> Values;
	std::vector<std::string> Callbacks; // Those of its functions that the engine calls.
	std::vector<std::string> Hints;     // What is probably a mistake: a function "OnTuch".
	std::vector<ScriptError> Problem;   // One or none. With one, the rest is as it was before the mistake.

	const ScriptValueInfo* Find(std::string_view name) const;
};

class ScriptBook
{
public:
	// With the functions that plugins have for scripts, if there are any. They may change if Forget is called then.
	explicit ScriptBook(AssetDatabase& assets, const std::vector<ScriptFunction>* functions = nullptr)
		: m_Assets(assets),
		  m_Functions(functions)
	{
	}
	void Forget() { m_Pages.clear(); } // Everything is read anew.
	// By its path from the project's folder, or by its id.
	Result<AssetId> Find(const std::string& path) const;
	// Read once and again when its file or one that it requires has changed. Good until the next call.
	const ScriptPage& Read(AssetId script);
	// A text that lies in no file yet, or not any more. `path`: what it is called in messages.
	ScriptPage Check(const std::string& text, const std::string& path);

	// What is wrong with the scripts of an entity, in words. Nothing: they can be played.
	std::vector<std::string> Check(const Scripts& scripts);
	// Sets one of a script's values, "Speed", or one number of it, "Start.x". With null it is what the script says
	// itself, and so it is with that same value. An asset may be named by its path.
	Result<void> SetValue(ScriptUse& use, const std::string& name, const Json& value);

private:
	struct Kept
	{
		ScriptPage Page;
		std::vector<std::pair<AssetId, uint32_t>> ReadFrom; // The files, and which versions of them.
		uint64_t SeenAt = 0;                                // The revision of the assets.
	};
	Result<ScriptValue> Make(const ScriptValueInfo& info, const Json& value) const; // Also asks for the asset.
	ScriptPage ReadPage(const std::string* text, const std::string& path, AssetId script, Kept* kept);
	ScriptPage ReadInLua(const std::string* text, const std::string& path, AssetId script, Kept* kept);

	AssetDatabase& m_Assets;
	const std::vector<ScriptFunction>* m_Functions;
	std::unordered_map<AssetId, Kept> m_Pages;
};

} // namespace Engine
