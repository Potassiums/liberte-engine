#include "Engine/World/Scene.h"
#include "Engine/World/Transform.h"
#include "TemporaryFolder.h"
#include "Unit/SampleComponents.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <random>

using namespace Engine;
using namespace Engine::Samples;

namespace
{

struct Fixture
{
	Fixture()
	{
		REQUIRE(Registry.Add<Transform>().IsOk());
		Register(Registry);
	}
	Result<LoadedScene> Load(std::string_view text) const { return LoadScene(Registry, *ReadJson(text), "A.scene"); }
	std::string FailureOf(std::string_view text) const
	{
		const Result<LoadedScene> scene = Load(text);
		return scene ? "no error" : scene.GetError().Describe();
	}

	ComponentRegistry Registry;
};

std::vector<std::string> NamesInOrder(const World& world, Entity from = Entity::None)
{
	std::vector<std::string> names;
	for (const Entity entity : world.InOrder(from))
		names.push_back(world.NameOf(entity));
	return names;
}

using Names = std::vector<std::string>;

struct Lantern
{
	float Light = 1;
};
void Describe(StructBuilder<Lantern>& type)
{
	type.Name("Lantern").FormerName("Lamp").Field("Light", &Lantern::Light);
}

// Who is given a world only to look at must not be able to change it: the editor's rule that there is no way around the
// command layer rests on this.
template <class W>
using Found = decltype(std::declval<W&>().template TryGet<Health>(Entity()));
static_assert(std::is_same_v<Found<World>, Health*>);
static_assert(std::is_same_v<Found<const World>, const Health*>);

} // namespace

TEST_SUITE_BEGIN("World");

TEST_CASE_FIXTURE(Fixture, "The registry refuses what is there already and suggests what was meant")
{
	CHECK_EQ(Registry.Add<Health>().GetError().Message, "there already is a component 'Health'");
	CHECK_EQ(Registry.Add<Health>("some.plugin").GetError().Message,
		"'some.plugin/Health' and 'Health' are the same C++ type");
	CHECK_EQ(Registry.DescribeUnknown("Helath"),
		"unknown component 'Helath'. Did you mean 'Health'? There are Everything, Health, Marker and Transform");
	CHECK_EQ(Registry.Find<Health>(), Registry.Find("Health"));
}

TEST_CASE_FIXTURE(Fixture, "Entities form a tree that keeps its order")
{
	World world(Registry);
	const Entity a = world.Create("a");
	const Entity c = world.Create("c");
	const Entity b = world.Create("b", Entity::None, 1);
	const Entity a1 = world.Create("a1", a);
	const Entity a2 = world.Create("a2", a);
	world.Create("a1x", a1);
	CHECK_EQ(NamesInOrder(world), Names{"a", "a1", "a1x", "a2", "b", "c"});
	CHECK_EQ(world.IndexOf(b), 1);

	world.SetParent(a1, c);
	world.SetParent(b, a, 0);
	CHECK_EQ(NamesInOrder(world), Names{"a", "b", "a2", "c", "a1", "a1x"});
	CHECK(world.IsInside(a1, c));
	CHECK_FALSE(world.IsInside(a2, c));
	world.SetParent(a2, a, 0); // Within its siblings.
	CHECK_EQ(NamesInOrder(world, a), Names{"a", "a2", "b"});

	const EntityId id = world.IdOf(a2);
	CHECK_EQ(world.Find(id), a2);
	world.Destroy(a);
	CHECK_FALSE(world.IsAlive(a));
	CHECK_FALSE(world.IsAlive(a2));
	CHECK_EQ(world.Find(id), Entity::None);
	CHECK_EQ(NamesInOrder(world), Names{"c", "a1", "a1x"});
	CHECK_EQ(world.Count(), 3);
	// A handle that is out of date does not name whoever got its slot.
	for (int i = 0; i < 5; i++)
		world.Create("new");
	CHECK_FALSE(world.IsAlive(a));
}

TEST_CASE_FIXTURE(Fixture, "The handle of a destroyed entity never names another one")
{
	World world(Registry);
	const Entity gone = world.Create("Gone");
	world.Destroy(gone);
	for (int i = 0; i < 20'000; i++)
	{
		const Entity other = world.Create("Other");
		REQUIRE(other != gone);
		REQUIRE_FALSE(world.IsAlive(gone));
		world.Destroy(other);
	}
}

TEST_CASE_FIXTURE(Fixture, "The outline is what the tree is at the moment")
{
	World world(Registry);
	const auto check = [&]
	{
		std::vector<Entity> order;
		for (const auto& [entity, depth] : world.Outline())
		{
			order.push_back(entity);
			uint32_t above = 0;
			for (Entity at = world.ParentOf(entity); at != Entity::None; at = world.ParentOf(at))
				above++;
			CHECK_EQ(depth, above);
		}
		CHECK(order == world.InOrder());
	};
	check();
	std::vector<Entity> all{Entity::None};
	std::minstd_rand random(3);
	const auto any = [&] { return all[random() % all.size()]; };
	for (int i = 0; i < 300; i++)
	{
		if (random() % 3 != 0)
			all.push_back(world.Create("Thing", any(), random() % 2 == 0 ? 0 : World::AtEnd));
		else if (const Entity moved = any(); moved != Entity::None && random() % 2 == 0)
		{
			if (const Entity to = any(); to == Entity::None || !world.IsInside(to, moved))
				world.SetParent(moved, to);
		}
		else if (moved != Entity::None)
		{
			for (const Entity gone : world.InOrder(moved))
				std::erase(all, gone);
			world.Destroy(moved);
		}
		check();
	}
	CHECK_EQ(world.Copy()->Outline().size(), world.Outline().size());

	const World::Lookup<Transform> before(world);
	const Entity last = all.back();
	CHECK_EQ(before.TryGet(last), nullptr);
	world.Add<Transform>(last);
	CHECK_EQ(World::Lookup<Transform>(world).TryGet(last), world.TryGet<Transform>(last));
	CHECK_EQ(World::Lookup<Transform>(world).TryGet(all[1]), nullptr);
}

TEST_CASE_FIXTURE(Fixture, "A world tells which entities changed")
{
	World world(Registry);
	const Entity a = world.Create("a"), b = world.Create("b", a), c = world.Create("c");
	uint64_t seen = world.Revision();
	const auto changes = [&]
	{
		const std::optional<std::span<const Entity>> changed = world.ChangedSince(seen);
		seen = world.Revision();
		return changed ? std::vector(changed->begin(), changed->end()) : std::vector{Entity::None};
	};
	CHECK(changes().empty());
	world.Add(b, Health{5});
	world.SetParent(c, a);
	CHECK_EQ(changes(), std::vector{b, c});
	world.TryGet<Health>(b)->Points = 3;
	world.SetName(b, "B");
	CHECK(changes().empty());
	world.Remove<Health>(b);
	world.Destroy(a);
	CHECK_EQ(changes(), std::vector{b, c, b, a}); // Those below it are gone as well.

	// It does not remember for ever.
	const uint64_t before = world.Revision();
	for (int i = 0; i < 10000; i++)
		world.Create("x");
	CHECK_FALSE(world.ChangedSince(before));
	CHECK_FALSE(world.ChangedSince(world.Revision() + 1)); // Of another world.
	CHECK_EQ(world.ChangedSince(world.Revision() - 1000)->size(), 1000);
	world.KeepAll(*Registry.Find<Health>(), "gone");
	CHECK_EQ(changes(), std::vector{Entity::None});
}

TEST_CASE_FIXTURE(Fixture, "Components are stored, found, visited and removed")
{
	World world(Registry);
	std::vector<Entity> entities;
	for (int i = 0; i < 1000; i++)
	{
		entities.push_back(world.Create(std::to_string(i)));
		world.Add<Health>(entities.back(), {i, 1000});
		if (i % 3 == 0)
			world.Add<Everything>(entities.back()).Text = std::to_string(i);
	}
	const World& onlyToLookAt = world;
	int seen = 0;
	onlyToLookAt.Each<Health>(
		[&](Entity, auto& health)
		{
			static_assert(std::is_const_v<std::remove_reference_t<decltype(health)>>);
			seen++;
		});
	CHECK_EQ(seen, 1000);
	const Health* const first = world.TryGet<Health>(entities[0]);
	CHECK_EQ(first->Points, 0);
	CHECK_FALSE(world.Has<Marker>(entities[0]));

	int visited = 0;
	world.Each<Everything, Health>(
		[&](Entity entity, const Everything& everything, Health& health)
		{
			visited++;
			CHECK_EQ(everything.Text, world.NameOf(entity));
			if (health.Points % 2 == 0)
				world.Remove<Everything>(entity); // Allowed: it is the one being visited.
		});
	CHECK_EQ(visited, 334);
	visited = 0;
	world.Each<Health, Everything>(
		[&](Entity, const Health& health, const Everything& everything)
		{
			visited++;
			CHECK_EQ(health.Points % 2, 1);
			CHECK_EQ(everything.Text, std::to_string(health.Points));
		});
	CHECK_EQ(visited, 167);
	world.Each<Marker, Health>([](Entity, Marker&, Health&) { FAIL("nothing has a Marker"); });

	for (int i = 0; i < 1000; i += 2)
		world.Destroy(entities[i]);
	for (int i = 1; i < 1000; i += 2)
		CHECK_EQ(world.TryGet<Health>(entities[i])->Points, i);
}

TEST_CASE_FIXTURE(Fixture, "A component is read and written by name")
{
	World world(Registry);
	const Entity entity = world.Create("a");
	CHECK_FALSE(world.Read(entity, "Health").has_value());
	REQUIRE(world.Write(entity, "Health", {3, *ReadJson(R"({"Points": 5})")}).IsOk());
	CHECK_EQ(world.TryGet<Health>(entity)->Points, 5);
	CHECK_EQ(world.Read(entity, "Health")->Fields, *ReadJson(R"({"Points": 5, "Most": 100})"));
	CHECK_EQ(world.ComponentsOf(entity), Names{"Health"});
	CHECK(world.Remove(entity, "Health"));
	CHECK_FALSE(world.Remove(entity, "Health"));
	CHECK_FALSE(world.Has<Health>(entity));
}

TEST_CASE_FIXTURE(Fixture, "Older components are brought up to date, newer ones kept")
{
	World world(Registry);
	const Entity entity = world.Create("a");
	REQUIRE(world.Write(entity, "Health", {1, *ReadJson(R"({"Amount": 250})")}).IsOk());
	CHECK_EQ(world.TryGet<Health>(entity)->Points, 250);
	CHECK_EQ(world.TryGet<Health>(entity)->Most, 250);

	const ComponentData newer = {4, *ReadJson(R"({"Hearts": 3})")};
	const Result<void> result = world.Write(entity, "Health", newer);
	CHECK_EQ(result.GetError().Message, "Health was written by a newer version (4; this program knows up to 3)");
	CHECK_FALSE(world.Has<Health>(entity));
	CHECK_EQ(world.Read(entity, "Health"), newer);
	CHECK_EQ(world.KeptOf(entity).size(), 1);
}

TEST_CASE_FIXTURE(Fixture, "A component that got another name is found by its old one")
{
	World world(Registry);
	const Entity entity = world.Create("a");
	const Json fields = *ReadJson(R"({"Light": 5})");
	CHECK_FALSE(world.Write(entity, "Lamp", {1, fields}).IsOk()); // A plugin's, say, that is not there yet.
	REQUIRE_EQ(world.KeptOf(entity).size(), 1);
	REQUIRE(Registry.Add<Lantern>().IsOk());
	CHECK(world.ReadKept().empty());
	CHECK(world.KeptOf(entity).empty());
	REQUIRE(world.Has<Lantern>(entity));
	CHECK_EQ(world.TryGet<Lantern>(entity)->Light, 5);
	CHECK_EQ(Registry.NameNow("Lamp"), "Lantern");
	CHECK_EQ(Registry.NameNow("Lantern"), "Lantern");
	CHECK_EQ(Registry.NameNow("Torch"), "Torch");
	CHECK_EQ(world.Read(entity, "Lamp")->Fields, fields);
	CHECK_EQ(world.ComponentsOf(entity), Names{"Lantern"});
	CHECK(world.Remove(entity, "Lamp"));
	CHECK_FALSE(world.Has<Lantern>(entity));
}

TEST_CASE_FIXTURE(Fixture, "Components outlive their type")
{
	World world(Registry);
	const Entity entity = world.Create("a");
	world.Add<Health>(entity, {5, 10});
	const ComponentType* type = Registry.Find<Health>();
	world.KeepAll(*type, "the plugin is not loaded");
	Registry.Remove(*type);
	REQUIRE_EQ(world.KeptOf(entity).size(), 1);
	CHECK_EQ(world.KeptOf(entity)[0].Reason, "the plugin is not loaded");
	CHECK_EQ(world.Read(entity, "Health")->Fields, *ReadJson(R"({"Points": 5, "Most": 10})"));

	REQUIRE(Registry.Add<Health>().IsOk());
	CHECK(world.ReadKept().empty());
	CHECK(world.KeptOf(entity).empty());
	CHECK_EQ(world.TryGet<Health>(entity)->Most, 10);
}

TEST_CASE_FIXTURE(Fixture, "An entity's place in the world follows from its parents")
{
	World world(Registry);
	const Entity parent = world.Create("parent");
	const Entity between = world.Create("between", parent);
	const Entity child = world.Create("child", between);
	world.Add<Transform>(parent, {{10, 0, 0}, FromEulerDegrees({0, 90, 0}), vec3(2)});
	world.Add<Transform>(child, {{0, 0, -1}});
	const vec3 position(WorldMatrix(world, child)[3]);
	CHECK_EQ(position.x, doctest::Approx(8)); // One ahead, twice as large, turned to the left.
	CHECK_EQ(position.z, doctest::Approx(0));
	CHECK_EQ(WorldMatrix(world, between), WorldMatrix(world, parent));
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("Scene");

TEST_CASE_FIXTURE(Fixture, "A scene is written in a fixed, readable form")
{
	World world(Registry);
	const Entity crate = world.Create("Crate", Entity::None, World::AtEnd, {0xA1});
	world.Add<Transform>(crate, {{0, 1.5f, 0}});
	world.Add<Health>(world.Create("Lid", crate, World::AtEnd, {0xA2}));
	const std::string expected = R"({
	"format": 1,
	"kind": "Scene",
	"versions": {
		"Health": 3,
		"Transform": 1
	},
	"entities": [
		{
			"id": "00000000000000a1",
			"name": "Crate",
			"components": {
				"Transform": {
					"Position": [0, 1.5, 0],
					"Rotation": [0, 0, 0, 1],
					"Scale": [1, 1, 1]
				}
			}
		},
		{
			"id": "00000000000000a2",
			"name": "Lid",
			"parent": "00000000000000a1",
			"components": {
				"Health": {
					"Points": 100,
					"Most": 100
				}
			}
		}
	]
}
)";
	CHECK_EQ(WriteJson(SaveScene(world)), expected);
}

TEST_CASE_FIXTURE(Fixture, "A scene saves and reloads identically")
{
	std::mt19937 random(1);
	World world(Registry);
	std::vector<Entity> entities = {Entity::None};
	for (int i = 0; i < 500; i++)
	{
		const Entity entity =
			world.Create("Entity " + std::to_string(i), entities[random() % entities.size()], random() % 4);
		entities.push_back(entity);
		const auto real = [&] { return std::bit_cast<float>((random() & 0x80FFFFFF) | (100 + random() % 50) << 23); };
		if (random() % 2)
			world.Add<Transform>(entity,
				{{real(), real(), real()}, glm::normalize(quat(real(), real(), real(), 1)), {real(), real(), -0.0f}});
		if (random() % 3 == 0)
		{
			Everything& everything = world.Add<Everything>(entity);
			everything.Precise = real() * 1e-300;
			everything.Target = world.IdOf(entities[1]);
			everything.Keys = {{std::abs(real()), {real(), real()}}};
		}
		if (random() % 3 == 0)
			world.Add<Marker>(entity);
	}
	const Tests::TemporaryFolder folder;
	const std::filesystem::path path = folder / "Random.scene";
	REQUIRE(SaveSceneFile(path, world).IsOk());
	const Result<LoadedScene> loaded = LoadSceneFile(path, Registry);
	REQUIRE_MESSAGE(loaded.IsOk(), loaded.GetError().Describe());
	CHECK(loaded->Problems.empty());
	CHECK_EQ(NamesInOrder(*loaded->Content), NamesInOrder(world));
	CHECK(WriteJson(SaveScene(*loaded->Content)) == WriteJson(SaveScene(world)));
	// Not only as text: the numbers in memory as well.
	size_t compared = 0;
	loaded->Content->Each<Transform>(
		[&](Entity entity, const Transform& transform)
		{
			const Transform* original = world.TryGet<Transform>(world.Find(loaded->Content->IdOf(entity)));
			REQUIRE(original);
			compared += std::memcmp(original, &transform, sizeof(Transform)) == 0;
		});
	CHECK_GT(compared, 200);
	CHECK_EQ(
		compared, std::ranges::count_if(world.InOrder(), [&](Entity entity) { return world.Has<Transform>(entity); }));
}

TEST_CASE_FIXTURE(Fixture, "What is not understood is reported, kept, and saved again byte for byte")
{
	const std::string text = R"({
	"format": 1,
	"kind": "Scene",
	"versions": {
		"Health": 3,
		"Marker": 9,
		"some.plugin/Brush": 2
	},
	"entities": [
		{
			"id": "00000000000000a1",
			"name": "Crate",
			"components": {
				"Health": {
					"Pionts": 5
				},
				"Marker": {
					"Later": true
				},
				"some.plugin/Brush": {
					"Radius": 1.25,
					"Points": [1, -0, 1e+30],
					"Deep": [
						{
							"x": null
						}
					]
				}
			}
		},
		{
			"id": "00000000000000a2",
			"name": "Other",
			"components": {
				"Health@1": {
					"Amount": "many"
				}
			}
		}
	]
}
)";
	const Result<LoadedScene> scene = Load(text);
	REQUIRE_MESSAGE(scene.IsOk(), scene.GetError().Describe());
	REQUIRE_EQ(scene->Problems.size(), 4);
	CHECK_EQ(scene->Problems[0].Describe(),
		"A.scene:15:16: Crate: Health has no field 'Pionts'. Did you mean 'Points'? It has Points and Most");
	CHECK_EQ(scene->Problems[1].Describe(),
		"A.scene:17:15: Crate: Marker was written by a newer version (9; this program knows up to 1)");
	CHECK_EQ(scene->Problems[2].Describe(), "A.scene:20:26: Crate: unknown component 'some.plugin/Brush'. There are "
											"Everything, Health, Marker and Transform");
	CHECK_EQ(scene->Problems[3].Describe(),
		"A.scene:36:16: Other: Health.Points has to be a whole number of at least 0, not the text \"many\"");
	CHECK_EQ(WriteJson(SaveScene(*scene->Content)), text);
}

TEST_CASE_FIXTURE(Fixture, "A scene from before a component got its name is read, and saved with the new one")
{
	REQUIRE(Registry.Add<Lantern>().IsOk());
	const Result<LoadedScene> scene = Load(R"({
	"format": 1,
	"kind": "Scene",
	"versions": {"Lamp": 1},
	"entities": [
		{"id": "00000000000000a1", "name": "Hall", "components": {"Lamp": {"Light": 3}}},
		{"id": "00000000000000a2", "name": "Yard", "components": {"Lamp@1": {"Light": 4}}}
	]
})");
	REQUIRE_MESSAGE(scene.IsOk(), scene.GetError().Describe());
	CHECK(scene->Problems.empty());
	const std::string text = WriteJson(SaveScene(*scene->Content));
	CHECK_EQ(text.find("Lamp"), std::string::npos);
	CHECK_NE(text.find("\"Light\": 3"), std::string::npos);
	CHECK_NE(text.find("\"Light\": 4"), std::string::npos);
	const Result<LoadedScene> again = Load(text);
	REQUIRE(again.IsOk());
	CHECK_EQ(WriteJson(SaveScene(*again->Content)), text);
}

TEST_CASE_FIXTURE(Fixture, "Scenes that make no sense are refused with the place")
{
	const auto with = [](std::string_view entities)
	{
		return std::format(
			"{{\"format\": 1, \"kind\": \"Scene\", \"versions\": {{}}, \"entities\": [\n{}]}}", entities);
	};
	const std::string a = "{\"id\": \"00000000000000a1\", \"name\": \"a\", \"components\": {}},\n";
	CHECK_EQ(FailureOf("[]"), "A.scene:1:1: a scene is an object, not a list of 0");
	CHECK_EQ(FailureOf("{}"), "A.scene:1:1: \"kind\" is missing. It has to be \"Scene\"");
	CHECK_EQ(FailureOf(R"({"kind": "Prefab"})"),
		"A.scene:1:10: this is a file of the kind the text \"Prefab\", not a scene");
	CHECK_EQ(FailureOf(R"({"kind": "Scene", "format": 2})"),
		"A.scene:1:29: the scene has format 2; this program reads up to 1");
	CHECK_EQ(
		FailureOf(R"({"kind": "Scene", "format": 1, "lights": []})"), "A.scene:1:42: \"lights\" does not belong here");
	CHECK_EQ(FailureOf(with("3")), "A.scene:2:1: an entity is an object, not the number 3");
	CHECK_EQ(FailureOf(with("{\"id\": \"a1\"}")),
		"A.scene:2:8: an entity's id is 16 hexadecimal digits, not the text \"a1\"");
	CHECK_EQ(FailureOf(with("{\"id\": \"0000000000000000\"}")),
		"A.scene:2:8: an entity's id is 16 hexadecimal digits, not the text \"0000000000000000\"");
	CHECK_EQ(FailureOf(with(a + "{\"id\": \"00000000000000a1\", \"name\": \"b\", \"components\": {}}")),
		"A.scene:3:8: the id 00000000000000a1 is used twice, first by \"a\"");
	CHECK_EQ(
		FailureOf(with(
			a +
			"{\"id\": \"00000000000000a2\", \"name\": \"b\", \"parent\": \"00000000000000a3\", \"components\": {}}")),
		"A.scene:3:51: the parent of \"b\", 00000000000000a3, is not in this scene");
	CHECK_EQ(
		FailureOf(with(
			"{\"id\": \"00000000000000a1\", \"name\": \"a\", \"parent\": \"00000000000000a2\", \"components\": {}},\n"
			"{\"id\": \"00000000000000a2\", \"name\": \"b\", \"parent\": \"00000000000000a1\", \"components\": {}}")),
		"A.scene:3:51: \"b\" is its own parent, through \"a\"");
	CHECK_EQ(FailureOf(with("{\"id\": \"00000000000000a1\", \"name\": \"a\", \"components\": {\"Marker\": {}}}")),
		"A.scene:2:66: \"versions\" does not say which version of Marker this is");
}

TEST_CASE_FIXTURE(Fixture, "A parent may come after its children")
{
	const Result<LoadedScene> scene = Load(R"({"format": 1, "kind": "Scene", "versions": {}, "entities": [
		{"id": "00000000000000a1", "name": "a", "parent": "00000000000000a2", "components": {}},
		{"id": "00000000000000a2", "name": "b", "components": {}}]})");
	REQUIRE(scene.IsOk());
	CHECK_EQ(NamesInOrder(*scene->Content), Names{"b", "a"});
}

TEST_SUITE_END();
