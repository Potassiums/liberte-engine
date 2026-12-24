#include "Editor/Commands/ScriptCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Script/ApiText.h"
#include "Editor/Session.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Text.h"
#include "Engine/Script/ScriptBook.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

constexpr const char* s_ScriptNote = "Its path from the project's folder, as in Scripts/Player.lua, or its id";
constexpr const char* s_ValuesNote =
	"An object with the names from the script's table Values: {\"Speed\": 4, \"Shot\": \"Sounds/Shot.wav\"}. An asset "
	"is named by its path or id, an entity by its id. Null: what the script says itself. Script.Read tells what is "
	"valid";

struct CreateArguments
{
	std::string Path;
	std::string Text;
};
void Describe(StructBuilder<CreateArguments>& type)
{
	type.Name("CreateArguments");
	type.Field(
		"Path", &CreateArguments::Path, {.Note = "From the project's folder: Scripts/Player.lua", .IsRequired = true});
	type.Field("Text", &CreateArguments::Text, {.Note = "Empty: a small example to begin with"});
}

struct ScriptArguments
{
	std::string Script;
};
void Describe(StructBuilder<ScriptArguments>& type)
{
	type.Name("ScriptArguments");
	type.Field("Script", &ScriptArguments::Script, {.Note = s_ScriptNote, .IsRequired = true});
}

struct WriteArguments
{
	std::string Script;
	std::string Text;
};
void Describe(StructBuilder<WriteArguments>& type)
{
	type.Name("WriteArguments");
	type.Field("Script", &WriteArguments::Script, {.Note = s_ScriptNote, .IsRequired = true});
	type.Field("Text", &WriteArguments::Text, {.Note = "All of it", .IsRequired = true});
}

struct ReplaceArguments
{
	std::string Script;
	std::string Old;
	std::string New;
};
void Describe(StructBuilder<ReplaceArguments>& type)
{
	type.Name("ReplaceArguments");
	type.Field("Script", &ReplaceArguments::Script, {.Note = s_ScriptNote, .IsRequired = true});
	type.Field("Old", &ReplaceArguments::Old,
		{.Note = "A part of the text exactly as it is there, with its spaces and line ends. It has to be there once",
			.IsRequired = true});
	type.Field("New", &ReplaceArguments::New, {.Note = "What stands there after that", .IsRequired = true});
}

struct CheckArguments
{
	std::string Script;
	std::string Text;
};
void Describe(StructBuilder<CheckArguments>& type)
{
	type.Name("CheckArguments");
	type.Field("Script", &CheckArguments::Script,
		{.Note = "Its path from the project's folder. Empty: all scripts, and those of the open scene's entities"});
	type.Field("Text", &CheckArguments::Text, {.Note = "Is checked in place of what is in the file"});
}

struct AttachArguments
{
	std::vector<EntityId> Entities;
	std::string Script;
	Json Values = Json::MakeObject();
};
void Describe(StructBuilder<AttachArguments>& type)
{
	type.Name("AttachArguments");
	type.Field("Entities", &AttachArguments::Entities, {.IsRequired = true});
	type.Field("Script", &AttachArguments::Script, {.Note = s_ScriptNote, .IsRequired = true});
	type.Field("Values", &AttachArguments::Values, {.Note = s_ValuesNote});
}

struct SetValuesArguments
{
	std::vector<EntityId> Entities;
	std::string Script;
	Json Values;
};
void Describe(StructBuilder<SetValuesArguments>& type)
{
	type.Name("SetValuesArguments");
	type.Field("Entities", &SetValuesArguments::Entities, {.IsRequired = true});
	type.Field("Script", &SetValuesArguments::Script, {.Note = s_ScriptNote, .IsRequired = true});
	type.Field("Values", &SetValuesArguments::Values, {.Note = s_ValuesNote, .IsRequired = true});
}

struct DetachArguments
{
	std::vector<EntityId> Entities;
	std::string Script;
};
void Describe(StructBuilder<DetachArguments>& type)
{
	type.Name("DetachArguments");
	type.Field("Entities", &DetachArguments::Entities, {.IsRequired = true});
	type.Field("Script", &DetachArguments::Script, {.Note = s_ScriptNote, .IsRequired = true});
}

struct SwitchArguments
{
	std::vector<EntityId> Entities;
	std::string Script;
	bool IsOn = true;
};
void Describe(StructBuilder<SwitchArguments>& type)
{
	type.Name("SwitchArguments");
	type.Field("Entities", &SwitchArguments::Entities, {.IsRequired = true});
	type.Field("Script", &SwitchArguments::Script, {.Note = s_ScriptNote, .IsRequired = true});
	type.Field("IsOn", &SwitchArguments::IsOn, {.IsRequired = true});
}

struct ReorderArguments
{
	std::vector<EntityId> Entities;
	std::string Script;
	int By = 0;
};
void Describe(StructBuilder<ReorderArguments>& type)
{
	type.Name("ReorderArguments");
	type.Field("Entities", &ReorderArguments::Entities, {.IsRequired = true});
	type.Field("Script", &ReorderArguments::Script, {.Note = s_ScriptNote, .IsRequired = true});
	type.Field("By", &ReorderArguments::By,
		{.Note = "How many places later it is called; -1: one earlier. Not further than to the first or the last",
			.IsRequired = true});
}

struct RunArguments
{
	std::string Text;
	EntityId Entity;
};
void Describe(StructBuilder<RunArguments>& type)
{
	type.Name("RunArguments");
	type.Field("Text", &RunArguments::Text,
		{.Note = "Lua: World.Find('Player').Position, or several lines with a return", .IsRequired = true});
	type.Field("Entity", &RunArguments::Entity,
		{.Note = "Is called entity in the text, and its first script self. Null: both are nil"});
}

struct ApiArguments
{
	std::string Find;
};
void Describe(StructBuilder<ApiArguments>& type)
{
	type.Name("ApiArguments");
	type.Field("Find", &ApiArguments::Find,
		{.Note = "What it has to do with: Physics, CastRay, entity:, touch. Empty: an overview with names only"});
}

// ---------------------------------------------------------------------------------------------------------------------

Json DescribePage(const ScriptPage& page)
{
	Json values = Json::MakeArray(), callbacks = Json::MakeArray(), hints = Json::MakeArray();
	for (const ScriptValueInfo& info : page.Values)
	{
		Json value = Json::MakeObject({{"Name", info.Name},
			{"Kind", info.Kind == ScriptValueKind::Asset ? Json(info.AssetKind) : ToJson(info.Kind)},
			{"Start", info.Start}, {"Valid", DescribeValid(info)}});
		if (!info.Note.empty())
			value.Set("Note", info.Note);
		values.Append(std::move(value));
	}
	for (const std::string& name : page.Callbacks)
		callbacks.Append(name);
	for (const std::string& hint : page.Hints)
		hints.Append(hint);
	Json out = Json::MakeObject(
		{{"Values", std::move(values)}, {"Callbacks", std::move(callbacks)}, {"Hints", std::move(hints)}});
	out.Set("Problem", page.Problem.empty() ? Json() : page.Problem.front().ToAnswer());
	return out;
}

// What whoever has just written a script wants to know at once.
Json DescribeWritten(const Session& session, AssetId script, const ScriptPage& page)
{
	Json hints = Json::MakeArray();
	for (const std::string& hint : page.Hints)
		hints.Append(hint);
	return Json::MakeObject({{"Asset", script.ToText()}, {"Path", session.Assets().Find(script)->Path},
		{"Hints", std::move(hints)}, {"Problem", page.Problem.empty() ? Json() : page.Problem.front().ToAnswer()}});
}

Result<Json> Create(Session& session, const CreateArguments& arguments)
{
	const std::filesystem::path path = PathFromUtf8(arguments.Path);
	if (path.extension() != ".lua")
		return Error{std::format("'{}' has to end in .lua", arguments.Path)};
	const Script content{arguments.Text.empty() ? MakeScriptStart(PathToUtf8(path.stem())) : arguments.Text};
	const Result<AssetId> made = session.Assets().Create(arguments.Path, AnyValue(TypeOf<Script>(), &content));
	if (!made)
		return made.GetError();
	Json out = DescribeWritten(session, *made, session.Scripts().Read(*made));
	// Whoever writes scripts wants names to be completed. Without that they can be written as well.
	if (const Result<bool> good =
			WriteHintFiles(session.ProjectFolder(), session.Scene().Registry(), session.ScriptFunctions());
		!good)
		out.Set("Warning", good.GetError().Describe());
	return out;
}

Result<Json> Read(Session& session, const ScriptArguments& arguments)
{
	const Result<AssetId> script = session.Scripts().Find(arguments.Script);
	if (!script)
		return script.GetError();
	const Result<std::shared_ptr<const Script>> text = session.Assets().Load<Script>(*script);
	if (!text)
		return text.GetError();
	Json out = Json::MakeObject(
		{{"Asset", script->ToText()}, {"Path", session.Assets().Find(*script)->Path}, {"Text", (*text)->Text}});
	const Json page = DescribePage(session.Scripts().Read(*script));
	for (const auto& [name, value] : page.AsObject())
		out.Set(name, value);
	return out;
}

Result<Json> ChangeText(Session& session, EditContext& edit, const std::string& script,
	const std::function<Result<void>(std::string& text)>& change)
{
	const Result<AssetId> found = session.Scripts().Find(script);
	if (!found)
		return found.GetError();
	const Result<void> good = edit.ChangeAsset(*found, Script::s_AssetKind,
		[&](const Type&, void* content) { return change(static_cast<Script*>(content)->Text); });
	if (!good)
		return good.GetError();
	return DescribeWritten(session, *found, session.Scripts().Read(*found));
}

Result<void> ReplaceOnce(std::string& text, const ReplaceArguments& arguments)
{
	const size_t at = arguments.Old.empty() ? std::string::npos : text.find(arguments.Old);
	if (at == std::string::npos)
		return Error{std::format("Old is not in {}. It has to be as it is there, with its tabs and line ends: "
								 "Script.Read gives the text",
			arguments.Script)};
	if (text.find(arguments.Old, at + 1) != std::string::npos)
		return Error{std::format("Old is more than once in {}. With more of what stands around it it is clear which "
								 "one is meant",
			arguments.Script)};
	text.replace(at, arguments.Old.size(), arguments.New);
	return {};
}

Result<Json> Check(Session& session, const CheckArguments& arguments)
{
	ScriptBook& book = session.Scripts();
	if (!arguments.Text.empty())
		return DescribePage(book.Check(arguments.Text, arguments.Script.empty() ? "Text" : arguments.Script));
	if (!arguments.Script.empty())
	{
		const Result<AssetId> script = book.Find(arguments.Script);
		return script ? Result(DescribePage(book.Read(*script))) : script.GetError();
	}
	Json scripts = Json::MakeArray(), entities = Json::MakeArray();
	int64_t count = 0;
	for (const AssetEntry* entry : session.Assets().All())
	{
		if (entry->Kind != Script::s_AssetKind)
			continue;
		count++;
		const AssetId id = entry->Id;
		if (const ScriptPage& page = book.Read(id); !page.Problem.empty() || !page.Hints.empty())
			scripts.Append(DescribeWritten(session, id, page));
	}
	session.Scene().Each<Scripts>(
		[&](Entity entity, const Scripts& used)
		{
			const std::vector<std::string> wrong = book.Check(used);
			if (wrong.empty())
				return;
			Json problems = Json::MakeArray();
			for (const std::string& problem : wrong)
				problems.Append(problem);
			entities.Append(Json::MakeObject({{"Entity", session.Scene().IdOf(entity).ToText()},
				{"Name", session.Scene().NameOf(entity)}, {"Problems", std::move(problems)}}));
		});
	return Json::MakeObject({{"Count", count}, {"Scripts", std::move(scripts)}, {"Entities", std::move(entities)}});
}

// ---------------------------------------------------------------------------------------------------------------------

Json DescribeUse(ScriptBook& book, const ScriptUse& use)
{
	Json values = Json::MakeObject();
	for (const ScriptValueInfo& info : book.Read(use.Script).Values)
	{
		const ScriptValue* set = use.Find(info.Name);
		values.Set(info.Name, set ? ReadScriptValue(info, set) : info.Start);
	}
	return Json::MakeObject({{"Values", std::move(values)}});
}

Result<void> SetValues(ScriptBook& book, ScriptUse& use, const Json& values)
{
	if (!values.IsObject())
		return Error{std::format("Values has to be an object, as in {{\"Speed\": 4}}, not {}", values.DescribeValue())};
	for (const auto& [name, value] : values.AsObject())
		if (const Result<void> good = book.SetValue(use, name, value); !good)
			return good;
	return {};
}

// `change` gets all scripts of an entity and the place at which the one is that was named, or the end. Returns what it
// returned for each of them.
Result<Json> ChangeUses(Session& session, EditContext& edit, const std::vector<EntityId>& entities,
	const std::string& name,
	const std::function<Result<Json>(Entity, std::vector<ScriptUse>&, std::vector<ScriptUse>::iterator, AssetId)>&
		change)
{
	Json answers = Json::MakeArray();
	for (const EntityId owner : entities)
	{
		const Result<Entity> entity = edit.Find(owner);
		if (!entity)
			return entity.GetError();
		const Scripts* before = edit.Scene().TryGet<Scripts>(*entity);
		Scripts after = before ? *before : Scripts();
		// One whose file is gone can still be taken away, by its id.
		const AssetId id = AssetId::Parse(name).value_or(AssetId());
		const bool isThere = id && std::ranges::find(after.List, id, &ScriptUse::Script) != after.List.end();
		const Result<AssetId> script = isThere ? Result(id) : session.Scripts().Find(name);
		if (!script)
			return script.GetError();
		Result<Json> answer =
			change(*entity, after.List, std::ranges::find(after.List, *script, &ScriptUse::Script), *script);
		if (!answer)
			return answer;
		if (!after.List.empty())
			edit.SetComponent(*entity, after);
		else if (before)
			if (const Result<void> good = edit.RemoveComponent(*entity, "Scripts"); !good)
				return good.GetError();
		answer->Set("Entity", owner.ToText());
		answers.Append(answer.Take());
	}
	return Json::MakeObject({{"Entities", std::move(answers)}});
}

Error NotAttached(const Session& session, Entity entity, AssetId script)
{
	return Error{std::format("{} does not have the script {}. Script.Attach gives it one",
		session.Scene().NameOf(entity), session.Assets().Find(script)->Path)};
}

// ---------------------------------------------------------------------------------------------------------------------

Result<Json> ReadProblems(const Session& session)
{
	const Simulation* game = session.Game();
	if (!game)
		return Error{"no game is being played. Play.Start begins one; Script.Check looks at scripts without one"};
	Json problems = Json::MakeArray();
	for (const ScriptProblem& problem : game->Scripts().Problems())
	{
		Json out = problem.What.ToAnswer();
		out.Set("Script", problem.Path);
		if (problem.Entity)
		{
			out.Set("Entity", problem.Entity.ToText());
			out.Set("EntityName", problem.EntityName);
		}
		if (!problem.Function.empty())
			out.Set("Function", problem.Function);
		out.Set("Step", problem.Step);
		out.Set("Times", problem.Times);
		problems.Append(std::move(out));
	}
	const ScriptCounts counts = game->Scripts().Counts();
	return Json::MakeObject({{"Problems", std::move(problems)}, {"Running", counts.Running},
		{"Stopped", counts.Stopped}, {"Bytes", counts.Bytes}});
}

Result<Json> RunLine(Session& session, const RunArguments& arguments)
{
	Simulation* game = session.Game();
	if (!game)
		return Error{
			"no game is being played, and scripts run nowhere else. Play.Start begins one, with Paused true if "
			"it shall wait"};
	ScriptWorld::Answer answer = game->Scripts().Evaluate(arguments.Text, arguments.Entity);
	if (!answer.Problem.empty())
		return answer.Problem.front().What;
	return Json::MakeObject({{"Value", std::move(answer.Value)}});
}

} // namespace

void AddScriptCommands(CommandRegistry& commands, Session& session)
{
	commands.AddAction<CreateArguments>(
		{"Script.Create", "New script",
			"Makes a script: a .lua file that says what entities do. It has to return a table; the engine calls its "
			"functions Create, FixedUpdate, Update, OnTouch and others with self as the table of one entity's script "
			"(self.Entity is the entity). Text is checked, and Problem says what is wrong with it; the file is written "
			"either way. Script.Attach puts it on an entity. Script.Api tells what scripts can call."},
		[&](const CreateArguments& arguments) { return Create(session, arguments); });
	commands.AddQuery<ScriptArguments>(
		{"Script.Read", "Read a script",
			"The Text of a script, the Values it wants to be given for each entity with what is valid, which of its "
			"functions the engine calls, Hints about what is probably a mistake, and the Problem if it cannot be "
			"used."},
		[&](const ScriptArguments& arguments) { return Read(session, arguments); });
	commands.AddEdit<WriteArguments>(
		{"Script.Write", "Write a script",
			"Replaces the whole text of a script and says what is wrong with it. It may be done while the game is "
			"played: the game takes the change over in its next step, and each script keeps what is in its self.",
			true},
		[&](EditContext& edit, const WriteArguments& arguments)
		{
			return ChangeText(session, edit, arguments.Script,
				[&](std::string& text) -> Result<void>
				{
					text = arguments.Text;
					return {};
				});
		});
	commands.AddEdit<ReplaceArguments>(
		{"Script.Replace", "Change a script",
			"Replaces one place in the text of a script and says what is wrong with it. As Script.Write it may be done "
			"while the game is played.",
			true},
		[&](EditContext& edit, const ReplaceArguments& arguments)
		{
			return ChangeText(
				session, edit, arguments.Script, [&](std::string& text) { return ReplaceOnce(text, arguments); });
		});
	commands.AddQuery<CheckArguments>(
		{"Script.Check", "Check scripts",
			"Looks for mistakes without playing: whether scripts can be read and run, whether their Values are right, "
			"and whether what is set for them at the open scene's entities still fits. Lists only what is wrong. What "
			"a "
			"function does wrong shows only when it is called: Play.Step, then Script.Problems."},
		[&](const CheckArguments& arguments) { return Check(session, arguments); });
	commands.AddEdit<AttachArguments>(
		{"Script.Attach", "Give entities a script",
			"Adds a script to the Scripts of each entity, which are called in this order, and sets its Values."},
		[&](EditContext& edit, const AttachArguments& arguments)
		{
			return ChangeUses(session, edit, arguments.Entities, arguments.Script,
				[&](Entity entity, std::vector<ScriptUse>& uses, std::vector<ScriptUse>::iterator at,
					AssetId script) -> Result<Json>
				{
					if (at != uses.end())
						return Error{std::format("{} has the script {} already. Script.SetValues sets its Values",
							edit.Scene().NameOf(entity), session.Assets().Find(script)->Path)};
					ScriptUse use{.Script = script};
					if (const Result<void> good = SetValues(session.Scripts(), use, arguments.Values); !good)
						return good.GetError();
					uses.push_back(use);
					return DescribeUse(session.Scripts(), use);
				});
		});
	commands.AddEdit<SetValuesArguments>(
		{"Script.SetValues", "Set values of a script",
			"Sets what a script is given at each of these entities when the game begins, and returns all of it. Those "
			"that are not named stay as they are."},
		[&](EditContext& edit, const SetValuesArguments& arguments)
		{
			return ChangeUses(session, edit, arguments.Entities, arguments.Script,
				[&](Entity entity, std::vector<ScriptUse>& uses, std::vector<ScriptUse>::iterator at,
					AssetId script) -> Result<Json>
				{
					if (at == uses.end())
						return NotAttached(session, entity, script);
					if (const Result<void> good = SetValues(session.Scripts(), *at, arguments.Values); !good)
						return good.GetError();
					return DescribeUse(session.Scripts(), *at);
				});
		});
	commands.AddEdit<DetachArguments>(
		{"Script.Detach", "Take a script away", "Removes a script and its Values from each of these entities."},
		[&](EditContext& edit, const DetachArguments& arguments)
		{
			return ChangeUses(session, edit, arguments.Entities, arguments.Script,
				[&](Entity entity, std::vector<ScriptUse>& uses, std::vector<ScriptUse>::iterator at,
					AssetId script) -> Result<Json>
				{
					if (at == uses.end())
						return NotAttached(session, entity, script);
					uses.erase(at);
					return Json::MakeObject();
				});
		});
	commands.AddEdit<SwitchArguments>(
		{"Script.Switch", "Switch a script on or off",
			"One that is off is not called at all when the game begins at these entities. What is set for it stays."},
		[&](EditContext& edit, const SwitchArguments& arguments)
		{
			return ChangeUses(session, edit, arguments.Entities, arguments.Script,
				[&](Entity entity, std::vector<ScriptUse>& uses, std::vector<ScriptUse>::iterator at,
					AssetId script) -> Result<Json>
				{
					if (at == uses.end())
						return NotAttached(session, entity, script);
					at->IsOn = arguments.IsOn;
					return Json::MakeObject();
				});
		});
	commands.AddEdit<ReorderArguments>(
		{"Script.Reorder", "Change the order of scripts",
			"The scripts of an entity are called one after the other. This moves one of them, and says its new Index."},
		[&](EditContext& edit, const ReorderArguments& arguments)
		{
			return ChangeUses(session, edit, arguments.Entities, arguments.Script,
				[&](Entity entity, std::vector<ScriptUse>& uses, std::vector<ScriptUse>::iterator at,
					AssetId script) -> Result<Json>
				{
					if (at == uses.end())
						return NotAttached(session, entity, script);
					const ptrdiff_t from = at - uses.begin(),
									to = std::clamp<ptrdiff_t>(from + arguments.By, 0, std::ssize(uses) - 1);
					const ScriptUse moved = *at;
					uses.erase(at);
					uses.insert(uses.begin() + to, moved);
					return Json::MakeObject({{"Index", static_cast<int64_t>(to)}});
				});
		});
	commands.AddQuery<NoArguments>({"Script.Problems", "Mistakes of scripts",
									   "What scripts of the game that is played did wrong: the message with file and "
									   "line, the Trace of how it came "
									   "there, the first Entity it happened at, in which Function and Step, and how "
									   "many Times. A script that made "
									   "a mistake is not called any more until its file is changed; all others go on."},
		[&](const NoArguments&) { return ReadProblems(session); });
	commands.AddAction<RunArguments>(
		{"Script.Run", "Run a line of Lua",
			"Runs Lua in the game that is played, between two steps, and returns its Value: to look at anything "
			"scripts "
			"can see, or to try something. What it changes is changed in the game, never in the scene."},
		[&](const RunArguments& arguments) { return RunLine(session, arguments); });
	commands.AddQuery<ApiArguments>(
		{"Script.Api", "What scripts can do",
			"What scripts can call, and what it takes and gives. A component's fields are there under the names that "
			"Component.Types lists: self.Entity.Transform.Position."},
		[&](const ApiArguments& arguments) -> Result<Json>
		{
			Json out = DescribeApi(arguments.Find, session.ScriptFunctions());
			if (const Json* found = out.Find("Found"); found && found->AsArray().empty())
				return Error{
					std::format("nothing that scripts can call has to do with '{}'. Without Find all names are "
								"listed",
						arguments.Find)};
			return out;
		});
	commands.AddAction<NoArguments>({"Script.WriteHints", "Write hints for text editors",
										"Writes what scripts can call into the project's folder .lua-api, so that text "
										"editors with the Lua language "
										"server complete names and show notes. Script.Create does that as well."},
		[&](const NoArguments&) -> Result<Json>
		{
			if (!session.Project())
				return Error{std::string(NoProjectIsOpen)};
			const Result<bool> written =
				WriteHintFiles(session.ProjectFolder(), session.Scene().Registry(), session.ScriptFunctions());
			return written ? Result(Json::MakeObject({{"HasChanged", *written}})) : written.GetError();
		});
}

} // namespace Engine::Editor
