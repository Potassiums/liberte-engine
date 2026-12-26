// Prefabs, their copies in scenes, and what happens to those when a prefab changes.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Reflect/Value.h"
#include "Engine/World/Scene.h"
#include "Engine/World/Transform.h"
#include "TemporaryFolder.h"
#include "Unit/SampleComponents.h"

#include <algorithm>
#include <format>
#include <random>

using namespace Engine;
using namespace Engine::Samples;

namespace
{

struct Stage
{
	Stage()
	{
		Log::SetEcho(false);
		REQUIRE(Registry.Add<Transform>().IsOk());
		Register(Registry);
		Assets.Open(Folder.Path());
	}

	// Writes the only root of a world into a prefab, a new one or the one that is there.
	AssetId Save(const std::string& name, const World& content)
	{
		AnyValue value(TypeOf<Prefab>());
		*static_cast<Prefab*>(value.Data()) = SavePrefab(content);
		const std::string path = "Prefabs/" + name + ".prefab";
		if (const AssetEntry* entry = Assets.FindFile(path))
		{
			const AssetId id = entry->Id;
			REQUIRE(Assets.WriteValues(id, value).IsOk());
			return id;
		}
		const Result<AssetId> made = Assets.Create(path, value);
		REQUIRE_MESSAGE(made.IsOk(), made.GetError().Describe());
		return *made;
	}
	std::unique_ptr<World> Open(AssetId prefab) { return Get(prefab)->Entities->Copy(); }
	std::shared_ptr<const PrefabContent> Get(AssetId prefab)
	{
		const auto content = Prefabs.Get(prefab);
		REQUIRE_MESSAGE(content.IsOk(), content.GetError().Describe());
		return *content;
	}
	Entity Place(World& world, AssetId prefab, const std::string& name, EntityId id, Entity parent = Entity::None)
	{
		const Entity root = world.Create(name, parent, World::AtEnd, id);
		const auto made = MakeCopy(world, root, {prefab, id, nullptr, {}}, Get(prefab));
		REQUIRE_MESSAGE(made.IsOk(), made.GetError().Describe());
		CHECK(made->empty());
		return root;
	}
	std::unique_ptr<World> Reload(const World& world, size_t problems = 0)
	{
		Result<LoadedScene> scene = LoadScene(Registry, *ReadJson(WriteJson(SaveScene(world))), "A.scene", &Prefabs);
		REQUIRE_MESSAGE(scene.IsOk(), scene.GetError().Describe());
		CHECK_EQ(scene->Problems.size(), problems);
		return std::move(scene->Content);
	}
	size_t Refresh(World& world) { return RefreshCopies(world, Prefabs).size(); }

	Tests::TemporaryFolder Folder;
	ComponentRegistry Registry;
	AssetDatabase Assets;
	PrefabBook Prefabs{Registry, Assets};
};

// Everything there is, also of the parts of copies, one line for each entity.
std::string Describe(const World& world, Entity from = Entity::None)
{
	std::string out;
	for (const Entity entity : world.InOrder(from))
	{
		const Entity parent = world.ParentOf(entity);
		out += std::format("{} \"{}\" in {}{}:", world.IdOf(entity).ToText(), world.NameOf(entity),
			parent == Entity::None ? "nothing" : world.IdOf(parent).ToText(), world.LinkOf(entity) ? ", a copy" : "");
		for (const std::string& name : world.ComponentsOf(entity))
			out += std::format(" {} {}", name, WriteJson(world.Read(entity, name)->Fields, JsonStyle::Compact));
		out += "\n";
	}
	return out;
}

std::string Tree(const World& world, Entity parent = Entity::None)
{
	std::string out;
	for (const Entity entity : world.ChildrenOf(parent))
	{
		out += (out.empty() ? "" : " ") + world.NameOf(entity);
		if (!world.ChildrenOf(entity).empty())
			out += "(" + Tree(world, entity) + ")";
	}
	return out;
}

Entity Named(const World& world, std::string_view name, Entity from = Entity::None)
{
	for (const Entity entity : world.InOrder(from))
		if (world.NameOf(entity) == name)
			return entity;
	FAIL("there is no " << name);
	return Entity::None;
}

// A lamp with a bulb that names its shade, and a shade that names the lamp.
struct Lamp
{
	explicit Lamp(const ComponentRegistry& registry)
		: Content(registry),
		  Root(Content.Create("Lamp", Entity::None, World::AtEnd, {0x100})),
		  Bulb(Content.Create("Bulb", Root, World::AtEnd, {0x200})),
		  Shade(Content.Create("Shade", Root, World::AtEnd, {0x300})),
		  Screw(Content.Create("Screw", Shade, World::AtEnd, {0x400}))
	{
		Content.Add<Transform>(Root).Scale = vec3(2);
		Content.Add<Transform>(Bulb).Position = {0, 1, 0};
		Content.Add<Everything>(Bulb, {.Number = 3, .Text = "warm", .Target = {0x300}, .Words = {"a", "b"}});
		Content.Add<Health>(Shade);
		Content.Add<Everything>(Shade).Target = {0x100};
	}
	World Content;
	Entity Root, Bulb, Shade, Screw;
};

} // namespace

TEST_SUITE_BEGIN("Prefabs");

TEST_CASE_FIXTURE(Stage, "A copy has everything of its prefab, under ids of its own")
{
	const Lamp lamp(Registry);
	const AssetId prefab = Save("Lamp", lamp.Content);
	World world(Registry);
	const Entity first = Place(world, prefab, "Lamp", {0xA0000});
	const Entity second = Place(world, prefab, "Lamp 2", {0xB0000});
	CHECK_EQ(Tree(world), "Lamp(Bulb Shade(Screw)) Lamp 2(Bulb Shade(Screw))");
	for (const Entity copy : {first, second})
	{
		const Entity bulb = Named(world, "Bulb", copy), shade = Named(world, "Shade", copy);
		CHECK_EQ(world.TryGet<Transform>(copy)->Scale, vec3(2));
		CHECK_EQ(world.TryGet<Everything>(bulb)->Text, "warm");
		CHECK_EQ(world.TryGet<Everything>(bulb)->Target, world.IdOf(shade));
		CHECK_EQ(world.TryGet<Everything>(shade)->Target, world.IdOf(copy));
		CHECK_EQ(FindCopy(world, bulb), copy);
		CHECK_EQ(FindCopy(world, copy), copy);
		CHECK_EQ(world.LinkOf(copy)->Content->Entities->NameOf(FindOriginal(world, copy, shade)), "Shade");
		CHECK_EQ(FindPart(world, copy, FindOriginal(world, copy, shade)), shade);
	}
	CHECK_EQ(world.IdOf(Named(world, "Bulb", second)), EntityId{0xB0200});
	const Entity other = world.Create("Other", Named(world, "Bulb", first));
	CHECK_EQ(FindCopy(world, other), Entity::None);
	CHECK_EQ(CountPartsBelow(world, first), 2);
	CHECK_EQ(CountPartsBelow(world, Named(world, "Bulb", first)), 0);
	CHECK_EQ(CountPartsBelow(world, Entity::None), 0);
}

TEST_CASE_FIXTURE(Stage, "A reference to a part leads there again when the prefab has lost it for a while")
{
	Lamp lamp(Registry);
	const AssetId prefab = Save("Lamp", lamp.Content);
	World world(Registry);
	const Entity copy = Place(world, prefab, "Lamp", {0xA0000});
	const Entity bulb = Named(world, "Bulb", copy);
	const EntityId screw = world.IdOf(Named(world, "Screw", copy));
	world.TryGet<Everything>(bulb)->Target = screw;
	const std::string before = Describe(world);
	const std::unique_ptr<World> whole = lamp.Content.Copy();
	lamp.Content.Destroy(lamp.Screw);
	Save("Lamp", lamp.Content);
	Refresh(world);
	CHECK_EQ(Tree(world), "Lamp(Bulb Shade)");
	CHECK_EQ(world.TryGet<Everything>(bulb)->Target, screw);
	const std::unique_ptr<World> reloaded = Reload(world);
	Save("Lamp", *whole);
	for (World* each : {&world, reloaded.get()})
	{
		Refresh(*each);
		CHECK_EQ(Describe(*each), before);
	}
}

TEST_CASE_FIXTURE(Stage, "A scene has only what is different about a copy")
{
	const Lamp lamp(Registry);
	const AssetId prefab = Save("Lamp", lamp.Content);
	World world(Registry);
	const Entity plain = Place(world, prefab, "Lamp", {0xA0000});
	const Entity copy = Place(world, prefab, "Red lamp", {0xB0000});
	world.TryGet<Transform>(copy)->Position = {1, 2, 3};
	world.TryGet<Transform>(copy)->Scale = vec3(4);
	const Entity bulb = Named(world, "Bulb", copy);
	Everything& what = *world.TryGet<Everything>(bulb);
	what.Tint = {1, 0, 0};
	what.Target = world.IdOf(plain); // Outside of the copy.
	what.Words[1] = "c";
	world.SetName(bulb, "Red bulb");
	world.Add<Marker>(bulb);
	world.Remove<Health>(Named(world, "Shade", copy));
	world.TryGet<Everything>(Named(world, "Shade", copy))->Target = world.IdOf(bulb); // Inside of it.
	world.Destroy(Named(world, "Screw", copy));
	world.Create("Moth", bulb, World::AtEnd, {0xC0000});
	const std::string expected = std::format(R"({{
	"format": 1,
	"kind": "Scene",
	"versions": {{
		"Everything": 1,
		"Marker": 1,
		"Transform": 1
	}},
	"entities": [
		{{
			"id": "00000000000a0000",
			"name": "Lamp",
			"prefab": "{0}",
			"place": {{
				"Position": [0, 0, 0],
				"Rotation": [0, 0, 0, 1]
			}}
		}},
		{{
			"id": "00000000000b0000",
			"name": "Red lamp",
			"prefab": "{0}",
			"place": {{
				"Position": [1, 2, 3],
				"Rotation": [0, 0, 0, 1]
			}},
			"changed": {{
				"Transform": {{
					"Scale": [4, 4, 4]
				}}
			}},
			"parts": {{
				"0000000000000200": {{
					"name": "Red bulb",
					"changed": {{
						"Everything": {{
							"Tint": [1, 0, 0],
							"Target": "00000000000a0000",
							"Words[1]": "c"
						}}
					}},
					"added": {{
						"Marker": {{}}
					}}
				}},
				"0000000000000300": {{
					"changed": {{
						"Everything": {{
							"Target": "0000000000000200"
						}}
					}},
					"removed": ["Health"]
				}}
			}},
			"without": ["0000000000000400"]
		}},
		{{
			"id": "00000000000c0000",
			"name": "Moth",
			"parent": "00000000000b0000",
			"below": "0000000000000200",
			"components": {{}}
		}}
	]
}}
)",
		prefab.ToText());
	CHECK_EQ(WriteJson(SaveScene(world)), expected);
	const std::unique_ptr<World> loaded = Reload(world);
	CHECK_EQ(Describe(*loaded), Describe(world));
	CHECK_EQ(WriteJson(SaveScene(*loaded)), expected);
}

TEST_CASE_FIXTURE(Stage, "Copies follow their prefab in everything that is not different about them")
{
	Lamp lamp(Registry);
	const AssetId prefab = Save("Lamp", lamp.Content);
	World world(Registry);
	const Entity plain = Place(world, prefab, "Lamp", {0xA0000});
	const Entity copy = Place(world, prefab, "Red lamp", {0xB0000});
	world.TryGet<Transform>(copy)->Position = {1, 2, 3};
	const Entity bulb = Named(world, "Bulb", copy);
	world.TryGet<Everything>(bulb)->Text = "red";
	world.Create("Moth", bulb, World::AtEnd, {0xC0000});
	CHECK_EQ(Refresh(world), 0);

	lamp.Content.TryGet<Everything>(lamp.Bulb)->Text = "cold";
	lamp.Content.TryGet<Everything>(lamp.Bulb)->Number = 9;
	lamp.Content.TryGet<Transform>(lamp.Root)->Position = {7, 7, 7}; // Where the original is, is nobody's matter.
	lamp.Content.TryGet<Transform>(lamp.Root)->Scale = vec3(3);
	lamp.Content.SetName(lamp.Bulb, "Tube");
	lamp.Content.Add<Marker>(lamp.Shade);
	lamp.Content.Remove<Health>(lamp.Shade);
	lamp.Content.Create("Cable", lamp.Root, 0);
	lamp.Content.SetParent(lamp.Screw, lamp.Bulb);
	REQUIRE_EQ(Save("Lamp", lamp.Content), prefab);
	const uint64_t before = world.Revision();
	CHECK_EQ(Refresh(world), 0);
	CHECK_EQ(Tree(world), "Lamp(Cable Tube(Screw) Shade) Red lamp(Cable Tube(Screw Moth) Shade)");
	CHECK_EQ(Named(world, "Tube", copy), bulb); // It is still the same entity.
	CHECK_EQ(world.TryGet<Everything>(bulb)->Text, "red");
	CHECK_EQ(world.TryGet<Everything>(bulb)->Number, 9);
	CHECK_EQ(world.TryGet<Everything>(Named(world, "Tube", plain))->Text, "cold");
	CHECK_EQ(world.TryGet<Transform>(copy)->Position, vec3(1, 2, 3));
	CHECK_EQ(world.TryGet<Transform>(plain)->Position, vec3(0));
	CHECK_EQ(world.TryGet<Transform>(copy)->Scale, vec3(3));
	CHECK(world.Has<Marker>(Named(world, "Shade", copy)));
	CHECK_FALSE(world.Has<Health>(Named(world, "Shade", copy)));
	CHECK_GT(world.Revision(), before);

	const uint64_t after = world.Revision();
	CHECK_EQ(Refresh(world), 0); // Nothing is new, so nothing is touched.
	CHECK_EQ(world.Revision(), after);
	CHECK_EQ(Describe(*Reload(world)), Describe(world));
}

TEST_CASE_FIXTURE(Stage, "What a prefab has no longer is remembered until it has it again")
{
	Lamp lamp(Registry);
	const AssetId prefab = Save("Lamp", lamp.Content);
	World world(Registry);
	const Entity copy = Place(world, prefab, "Lamp", {0xA0000});
	const Entity bulb = Named(world, "Bulb", copy);
	world.TryGet<Everything>(bulb)->Text = "red";
	world.TryGet<Health>(Named(world, "Shade", copy))->Points = 5;
	world.Create("Moth", bulb, World::AtEnd, {0xC0000});
	world.Destroy(Named(world, "Screw", copy));
	const std::string before = Describe(world), text = WriteJson(SaveScene(world));

	const std::unique_ptr<World> old = lamp.Content.Copy();
	lamp.Content.Destroy(lamp.Bulb);
	lamp.Content.Destroy(lamp.Screw);
	lamp.Content.Remove<Health>(lamp.Shade);
	Save("Lamp", lamp.Content);
	Refresh(world);
	CHECK_EQ(Tree(world), "Lamp(Shade Moth)"); // What the scene has put there is not lost.
	CHECK_FALSE(world.Has<Health>(Named(world, "Shade")));
	CHECK_EQ(WriteJson(SaveScene(world)), text);
	const std::unique_ptr<World> loaded = Reload(world);
	CHECK_EQ(WriteJson(SaveScene(*loaded)), text);

	Save("Lamp", *old);
	Refresh(world);
	Refresh(*loaded);
	CHECK_EQ(Describe(world), before);
	CHECK_EQ(Describe(*loaded), before);
}

TEST_CASE_FIXTURE(Stage, "What is a copy's own stays so when the prefab says the same for a while")
{
	Lamp lamp(Registry);
	const std::unique_ptr<World> old = lamp.Content.Copy();
	const AssetId prefab = Save("Lamp", lamp.Content);
	World world(Registry);
	const Entity copy = Place(world, prefab, "Lamp", {0xA0000});
	const Entity bulb = Named(world, "Bulb"), shade = Named(world, "Shade"), screw = Named(world, "Screw");
	world.TryGet<Everything>(bulb)->Text = "red";
	world.SetName(shade, "Hat");
	world.Remove<Health>(shade);
	world.Add<Health>(screw, {3, 4});
	const std::string before = Describe(world), text = WriteJson(SaveScene(world));

	lamp.Content.TryGet<Everything>(lamp.Bulb)->Text = "red";
	lamp.Content.SetName(lamp.Shade, "Hat");
	lamp.Content.Remove<Health>(lamp.Shade);
	lamp.Content.Add<Health>(lamp.Screw, {5, 6});
	Save("Lamp", lamp.Content);
	Refresh(world);
	CHECK_EQ(Describe(world), before);
	CHECK_EQ(WriteJson(SaveScene(world)), text);
	const std::unique_ptr<World> loaded = Reload(world);
	Save("Lamp", *old);
	for (World* each : {&world, loaded.get()})
	{
		Refresh(*each);
		CHECK_EQ(Describe(*each), before);
		CHECK_EQ(WriteJson(SaveScene(*each)), text);
	}

	Save("Lamp", lamp.Content);
	Refresh(world);
	world.TryGet<Everything>(bulb)->Text = "blue";
	world.Remove<Health>(screw);
	const CopyChanges changes = ReadChanges(world, copy, *world.LinkOf(copy));
	CHECK_EQ(
		WriteJson(changes.Parts.at({0x200}).Changed.at("Everything").Fields, JsonStyle::Compact), R"({"Text":"blue"})");
	CHECK(changes.Parts.at({0x400}).Added.empty());
	CHECK(changes.Parts.at({0x400}).Removed.contains("Health"));
}

TEST_CASE_FIXTURE(Stage, "A prefab can have copies of others, and be a copy of another itself")
{
	Lamp lamp(Registry);
	const AssetId lampPrefab = Save("Lamp", lamp.Content);
	World table(Registry);
	const Entity top = table.Create("Table", Entity::None, World::AtEnd, {0x1000000});
	const Entity onTable = Place(table, lampPrefab, "Table lamp", {0x2000000}, top);
	table.TryGet<Everything>(Named(table, "Bulb", onTable))->Text = "dim";
	Place(table, lampPrefab, "Other lamp", {0x3000000}, top);
	const AssetId tablePrefab = Save("Table", table);
	World wall(Registry);
	const Entity wallLamp = Place(wall, lampPrefab, "Wall lamp", {0x4000000});
	wall.TryGet<Everything>(Named(wall, "Bulb", wallLamp))->Text = "bright";
	const AssetId wallPrefab = Save("Wall lamp", wall);

	World world(Registry);
	const Entity room = Place(world, tablePrefab, "Table", {0xA00000000});
	const Entity lit = Place(world, wallPrefab, "Lit wall", {0xB00000000});
	CHECK_EQ(
		Tree(world), "Table(Table lamp(Bulb Shade(Screw)) Other lamp(Bulb Shade(Screw))) Lit wall(Bulb Shade(Screw))");
	CHECK_EQ(world.Links().size(), 2); // Only the outermost.
	const Entity dim = Named(world, "Bulb", Named(world, "Table lamp"));
	const Entity bright = Named(world, "Bulb", lit);
	CHECK_EQ(world.TryGet<Everything>(dim)->Text, "dim");
	CHECK_EQ(world.TryGet<Everything>(dim)->Target, world.IdOf(Named(world, "Shade", Named(world, "Table lamp"))));
	CHECK_EQ(world.TryGet<Everything>(bright)->Text, "bright");
	world.TryGet<Everything>(dim)->Number = 1;
	world.TryGet<Everything>(bright)->Number = 2;
	CHECK_EQ(Describe(*Reload(world)), Describe(world));

	lamp.Content.TryGet<Everything>(lamp.Bulb)->Text = "new";
	lamp.Content.TryGet<Everything>(lamp.Bulb)->Number = 8;
	lamp.Content.TryGet<Everything>(lamp.Bulb)->Real = 5;
	Save("Lamp", lamp.Content);
	Refresh(world);
	for (const Entity bulb : {dim, bright})
		CHECK_EQ(world.TryGet<Everything>(bulb)->Real, 5);
	CHECK_EQ(world.TryGet<Everything>(dim)->Text, "dim");
	CHECK_EQ(world.TryGet<Everything>(dim)->Number, 1);
	CHECK_EQ(world.TryGet<Everything>(bright)->Number, 2);
	CHECK_EQ(world.TryGet<Everything>(Named(world, "Bulb", Named(world, "Other lamp", room)))->Text, "new");
	CHECK(Uses(world, lampPrefab));
	CHECK(Uses(*Get(wallPrefab)->Entities, lampPrefab));
	CHECK_FALSE(Uses(*Get(lampPrefab)->Entities, tablePrefab));
}

TEST_CASE_FIXTURE(Stage, "A prefab that contains itself is refused where it does")
{
	World outer(Registry), inner(Registry);
	outer.Create("Outer", Entity::None, World::AtEnd, {0x1});
	inner.Create("Inner", Entity::None, World::AtEnd, {0x2});
	const AssetId outerPrefab = Save("Outer", outer), innerPrefab = Save("Inner", inner);
	Place(outer, innerPrefab, "In outer", {0x10}, Named(outer, "Outer"));
	Save("Outer", outer);
	Place(inner, outerPrefab, "In inner", {0x20}, Named(inner, "Inner"));
	Save("Inner", inner); // As two people could, each on a computer of their own.

	World world(Registry);
	const Entity root = world.Create("Copy", Entity::None, World::AtEnd, {0x30});
	const std::shared_ptr<const PrefabContent> content = Get(outerPrefab);
	REQUIRE(MakeCopy(world, root, {outerPrefab, {0x30}, nullptr, {}}, content).IsOk());
	CHECK_EQ(Tree(world), "Copy(In outer(In inner))");
	REQUIRE_FALSE(content->Problems.empty());
	CHECK_EQ(content->Problems[0].Describe(),
		"Prefabs/Inner.prefab: In inner: the prefab Outer contains itself: Outer in Inner in Outer");
	for (int i = 0; i < 3; i++) // Nor does it go round in circles when anything changes.
	{
		Save("Other", outer);
		Refresh(world);
		CHECK(Prefabs.Get(innerPrefab).IsOk());
		CHECK(Prefabs.Get(outerPrefab).IsOk());
	}
}

TEST_CASE_FIXTURE(Stage, "A scene whose prefab cannot be read is saved as it was")
{
	const Lamp lamp(Registry);
	const AssetId prefab = Save("Lamp", lamp.Content);
	World world(Registry);
	const Entity copy = Place(world, prefab, "Lamp", {0xA0000});
	world.TryGet<Transform>(copy)->Position = {1, 2, 3};
	world.TryGet<Everything>(Named(world, "Bulb"))->Text = "red";
	world.Create("Moth", Named(world, "Bulb"), World::AtEnd, {0xC0000});
	world.Destroy(Named(world, "Screw"));
	const std::string before = Describe(world), text = WriteJson(SaveScene(world));

	const std::filesystem::path file = Folder / "Prefabs/Lamp.prefab", away = Folder / "Lamp.away";
	const std::filesystem::path label = AssetDatabase::LabelOf(file), labelAway = Folder / "Label.away";
	std::filesystem::rename(file, away);
	std::filesystem::rename(label, labelAway);
	Assets.Refresh();
	const std::unique_ptr<World> loaded = Reload(world, 1);
	CHECK_EQ(Tree(*loaded), "Lamp(Moth)");
	CHECK_EQ(loaded->TryGet<Transform>(Named(*loaded, "Lamp"))->Position, vec3(1, 2, 3));
	CHECK_EQ(WriteJson(SaveScene(*loaded)), text);
	Refresh(world);
	CHECK_EQ(Describe(world), before); // Who has the scene open keeps what is in it.
	loaded->TryGet<Transform>(Named(*loaded, "Lamp"))->Position = {4, 5, 6};
	loaded->Add<Marker>(Named(*loaded, "Lamp"));

	std::filesystem::rename(away, file);
	std::filesystem::rename(labelAway, label);
	Assets.Refresh();
	Refresh(*loaded);
	CHECK_EQ(Tree(*loaded), "Lamp(Bulb(Moth) Shade)");
	CHECK_EQ(loaded->TryGet<Everything>(Named(*loaded, "Bulb"))->Text, "red");
	CHECK_EQ(loaded->TryGet<Transform>(Named(*loaded, "Lamp"))->Position, vec3(4, 5, 6));
	CHECK(loaded->Has<Marker>(Named(*loaded, "Lamp")));

	const Result<LoadedScene> alone = LoadScene(Registry, *ReadJson(text), "A.scene");
	REQUIRE(alone.IsOk());
	CHECK_EQ(alone->Problems[0].Message, "Lamp: prefabs are not read here");
	CHECK_EQ(WriteJson(SaveScene(*alone->Content)), text);
}

TEST_CASE_FIXTURE(Stage, "A copy leaves a place holder when nobody can say any more what its prefab has")
{
	const Lamp lamp(Registry);
	const AssetId prefab = Save("Lamp", lamp.Content);
	World world(Registry);
	const Entity copy = Place(world, prefab, "Lamp", {0xA0000});
	world.TryGet<Transform>(copy)->Position = {1, 2, 3};
	world.Add<Marker>(copy);
	world.TryGet<Everything>(Named(world, "Bulb"))->Text = "red";
	world.Create("Moth", Named(world, "Bulb"), World::AtEnd, {0xC0000});
	world.Destroy(Named(world, "Screw"));
	const std::string before = Describe(world), text = WriteJson(SaveScene(world));

	REQUIRE(MakeCopy(world, copy, DescribeCopy(world, copy), nullptr));
	CHECK_EQ(Tree(world), "Lamp(Moth)");
	CHECK_EQ(world.ComponentsOf(copy), std::vector<std::string>{"Transform"});
	CHECK_EQ(WriteJson(SaveScene(world)), text);
	CHECK_EQ(Refresh(world), 0);
	CHECK_EQ(Describe(world), before);
}

TEST_CASE_FIXTURE(Stage, "Components nobody knows are kept in prefabs and their copies")
{
	Lamp lamp(Registry);
	const ComponentData far{2, Json::MakeObject({{"Range", 5}, {"Target", "0000000000000300"}})};
	REQUIRE_FALSE(lamp.Content.Write(lamp.Bulb, "example.far/Beam", far).IsOk());
	REQUIRE_FALSE(lamp.Content.Write(lamp.Shade, "example.far/Beam", far).IsOk());
	const AssetId prefab = Save("Lamp", lamp.Content);
	World world(Registry);
	const Entity root = world.Create("Lamp", Entity::None, World::AtEnd, {0xA0000});
	PrefabLink link{prefab, {0xA0000}, nullptr, {}};
	link.Kept.Parts[{0x200}].Changed["example.far/Beam"] = {2, Json::MakeObject({{"Range", 7}})};
	const auto made = MakeCopy(world, root, link, Get(prefab));
	REQUIRE(made.IsOk());
	const Entity bulb = Named(world, "Bulb"), shade = Named(world, "Shade");
	CHECK(world.Read(bulb, "example.far/Beam") == far);
	REQUIRE(world.Remove(shade, "example.far/Beam"));
	REQUIRE_FALSE(world.Write(Named(world, "Screw"), "example.far/Beam", {1, Json::MakeObject()}).IsOk());
	const std::string text = WriteJson(SaveScene(world));
	CHECK_NE(text.find("\"Range\": 7"), std::string::npos);
	CHECK_NE(text.find("\"removed\": [\"example.far/Beam\"]"), std::string::npos);
	const std::unique_ptr<World> loaded = std::move(LoadScene(Registry, *ReadJson(text), "A.scene", &Prefabs)->Content);
	CHECK_EQ(Describe(*loaded), Describe(world));
	CHECK_EQ(WriteJson(SaveScene(*loaded)), text);
}

TEST_CASE_FIXTURE(Stage, "What is different in an older version of a component is brought to the present one")
{
	const Lamp lamp(Registry);
	const AssetId prefab = Save("Lamp", lamp.Content);
	const auto load = [&](std::string_view fields, int version)
	{
		const std::string text =
			std::format(R"({{"format": 1, "kind": "Scene", "versions": {{"Health": {}}}, "entities": [
			{{"id": "00000000000a0000", "name": "Lamp", "prefab": "{}",
			"parts": {{"0000000000000300": {{"changed": {{"Health": {}}}}}}}}}]}})",
				version, prefab.ToText(), fields);
		Result<LoadedScene> scene = LoadScene(Registry, *ReadJson(text), "A.scene", &Prefabs);
		REQUIRE_MESSAGE(scene.IsOk(), scene.GetError().Describe());
		return scene.Take();
	};
	const LoadedScene old = load(R"({"Amount": 40})", 1);
	CHECK(old.Problems.empty());
	CHECK_EQ(old.Content->TryGet<Health>(Named(*old.Content, "Shade"))->Points, 40);
	const LoadedScene wrong = load(R"({"Points": 30, "Colour": 3})", 3);
	REQUIRE_EQ(wrong.Problems.size(), 1);
	CHECK_EQ(wrong.Problems[0].Message, "Lamp: Shade: Health has no field 'Colour'. It has Points and Most");
	CHECK_EQ(wrong.Content->TryGet<Health>(Named(*wrong.Content, "Shade"))->Points, 30); // The rest counts.
	CHECK_NE(WriteJson(SaveScene(*wrong.Content)).find("\"Colour\": 3"), std::string::npos);
	const LoadedScene newer = load(R"({"Points": 30})", 9);
	REQUIRE_EQ(newer.Problems.size(), 1);
	CHECK_EQ(newer.Content->TryGet<Health>(Named(*newer.Content, "Shade"))->Points, 100);
	CHECK_NE(WriteJson(SaveScene(*newer.Content)).find("\"Points\": 30"), std::string::npos);
}

struct Vigour // As Health was called before.
{
	float Points = 100, Most = 100;
};

void Describe(StructBuilder<Vigour>& type)
{
	type.Name("Vigour").FormerName("Stamina").Field("Points", &Vigour::Points).Field("Most", &Vigour::Most);
}

TEST_CASE_FIXTURE(Stage, "What is different about a copy is found under the name that a component had before")
{
	REQUIRE(Registry.Add<Vigour>().IsOk());
	Lamp lamp(Registry);
	lamp.Content.Add<Vigour>(lamp.Bulb);
	lamp.Content.Add<Vigour>(lamp.Shade);
	const AssetId prefab = Save("Lamp", lamp.Content);
	const std::string text = std::format(R"({{"format": 1, "kind": "Scene", "versions": {{"Stamina": 1}}, "entities": [
		{{"id": "00000000000a0000", "name": "Lamp", "prefab": "{}", "parts": {{
			"0000000000000200": {{"removed": ["Stamina"]}},
			"0000000000000300": {{"changed": {{"Stamina": {{"Points": 40}}}}}}}}}}]}})",
		prefab.ToText());
	Result<LoadedScene> scene = LoadScene(Registry, *ReadJson(text), "A.scene", &Prefabs);
	REQUIRE_MESSAGE(scene.IsOk(), scene.GetError().Describe());
	CHECK(scene->Problems.empty());
	const World& world = *scene->Content;
	CHECK_FALSE(world.Has<Vigour>(Named(world, "Bulb")));
	CHECK_EQ(world.TryGet<Vigour>(Named(world, "Shade"))->Points, 40);
	const std::string saved = WriteJson(SaveScene(world));
	CHECK_EQ(saved.find("Stamina"), std::string::npos);
	CHECK_EQ(Describe(*Reload(world)), Describe(world));
}

TEST_CASE_FIXTURE(Stage, "A damaged scene with copies says where it is wrong")
{
	const Lamp lamp(Registry);
	const std::string prefab = Save("Lamp", lamp.Content).ToText();
	const auto failure = [&](std::string entities)
	{
		for (size_t at; (at = entities.find("$P")) != std::string::npos;)
			entities.replace(at, 2, "\"" + prefab + "\"");
		const Result<LoadedScene> scene = LoadScene(Registry,
			*ReadJson(R"({"format": 1, "kind": "Scene", "versions": {}, "entities": [)" + entities + "]}"), "A.scene",
			&Prefabs);
		return scene ? "no error" : scene.GetError().Message;
	};
	const std::string copy = R"({"id": "00000000000a0000", "name": "Lamp", "prefab": $P)";
	CHECK_EQ(failure(copy + "}"), "no error");
	CHECK_EQ(failure(R"({"id": "00000000000a0000", "name": "Lamp", "prefab": 5})"),
		"\"prefab\" is the id of an asset, 16 hexadecimal digits, not the number 5");
	CHECK_EQ(failure(copy + R"(, "components": {}})"), "\"components\" does not belong here");
	CHECK_EQ(failure(copy + R"(, "key": "x"})"), "\"key\" has to be 16 hexadecimal digits, not the text \"x\"");
	CHECK_EQ(
		failure(copy + R"(, "changed": {"Health": {}}})"), "\"versions\" does not say which version of Health this is");
	CHECK_EQ(failure(copy + R"(, "changed": {"Health@3": 5}})"), "Health has to be an object, not the number 5");
	CHECK_EQ(failure(copy + R"(, "parts": {"x": {}}})"), "'x' is no id of an entity: that has 16 hexadecimal digits");
	CHECK_EQ(failure(copy + R"(, "without": [3]})"), "an entity's id is 16 hexadecimal digits, not the number 3");
	CHECK_EQ(failure(R"({"id": "00000000000a0001", "name": "A", "components": {}, "below": "00000000000a0000"})"),
		"\"below\" needs a \"parent\", the copy of a prefab to which the part belongs");
	CHECK_EQ(
		failure(R"({"id": "00000000000a0001", "name": "A", "components": {}}, {"id": "00000000000a0002", "name": "B",
			"components": {}, "parent": "00000000000a0001", "below": "00000000000a0000"})"),
		"\"below\" names a part of a copy of a prefab, and 00000000000a0001 is no such copy");
	CHECK_EQ(failure(R"({"id": "00000000000a0200", "name": "A", "components": {}}, )" + copy + "}"),
		"\"Bulb\" of the prefab Lamp has the id 00000000000a0200 in this copy, which \"A\" has already");
}

TEST_CASE_FIXTURE(Stage, "A damaged prefab says what is wrong with it")
{
	const auto failure = [&](std::string_view text)
	{
		REQUIRE(WriteTextFile(Folder / "Bad.prefab", text).IsOk());
		Assets.Refresh();
		const auto content = Prefabs.Get(Assets.FindFile("Bad.prefab")->Id);
		return content ? "no error" : content.GetError().Message;
	};
	CHECK_EQ(failure(R"({"format": 1, "kind": "Scene"})"), "this is no prefab: \"kind\" has to be \"Prefab\"");
	CHECK_EQ(
		failure(R"({"format": 9, "kind": "Prefab"})"), "\"format\" has to be 1: this program reads no other prefabs");
	CHECK_EQ(failure(R"({"format": 1, "kind": "Prefab"})"),
		"a prefab has \"versions\", an object, and \"entities\", a list");
	CHECK_EQ(failure(R"({"format": 1, "kind": "Prefab", "versions": {}, "entities": []})"),
		"a prefab has one entity above all others, and here is none");
	CHECK_EQ(failure(R"({"format": 1, "kind": "Prefab", "versions": {}, "entities": [
		{"id": "00000000000a0001", "name": "A", "components": {}}, {"id": "00000000000a0002", "name": "B", "components": {}}]})"),
		"a prefab has one entity above all others, and here are several");
}

// Whatever is done to a copy and to its prefab: a scene can be saved and read again, and once the prefab is as it was,
// so is the copy.
TEST_CASE_FIXTURE(Stage, "Copies survive anything that is done to them and their prefabs")
{
	std::mt19937 random(7);
	const auto change = [&](World& world, int times, bool isCopy)
	{
		for (int i = 0; i < times; i++)
		{
			const std::vector<Entity> all = world.InOrder();
			const Entity entity = all[random() % all.size()];
			const bool isPart = isCopy && FindCopy(world, entity) != Entity::None;
			const bool isTop = world.ParentOf(entity) == Entity::None;
			const int value = static_cast<int>(random() >> 8);
			switch (random() % 9)
			{
			case 0:
			{
				Everything& what =
					world.Has<Everything>(entity) ? *world.TryGet<Everything>(entity) : world.Add<Everything>(entity);
				what.Real = static_cast<float>(value);
				what.Target = world.IdOf(all[random() % all.size()]);
				break;
			}
			case 1:
				if (world.Has<Everything>(entity))
					world.TryGet<Everything>(entity)->Words.push_back(std::to_string(value));
				break;
			case 2:
				if (world.Has<Everything>(entity) && !world.TryGet<Everything>(entity)->Words.empty())
					world.TryGet<Everything>(entity)->Words[0] = std::to_string(value);
				break;
			case 3:
				if (world.Has<Health>(entity))
					world.Remove<Health>(entity);
				else
					world.Add<Health>(entity, {value, value});
				break;
			case 4:
				if (!isTop)
					world.SetName(entity, "Name " + std::to_string(value));
				break;
			case 5:
				if (!isTop && world.Count() > 5)
					world.Destroy(entity);
				break;
			case 6:
			case 7:
				world.Create("New " + std::to_string(value), entity,
					isPart ? CountPartsBelow(world, entity) + random() % 2 : random() % 3);
				break;
			case 8:
				if (const Entity to = all[random() % all.size()]; !isPart && !isTop && !world.IsInside(to, entity))
					world.SetParent(entity, to, isCopy ? World::AtEnd : random() % 3);
				break;
			}
		}
	};
	for (int round = 0; round < 60; round++)
	{
		World original(Registry);
		original.Create("Root");
		change(original, 40, false);
		const AssetId prefab = Save("Random", original);
		World world(Registry);
		Place(world, prefab, "Copy", EntityId::Make());
		change(world, static_cast<int>(random() % 30), true);
		const std::string before = Describe(world), text = WriteJson(SaveScene(world));
		REQUIRE_EQ(Describe(*Reload(world)), before);

		const std::unique_ptr<World> old = original.Copy();
		change(original, 30, false);
		Save("Random", original);
		Refresh(world);
		REQUIRE_EQ(Describe(*Reload(world)), Describe(world));
		Save("Random", *old);
		Refresh(world);
		REQUIRE_EQ(WriteJson(SaveScene(world)), text);
		REQUIRE_EQ(Describe(world), before);
	}
}

TEST_SUITE_END();
