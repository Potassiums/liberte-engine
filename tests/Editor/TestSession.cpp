#include "Editor/Session.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/World/Scene.h"
#include "Engine/World/Transform.h"
#include "TemporaryFolder.h"
#include "Unit/SampleComponents.h"

#include <random>

using namespace Engine;
using namespace Engine::Editor;
using namespace Engine::Samples;

namespace
{

struct Fixture
{
	Fixture()
	{
		Log::SetEcho(false);
		REQUIRE(Components.Add<Transform>().IsOk());
		Register(Components);
		Editor = std::make_unique<Session>(Components);
	}

	Json Run(std::string_view command, std::string_view arguments = "{}", const RunOptions& options = {})
	{
		Result<Json> result = Editor->Run(command, *ReadJson(arguments), options);
		REQUIRE_MESSAGE(result.IsOk(), result.GetError().Describe());
		return result.Take();
	}
	std::string FailureOf(std::string_view command, std::string_view arguments = "{}")
	{
		const std::string before = Text();
		const Result<Json> result = Editor->Run(command, *ReadJson(arguments));
		CHECK_EQ(Text(), before); // A command that fails has changed nothing.
		return result ? "no error" : result.GetError().Describe();
	}
	std::string Create(std::string_view name, std::string_view parent = {})
	{
		Json arguments = Json::MakeObject({{"Name", name}});
		if (!parent.empty())
			arguments.Set("Parent", parent);
		return Editor->Run("Entity.Create", arguments)->Find("Entity")->AsString();
	}
	// Fills in ids for $1, $2, ...
	static std::string With(std::string text, const std::vector<std::string>& ids)
	{
		for (size_t i = 0; i < ids.size(); i++)
			for (size_t at; (at = text.find("$" + std::to_string(i + 1))) != std::string::npos;)
				text.replace(at, 2, "\"" + ids[i] + "\"");
		return text;
	}
	std::string Text() const { return WriteJson(SaveScene(Editor->Scene())); }
	// "a(b c(d))"
	std::string Tree(Entity parent = Entity::None) const
	{
		std::string out;
		for (const Entity entity : Editor->Scene().ChildrenOf(parent))
		{
			out += (out.empty() ? "" : " ") + Editor->Scene().NameOf(entity);
			if (!Editor->Scene().ChildrenOf(entity).empty())
				out += "(" + Tree(entity) + ")";
		}
		return out;
	}
	Entity Find(std::string_view id) const { return Editor->Scene().Find(*EntityId::Parse(id)); }
	template <class T>
	const T& Get(std::string_view id) const
	{
		return *Editor->Scene().TryGet<T>(Find(id));
	}

	ComponentRegistry Components;
	std::unique_ptr<Session> Editor;
};

} // namespace

TEST_SUITE_BEGIN("Session");

TEST_CASE_FIXTURE(Fixture, "Each kind of edit is undone and redone")
{
	std::vector<std::string> states = {Text()};
	std::vector<std::string> labels;
	const auto step = [&](std::string_view command, const std::string& arguments)
	{
		const Json result = Run(command, arguments);
		states.push_back(Text());
		REQUIRE_NE(states[states.size() - 2], states.back());
		labels.push_back(Editor->Commands().Find(command)->Label);
		return result;
	};
	const std::string a = step("Entity.Create", R"({"Name": "a"})").Find("Entity")->AsString();
	const std::string b = step("Entity.Create",
		With(R"({"Name": "b", "Parent": $1, "Components": {"Everything": {"Target": $1}, "Health": {"Points": 5}}})",
			{a}))
							  .Find("Entity")
							  ->AsString();
	step("Entity.Rename", With(R"({"Entity": $1, "Name": "root"})", {a}));
	step("Component.Set",
		With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Position.y": 2, "Rotation": [0, 45, 0]}})",
			{a}));
	step("Component.Add", With(R"({"Entities": [$1, $2], "Component": "Marker"})", {a, b}));
	step("Entity.Duplicate", With(R"({"Entities": [$1]})", {a}));
	CHECK_EQ(Tree(), "root(b) root 2(b)");
	step("Entity.Reparent", With(R"({"Entities": [$1], "Parent": null, "Index": 0})", {b}));
	CHECK_EQ(Tree(), "b root root 2(b)");
	step("Component.Remove", With(R"({"Entities": [$1], "Component": "Health"})", {b}));
	step("Entity.Delete", With(R"({"Entities": [$1, $2]})", {a, b}));
	CHECK_EQ(Tree(), "root 2(b)");

	for (int round = 0; round < 2; round++)
	{
		for (size_t i = labels.size(); i-- > 0;)
		{
			CHECK_EQ(Run("Edit.Undo").Find("Label")->AsString(), labels[i]);
			CHECK_EQ(Text(), states[i]);
		}
		CHECK_EQ(FailureOf("Edit.Undo"), "there is nothing to undo");
		for (size_t i = 0; i < labels.size(); i++)
		{
			CHECK_EQ(Run("Edit.Redo").Find("Label")->AsString(), labels[i]);
			CHECK_EQ(Text(), states[i + 1]);
		}
		CHECK_EQ(FailureOf("Edit.Redo"), "there is nothing to redo");
	}
}

TEST_CASE_FIXTURE(Fixture, "Any sequence of edits can be taken back and done again")
{
	std::mt19937 random(7);
	std::vector<std::string> states = {Text()};
	int refused = 0;
	for (int i = 0; i < 400; i++)
	{
		const std::vector<Entity> all = Editor->Scene().InOrder();
		const auto any = [&]() -> Json
		{ return all.empty() ? Json() : Json(Editor->Scene().IdOf(all[random() % all.size()]).ToText()); };
		const Json several = Json::MakeArray({any(), any()});
		const Json index = static_cast<int>(random() % 5) - 1;
		Result<Json> result = Error{};
		// Copying makes the scene grow quickly; above 30 entities something is deleted instead.
		switch (all.size() < 5 ? 0 : all.size() > 30 ? 3 : random() % 8)
		{
		case 0:
			result = Editor->Run("Entity.Create",
				Json::MakeObject({{"Name", std::format("e{}", i)}, {"Parent", any()}, {"Index", index}}));
			break;
		case 1:
			result = Editor->Run("Entity.Reparent",
				Json::MakeObject({{"Entities", several}, {"Parent", random() % 4 ? any() : Json()}, {"Index", index}}));
			break;
		case 2:
			result = Editor->Run("Entity.Duplicate", Json::MakeObject({{"Entities", Json::MakeArray({any()})}}));
			break;
		case 3:
			result = Editor->Run("Entity.Delete", Json::MakeObject({{"Entities", Json::MakeArray({any()})}}));
			break;
		case 4:
			result = Editor->Run(
				"Component.Add", Json::MakeObject({{"Entities", Json::MakeArray({any()})}, {"Component", "Health"}}));
			break;
		case 5:
			result =
				Editor->Run("Component.Remove", Json::MakeObject({{"Entities", several}, {"Component", "Health"}}));
			break;
		case 6:
			result =
				Editor->Run("Entity.Rename", Json::MakeObject({{"Entity", any()}, {"Name", std::format("r{}", i)}}));
			break;
		default:
			result = Editor->Run("Component.Set",
				Json::MakeObject({{"Entities", several}, {"Component", "Transform"},
					{"Values", Json::MakeObject({{"Position.x", i}})}}),
				{.MergeKey = random() % 2 ? "drag" : ""});
		}
		const std::string text = Text();
		if (!result)
		{
			refused++;
			CHECK_EQ(text, states.back());
		}
		else if (Editor->GetHistory().Steps().size() == states.size())
			states.push_back(text);
		else
			states.back() = text; // Merged with the last step, or it changed nothing.
	}
	REQUIRE_GT(states.size(), 250);
	CHECK_GT(refused, 20);
	REQUIRE_EQ(Editor->GetHistory().Steps().size() + 1, states.size());
	for (int round = 0; round < 2; round++)
	{
		for (size_t i = states.size() - 1; i-- > 0;)
		{
			Run("Edit.Undo");
			REQUIRE(Text() == states[i]);
		}
		for (size_t i = 1; i < states.size(); i++)
		{
			Run("Edit.Redo");
			REQUIRE(Text() == states[i]);
		}
	}
}

TEST_CASE_FIXTURE(Fixture, "A new edit after undoing drops what was undone")
{
	Create("a");
	Create("b");
	Run("Edit.Undo");
	Create("c");
	CHECK_EQ(FailureOf("Edit.Redo"), "there is nothing to redo");
	CHECK_EQ(Tree(), "a c");
}

TEST_CASE_FIXTURE(Fixture, "Dragging is one step, and a value that did not change is none")
{
	const std::string a = Create("a");
	const std::string before = Text();
	const auto drag = [&](int x)
	{
		Run("Component.Set",
			With(std::format(R"({{"Entities": [$1], "Component": "Transform", "Values": {{"Position.x": {}}}}})", x),
				{a}),
			{.MergeKey = "drag 1"});
	};
	for (int x = 1; x <= 100; x++)
		drag(x);
	CHECK_EQ(Editor->GetHistory().Steps().size(), 2);
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);
	Run("Edit.Redo");
	CHECK_EQ(Get<Transform>(a).Position.x, 100);

	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Position.x": 100}})", {a}));
	CHECK_EQ(Editor->GetHistory().Steps().size(), 2);
}

TEST_CASE_FIXTURE(Fixture, "A group is one step, and can be cancelled")
{
	Create("before");
	const std::string before = Text();
	Run("Edit.BeginGroup", R"({"Label": "Build a table"})");
	const std::string table = Create("table");
	Run("Edit.BeginGroup", R"({"Label": "Legs"})");
	Create("leg", table);
	Create("leg", table);
	Run("Edit.EndGroup");
	CHECK_EQ(FailureOf("Edit.Undo"),
		"the group \"Build a table\" is still open. Close it with Edit.EndGroup or Edit.CancelGroup before undoing");
	CHECK(Editor->IsModified());
	Run("Edit.EndGroup");
	CHECK_EQ(FailureOf("Edit.EndGroup"), "no group is open. Edit.BeginGroup opens one");
	const std::string after = Text();
	CHECK_EQ(Run("Edit.Undo").Find("Label")->AsString(), "Build a table");
	CHECK_EQ(Text(), before);
	Run("Edit.Redo");
	CHECK_EQ(Text(), after);

	Run("Edit.BeginGroup", R"({"Label": "Mistake"})");
	Create("wrong");
	Run("Edit.CancelGroup");
	CHECK_EQ(Text(), after);
	CHECK_EQ(Editor->GetHistory().Steps().size(), 2);
}

TEST_CASE_FIXTURE(Fixture, "A command that fails halfway changes nothing")
{
	const std::string a = Create("a"), b = Create("b");
	Run("Component.Add", With(R"({"Entities": [$2], "Component": "Health"})", {a, b}));
	const size_t steps = Editor->GetHistory().Steps().size();
	CHECK_EQ(FailureOf("Component.Add", With(R"({"Entities": [$1, $2], "Component": "Health"})", {a, b})),
		"\"b\" already has a Health");
	CHECK_EQ(FailureOf("Component.Set",
				 With(R"({"Entities": [$2], "Component": "Health", "Values": {"Points": 1, "Most": -1}})", {a, b})),
		"Health.Most has to be a whole number of at least 1, not the number -1");
	CHECK_EQ(FailureOf("Entity.Create", R"({"Components": {"Health": {}, "Halth": {}}})"),
		"unknown component 'Halth'. Did you mean 'Health'? There are Everything, Health, Marker and Transform");
	CHECK_EQ(Editor->GetHistory().Steps().size(), steps);
}

TEST_CASE_FIXTURE(Fixture, "Fields that depend on each other are changed together")
{
	const std::string a = Create("a");
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Health"})", {a}));
	CHECK_EQ(FailureOf(
				 "Component.Set", With(R"({"Entities": [$1], "Component": "Health", "Values": {"Points": 200}})", {a})),
		"Health: Points must not be above Most");
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Health", "Values": {"Points": 200, "Most": 200}})", {a}));
	CHECK_EQ(Get<Health>(a).Points, 200);
}

TEST_CASE_FIXTURE(Fixture, "Wrong commands and arguments are explained")
{
	const std::string a = Create("a"), b = Create("b", a);
	CHECK(FailureOf("Entity.Crate")
			.starts_with("unknown command 'Entity.Crate'. Did you mean 'Entity.Create'? There are Entity.Create, "
						 "Entity.Delete,"));
	CHECK_EQ(FailureOf("Entity.Delete"), "Entity.Delete.Entities is missing. It has to be a list, each element the id "
										 "of an entity (16 hexadecimal digits) or null");
	CHECK_EQ(FailureOf("Entity.Create", R"({"Nmae": "x"})"),
		"Entity.Create has no field 'Nmae'. Did you mean 'Name'? It has Name, Parent, Index and Components");
	CHECK_EQ(FailureOf("Entity.Create", R"({"Name": ""})"), "an entity needs a name");
	CHECK_EQ(FailureOf("Entity.Create", R"({"Components": []})"),
		"Entity.Create.Components has to be an object, not a list of 0");
	CHECK_EQ(FailureOf("Entity.Delete", R"({"Entities": ["00000000000000ff"]})"),
		"there is no entity with the id 00000000000000ff");
	CHECK_EQ(FailureOf("Entity.Delete", R"({"Entities": [null]})"), "an entity is needed, not null");
	CHECK_EQ(FailureOf("Entity.Reparent", With(R"({"Entities": [$1], "Parent": $2})", {a, b})),
		"\"a\" cannot go into \"b\", which is inside it");
	CHECK_EQ(FailureOf("Entity.Reparent", With(R"({"Entities": [$1], "Parent": $1})", {a, b})),
		"\"a\" cannot be its own parent");
	CHECK_EQ(FailureOf("Component.Set", With(R"({"Entities": [$1], "Component": "Health", "Values": {}})", {a, b})),
		"\"a\" has no Health. It has Transform");
	CHECK_EQ(FailureOf("Component.Set",
				 With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Positoin": 1}})", {a, b})),
		"Transform has no field 'Positoin'. Did you mean 'Position'? It has Position, Rotation and Scale");
	CHECK_EQ(FailureOf("Component.Remove", With(R"({"Entities": [$1], "Component": "Marker"})", {a, b})),
		"\"a\" has no Marker. It has Transform");
}

TEST_CASE_FIXTURE(Fixture, "An entity put below another stays where it is")
{
	const std::string parent = Create("parent"), child = Create("child");
	Run("Component.Set",
		With(
			R"({"Entities": [$1], "Component": "Transform", "Values": {"Position": [1, 2, 3], "Rotation": [10, 20, 30], "Scale": [2, 2, 2]}})",
			{parent}));
	Run("Component.Set",
		With(
			R"({"Entities": [$1], "Component": "Transform", "Values": {"Position": [-4, 5, 6], "Rotation": [40, -50, 60], "Scale": [1, 2, -3]}})",
			{child}));
	const mat4 before = WorldMatrix(Editor->Scene(), Find(child));
	Run("Entity.Reparent", With(R"({"Entities": [$2], "Parent": $1})", {parent, child}));
	CHECK_EQ(Tree(), "parent(child)");
	const mat4 after = WorldMatrix(Editor->Scene(), Find(child));
	for (int column = 0; column < 4; column++)
		CHECK_LT(glm::distance(before[column], after[column]), 1e-4f);

	const Transform local = Get<Transform>(child);
	Run("Entity.Reparent", With(R"({"Entities": [$2], "Parent": null, "KeepPlace": false})", {parent, child}));
	CHECK_EQ(Get<Transform>(child).Position, local.Position);

	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Scale.x": 0}})", {parent}));
	CHECK_EQ(FailureOf("Entity.Reparent", With(R"({"Entities": [$2], "Parent": $1})", {parent, child})),
		"\"child\" cannot keep its place, because \"parent\" is scaled to nothing. With KeepPlace false it can go "
		"there");
}

TEST_CASE_FIXTURE(Fixture, "Several entities land together, at the place asked for")
{
	std::vector<std::string> ids;
	for (const char* name : {"a", "b", "c", "d", "e", "f"})
		ids.push_back(Create(name));
	const auto move = [&](const std::string& entities, int index)
	{
		Run("Entity.Reparent",
			With(
				"{\"Entities\": [" + entities + "], \"Parent\": null, \"Index\": " + std::to_string(index) + "}", ids));
		const std::string tree = Tree();
		Run("Edit.Undo");
		return tree;
	};
	CHECK_EQ(move("$1", 1), "b a c d e f");
	CHECK_EQ(move("$1", 5), "b c d e f a");
	CHECK_EQ(move("$1", -1), "b c d e f a");
	CHECK_EQ(move("$6", 0), "f a b c d e");
	CHECK_EQ(move("$5, $1", 2), "b c a e d f"); // In the order of the outliner, whatever order they are named in.
	CHECK_EQ(move("$2, $4, $6", 0), "b d f a c e");
	CHECK_EQ(move("$2, $4, $6", 3), "a c e b d f");
	CHECK_EQ(move("$1, $2, $3", 1), "d a b c e f");
	CHECK_EQ(move("$1, $3", 100), "b d e f a c");
}

TEST_CASE_FIXTURE(Fixture, "Copies refer to each other as the originals do")
{
	const std::string a = Create("a"), b = Create("b", a), other = Create("other");
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Everything", "Fields": {"Target": $2}})", {a, b}));
	Run("Component.Add",
		With(R"({"Entities": [$2], "Component": "Everything", "Fields": {"Target": $3}})", {a, b, other}));
	const Json result =
		Run("Entity.Duplicate", With(R"({"Entities": [$1, $2]})", {a, b})); // b is inside a: copied once.
	CHECK_EQ(Tree(), "a(b) a 2(b) other");
	REQUIRE_EQ(result.Find("Entities")->AsArray().size(), 1);
	const std::string copy = result.Find("Entities")->AsArray()[0].AsString();
	const Entity copyOfB = Editor->Scene().ChildrenOf(Find(copy))[0];
	CHECK_EQ(Get<Everything>(copy).Target, Editor->Scene().IdOf(copyOfB));
	CHECK_EQ(Editor->Scene().TryGet<Everything>(copyOfB)->Target.ToText(), other);
	Run("Entity.Duplicate", With(R"({"Entities": [$1]})", {a}));
	CHECK_EQ(Tree(), "a(b) a 3(b) a 2(b) other");
}

TEST_CASE_FIXTURE(Fixture, "Unsaved work is not thrown away by accident")
{
	const Tests::TemporaryFolder folder;
	const std::string path = PathToUtf8(folder / "EngineTestSession.scene");
	const std::string withPath = std::format(R"({{"Path": "{}"}})", path);
	CHECK_FALSE(Editor->IsModified());
	CHECK_EQ(FailureOf("Scene.Save"), "the scene has no file yet, so Scene.Save needs a Path");
	Create("a");
	CHECK(Editor->IsModified());
	CHECK_EQ(FailureOf("Scene.New"),
		"the scene has unsaved changes. Save it with Scene.Save, or give Scene.New DiscardChanges: true");
	Run("Scene.Save", withPath);
	CHECK_FALSE(Editor->IsModified());

	Create("b");
	CHECK(Editor->IsModified());
	Run("Edit.Undo");
	CHECK_FALSE(Editor->IsModified()); // Back at what was saved.
	Run("Edit.Undo");
	CHECK(Editor->IsModified());
	Create("c"); // What was saved cannot be reached any more, though as many steps are done as then.
	CHECK(Editor->IsModified());
	CHECK_EQ(FailureOf("Scene.Open", withPath),
		"the scene has unsaved changes. Save it with Scene.Save, or give Scene.Open DiscardChanges: true");

	Run("Scene.Save");
	const std::string saved = Text();
	Run("Scene.New");
	CHECK_EQ(Tree(), "");
	CHECK_FALSE(Editor->GetHistory().CanUndo());
	CHECK(Run("Scene.Open", withPath).Find("Problems")->AsArray().empty());
	CHECK_EQ(Text(), saved);
	CHECK_FALSE(Editor->IsModified());

	std::filesystem::remove(path);
	CHECK(FailureOf("Scene.Open", withPath).find("EngineTestSession.scene") != std::string::npos);
	CHECK_EQ(Text(), saved); // The open scene is still there.
}

TEST_CASE_FIXTURE(Fixture, "The history forgets its oldest steps, not the way back to what was saved")
{
	const std::string a = Create("a");
	for (size_t i = 0; i < History::MostSteps + 10; i++)
		Run("Component.Set",
			With(
				std::format(R"({{"Entities": [$1], "Component": "Transform", "Values": {{"Position.x": {}}}}})", i + 1),
				{a}));
	CHECK_EQ(Editor->GetHistory().Steps().size(), History::MostSteps);
	while (Editor->GetHistory().CanUndo())
		Run("Edit.Undo");
	CHECK_EQ(Get<Transform>(a).Position.x, 10);
	CHECK(Editor->IsModified());
}

TEST_CASE_FIXTURE(Fixture, "Undoing works after a component's plugin is gone")
{
	const std::string a = Create("a");
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Health", "Fields": {"Points": 7}})", {a}));
	Run("Component.Remove", With(R"({"Entities": [$1], "Component": "Health"})", {a}));
	Components.Remove(*Components.Find<Health>()); // Nothing in the world has one now.
	Run("Edit.Undo");
	const World& world = Editor->Scene();
	REQUIRE_EQ(world.KeptOf(Find(a)).size(), 1);
	CHECK_EQ(world.KeptOf(Find(a))[0].Data.Fields.Find("Points")->AsInteger(), 7);
	CHECK(FailureOf("Component.Set", With(R"({"Entities": [$1], "Component": "Health", "Values": {"Points": 1}})", {a}))
			.starts_with(
				"Health of \"a\" cannot be changed, because it could not be read: unknown component 'Health'"));
	Run("Component.Remove", With(R"({"Entities": [$1], "Component": "Health"})", {a}));
	CHECK(world.KeptOf(Find(a)).empty());
	Run("Edit.Undo");
	Run("Edit.Undo");
	CHECK(world.KeptOf(Find(a)).empty());
}

TEST_CASE_FIXTURE(Fixture, "Every command says what it does and what it takes")
{
	for (const auto& command : Editor->Commands().All())
	{
		INFO(command->Id);
		CHECK(command->Id.find('.') != std::string::npos);
		CHECK(command->Note.ends_with("."));
		CHECK(CheckType(*command->Arguments).IsOk());
	}
}

TEST_SUITE_END();
