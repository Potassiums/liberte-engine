#include "Engine/Game/EngineTypes.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Render/LightGrid.h"
#include "Engine/Render/Mips.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Render/ScreenPace.h"
#include "Engine/World/ComponentRegistry.h"
#include "Engine/World/Transform.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <random>

using namespace Engine;

TEST_SUITE_BEGIN("Render");

TEST_CASE("Boxes grow with what is in them, and around what was turned")
{
	Bounds box;
	CHECK(box.IsEmpty());
	CHECK(Transformed(box, mat4(1)).IsEmpty());
	box.Add(vec3(1, 2, 3));
	CHECK_FALSE(box.IsEmpty());
	CHECK_EQ(box.HalfSize(), vec3(0));
	box.Add(vec3(-1, 0, 3));
	CHECK_EQ(box.Center(), vec3(0, 1, 3));
	const Bounds turned = Transformed(Bounds{vec3(-1), vec3(1)},
		glm::translate(mat4(1), vec3(5, 0, 0)) * glm::rotate(mat4(1), glm::radians(45.0f), vec3(0, 1, 0)));
	CHECK_LT(glm::distance(turned.Center(), vec3(5, 0, 0)), 1e-5f);
	CHECK_LT(glm::distance(turned.HalfSize(), vec3(std::sqrt(2.0f), 1, std::sqrt(2.0f))), 1e-5f);
}

TEST_CASE("A camera sees what is before it, however far away")
{
	RenderCamera camera;
	const auto sees = [&](vec3 center)
	{
		const Frustum frustum = FrustumOf(ProjectionMatrix(camera.Lens, 1.5f, 100) * ViewMatrix(camera));
		return frustum.Touches({center - 0.5f, center + 0.5f});
	};
	CHECK(sees({0, 0, -5}));
	CHECK(sees({0, 0, -100000}));
	CHECK_FALSE(sees({0, 0, 5}));
	CHECK_FALSE(sees({0, 5, -5}));
	CHECK(sees({0, 3.2f, -5})); // Only its lower edge.
	camera.Lens.Kind = Projection::Orthographic;
	CHECK(sees({6, 4, -50}));
	CHECK_FALSE(sees({0, 6, -50}));
	CHECK_FALSE(sees({0, 0, -101}));
}

TEST_CASE("Depth is 1 at the near plane and falls to 0")
{
	Camera lens;
	const auto depth = [&](float distance)
	{
		const vec4 clip = ProjectionMatrix(lens, 1, 50) * vec4(0, 0, -distance, 1);
		return clip.z / clip.w;
	};
	CHECK_EQ(depth(lens.Near), doctest::Approx(1));
	CHECK_EQ(depth(1000 * lens.Near), doctest::Approx(0.001));
	lens.Kind = Projection::Orthographic;
	CHECK_EQ(depth(lens.Near), doctest::Approx(1));
	CHECK_EQ(depth(50), doctest::Approx(0));
}

TEST_CASE("Every place finds the lamps that reach it")
{
	std::mt19937 random(7);
	std::uniform_real_distribution<float> any(-1, 1);
	std::vector<RenderLight> lamps(300);
	for (RenderLight& lamp : lamps)
	{
		lamp.Kind = RenderLight::LightKind::Point;
		lamp.Position = vec3(any(random) * 30, any(random) * 10, any(random) * 60);
		lamp.Range = 1 + 5 * std::abs(any(random));
	}
	for (const Projection kind : {Projection::Perspective, Projection::Orthographic})
	{
		RenderCamera camera;
		camera.Position = vec3(1, 2, 20);
		camera.Rotation = FromEulerDegrees({-10, 20, 0});
		camera.Lens.Kind = kind;
		const mat4 view = ViewMatrix(camera), projection = ProjectionMatrix(camera.Lens, 1.6f, 200);
		const LightGrid grid =
			MakeLightGrid(lamps, view, vec2(projection[0][0], projection[1][1]), kind == Projection::Orthographic);
		size_t reached = 0, listed = 0;
		for (int i = 0; i < 4000; i++)
		{
			const float depth = 0.2f + 80 * std::abs(any(random));
			const vec2 clip(any(random), any(random));
			// As the shader does it.
			const float scale = kind == Projection::Perspective ? depth : 1.0f;
			const vec3 inView(clip.x / projection[0][0] * scale, clip.y / projection[1][1] * scale, -depth);
			const vec3 place = camera.Position + camera.Rotation * inView;
			const auto column = static_cast<uint32_t>((clip.x * 0.5f + 0.5f) * LightGrid::Columns);
			const auto row = static_cast<uint32_t>((0.5f - clip.y * 0.5f) * LightGrid::Rows);
			const auto slice = static_cast<uint32_t>(
				std::clamp(std::log2(depth) * grid.SliceScale + grid.SliceOffset, 0.0f, LightGrid::Slices - 1.0f));
			const LightGrid::Cell cell = grid.Cells[(slice * LightGrid::Rows + row) * LightGrid::Columns + column];
			const std::span<const uint32_t> found(grid.Lamps.data() + cell.First, cell.Count);
			listed += found.size();
			for (uint32_t lamp = 0; lamp < lamps.size(); lamp++)
				if (glm::distance(lamps[lamp].Position, place) < lamps[lamp].Range)
				{
					reached++;
					REQUIRE(std::ranges::find(found, lamp) != found.end());
				}
		}
		CHECK_GT(reached, 300);
		CHECK_LT(listed, 4000 * lamps.size() / 20); // Else the grid would be of no use.
	}
}

TEST_CASE("Smaller pictures of a texture are averages of light")
{
	Image image(4, 2);
	for (uint32_t y = 0; y < 2; y++)
		for (uint32_t x = 0; x < 4; x++)
		{
			const uint8_t value = x % 2 ? 255 : 0;
			const uint8_t pixel[4] = {value, value, value, 255};
			std::copy_n(pixel, 4, image.At(x, y));
		}
	const std::vector<Image> mips = MakeMips(image, TextureUse::Color);
	REQUIRE_EQ(mips.size(), 2);
	CHECK_EQ(mips[0].Width, 2);
	CHECK_EQ(mips[1].Width, 1);
	CHECK_EQ(mips[1].Height, 1);
	CHECK_EQ(int(*mips[0].At(0, 0)), 188); // Half the light, not half the number.
	CHECK_EQ(int(*MakeMips(image, TextureUse::Data)[0].At(0, 0)), 128);
}

TEST_CASE("What cannot be seen in a texture gives nothing to its smaller pictures")
{
	Image image(2, 1);
	const uint8_t leaf[4] = {200, 100, 50, 255}, hole[4] = {255, 0, 255, 0};
	std::copy_n(leaf, 4, image.At(0, 0));
	std::copy_n(hole, 4, image.At(1, 0));
	const std::vector<Image> mips = MakeMips(image, TextureUse::Color);
	REQUIRE_EQ(mips.size(), 1);
	const uint8_t* pixel = mips[0].At(0, 0);
	CHECK_LE(std::abs(pixel[0] - 200), 1);
	CHECK_LE(std::abs(pixel[2] - 50), 1);
	CHECK_EQ(int(pixel[3]), 128);
}

TEST_CASE("Averaged normals stay directions")
{
	Image image(2, 1);
	const uint8_t left[4] = {0, 128, 128, 255}, up[4] = {128, 255, 128, 255};
	std::copy_n(left, 4, image.At(0, 0));
	std::copy_n(up, 4, image.At(1, 0));
	const std::vector<Image> mips = MakeMips(image, TextureUse::Normal);
	REQUIRE_EQ(mips.size(), 1);
	const uint8_t* pixel = mips[0].At(0, 0);
	const vec3 normal = vec3(pixel[0], pixel[1], pixel[2]) / 127.5f - 1.0f;
	CHECK_EQ(glm::length(normal), doctest::Approx(1).epsilon(0.02));
	CHECK_EQ(normal.x, doctest::Approx(-0.707).epsilon(0.02));
}

TEST_CASE("Odd sizes shrink to a single pixel")
{
	const std::vector<Image> mips = MakeMips(Image(5, 3), TextureUse::Color);
	REQUIRE_EQ(mips.size(), 2);
	CHECK_EQ(mips[0].Width, 2);
	CHECK_EQ(mips[0].Height, 1);
	CHECK(MakeMips(Image(1, 1), TextureUse::Data).empty());
}

TEST_CASE("A mesh of the editor becomes one that can be drawn")
{
	// A roof of two halves that are smooth together, a wall of another material below it, and a line that nobody sees.
	EditMesh roof;
	roof.Points = {{-1, 0, 0}, {-1, 0, -2}, {0, 1, 0}, {0, 1, -2}, {1, 0, 0}, {1, 0, -2}, {0, -1, 0}};
	const auto add = [&](std::array<uint32_t, 3> at, uint32_t group, uint32_t smooth, uint16_t material)
	{
		EditTriangle& triangle = roof.Triangles.emplace_back(at);
		for (size_t c = 0; c < 3; c++)
			triangle.Uv[c] = vec2(roof.Points[at[c]].x, roof.Points[at[c]].z);
		triangle.Group = group;
		triangle.Smooth = smooth;
		triangle.Material = material;
	};
	add({0, 2, 3}, 0, 1, 0);
	add({0, 3, 1}, 0, 1, 0);
	add({2, 4, 5}, 1, 1, 0);
	add({2, 5, 3}, 1, 1, 0);
	add({0, 6, 4}, 2, 0, 2);
	add({0, 4, 4}, 2, 0, 2);
	CHECK_EQ(roof.FreeGroup(), 3);
	CHECK_EQ(roof.FreeSmooth(), 2);

	const Mesh mesh = ToMesh(roof);
	REQUIRE_EQ(mesh.Parts.size(), 3);
	CHECK_EQ(mesh.Parts[0].IndexCount, 12);
	CHECK_EQ(mesh.Parts[1].IndexCount, 0); // So that the third part is the third material.
	CHECK_EQ(mesh.Parts[2].IndexCount, 3);
	CHECK_EQ(mesh.Positions.size(), 6 + 3); // The ridge's corners are one for both halves.
	for (size_t i = 0; i < mesh.Positions.size(); i++)
		if (mesh.Positions[i].y == 1)
			CHECK_LT(glm::distance(mesh.Normals[i], vec3(0, 1, 0)), 1e-5f);
	CHECK_LT(glm::distance(mesh.Normals[mesh.Indices[12]], vec3(0, 0, 1)), 1e-5f);
	CHECK_EQ(mesh.Box.Min.y, -1);
	CHECK_EQ(mesh.Box.Max.y, 1);
	CHECK_EQ(mesh.Parts[0].Box.Min.y, 0);

	for (EditTriangle& triangle : roof.Triangles)
		triangle.Smooth = 0;
	CHECK_EQ(ToMesh(roof).Positions.size(), 8 + 3);
	CHECK(ToMesh({}).Parts.empty());
}

TEST_CASE("A renderer without a mesh draws the one that is made in the editor")
{
	ComponentRegistry components;
	AddEngineComponents(components);
	World world(components);
	EditMesh triangle;
	triangle.Points = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
	triangle.Triangles.emplace_back(std::array<uint32_t, 3>{0, 1, 2});
	const auto make = [&](const char* name, AssetId mesh, const EditMesh& edited)
	{
		const Entity entity = world.Create(name);
		world.Add<MeshRenderer>(entity, {mesh, {}, true});
		world.Add<EditableMesh>(entity, {edited});
		return entity;
	};
	make("Has another", AssetId{5}, triangle);
	const Entity edited = make("Edited", {}, triangle);
	make("Empty", {}, {});
	world.Add<EditableMesh>(world.Create("Not drawn"), {triangle});
	AssetDatabase assets;
	AnimationPlayer player(assets);
	const RenderScene scene = GatherScene(world, player);
	REQUIRE_EQ(scene.Things.size(), 2);
	CHECK_EQ(scene.Things[0].Edited, nullptr);
	CHECK(scene.Things[1].Source == edited);
	CHECK_EQ(scene.Things[1].Edited, world.TryGet<EditableMesh>(edited));

	const std::unique_ptr<World> copy = world.Copy(); // As a game does: it takes no room of its own.
	CHECK_EQ(copy->TryGet<EditableMesh>(copy->Find(world.IdOf(edited)))->Content.Pointer(),
		world.TryGet<EditableMesh>(edited)->Content.Pointer());
}

TEST_CASE("A world becomes a scene to draw")
{
	ComponentRegistry components;
	AddEngineComponents(components);
	World world(components);
	const Entity parent = world.Create("Parent");
	world.Add<Transform>(parent, {vec3(1, 0, 0), FromEulerDegrees({0, 90, 0}), vec3(2)});
	const Entity thing = world.Create("Thing", parent);
	world.Add<Transform>(thing, {vec3(0, 0, -1), quat(1, 0, 0, 0), vec3(1)});
	world.Add<MeshRenderer>(thing, {AssetId{5}, {}, true});
	world.Add<MeshRenderer>(world.Create("Without a mesh"));
	SpotLight spot;
	spot.Color = vec3(1, 0.5f, 0);
	spot.Intensity = 10;
	world.Add<SpotLight>(thing, spot);
	DirectionalLight dark;
	dark.Intensity = 0;
	world.Add<DirectionalLight>(world.Create("Dark sun"), dark);
	Sky sky;
	sky.Intensity = 7;
	world.Add<Sky>(world.Create("Sky"), sky);
	world.Add<Sky>(world.Create("Another sky"));

	AssetDatabase assets;
	AnimationPlayer player(assets);
	const RenderScene scene = GatherScene(world, player);
	REQUIRE_EQ(scene.Things.size(), 1);
	CHECK(scene.Things[0].Source == thing);
	CHECK_LT(glm::distance(vec3(scene.Things[0].WorldFromLocal[3]), vec3(-1, 0, 0)), 1e-5f);
	REQUIRE_EQ(scene.Lights.size(), 1);
	CHECK_LT(glm::distance(scene.Lights[0].Direction, vec3(-1, 0, 0)), 1e-5f);
	CHECK_EQ(scene.Lights[0].Color, vec3(10, 5, 0));
	CHECK_EQ(scene.Lights[0].Range, spot.Range); // Ranges are metres and do not grow with the entity.
	CHECK_EQ(scene.Background.Intensity, 7);
}

TEST_CASE("The camera with the highest priority is taken, and the first of several")
{
	ComponentRegistry components;
	AddEngineComponents(components);
	World world(components);
	CHECK(FindCamera(world) == Entity::None);
	const Entity first = world.Create("First"), second = world.Create("Second"), third = world.Create("Third");
	Camera camera;
	world.Add<Camera>(second, camera);
	world.Add<Camera>(first, camera);
	CHECK(FindCamera(world) == first);
	camera.Priority = 1;
	world.Add<Camera>(third, camera);
	CHECK(FindCamera(world) == third);
}

TEST_CASE("Without a camera everything is seen")
{
	const Bounds bounds{vec3(-3, 0, -2), vec3(5, 4, 2)};
	for (const float aspect : {0.5f, 1.0f, 2.0f})
	{
		const RenderCamera camera = CameraAround(bounds, aspect);
		const mat4 matrix = ProjectionMatrix(camera.Lens, aspect, 100) * ViewMatrix(camera);
		for (int corner = 0; corner < 8; corner++)
		{
			const vec3 place(corner & 1 ? bounds.Min.x : bounds.Max.x, corner & 2 ? bounds.Min.y : bounds.Max.y,
				corner & 4 ? bounds.Min.z : bounds.Max.z);
			const vec4 clip = matrix * vec4(place, 1);
			CHECK(std::abs(clip.x) <= clip.w);
			CHECK(std::abs(clip.y) <= clip.w);
			CHECK(clip.z <= clip.w);
		}
	}
	CHECK(std::isfinite(CameraAround({}, 1).Position.x));
}

namespace
{

// A screen that shows a picture each second, and a program that draws for it at the pace it is given.
struct ScreenModel
{
	double Work = 0.3; // How long a picture takes.
	int Between = 0;   // Pictures of the screen that the system needs to put the windows together.
	ScreenPace Pace{1};
	double Now = 100;
	std::deque<double> Seen; // When the last pictures came, or will come.

	int LateOf(int pictures)
	{
		int late = 0;
		for (int i = 0; i < pictures; i++)
		{
			const size_t behind = size_t(Pace.Behind());
			if (Seen.size() > behind)
				Now = std::max(Now, Seen[Seen.size() - 1 - behind]);
			Pace.Begin(Now);
			Now += Work;
			const double soonest = std::floor(Now) + 1 + Between, before = Seen.empty() ? 0 : Seen.back();
			late += before > 0 && soonest > before + 1;
			Seen.push_back(std::max(soonest, before + 1));
		}
		return late;
	}
	void Rest()
	{
		Now = std::floor(Now) + 50;
		Seen.clear();
	}
};

} // namespace

TEST_CASE("As few pictures lie ready for the screen as it goes without losing any")
{
	ScreenModel screen;
	CHECK_EQ(screen.LateOf(2000), 0);
	CHECK_EQ(screen.Pace.Behind(), 0);

	screen.Between = 1; // As with a window that lies among others.
	CHECK_LE(screen.LateOf(20), 4);
	CHECK_EQ(screen.Pace.Behind(), 1);
	CHECK_EQ(screen.LateOf(5000), 0);

	// After a rest it tries again, but each time that is in vain it waits longer.
	int tries = 0;
	for (int i = 0; i < 100; i++)
	{
		screen.Rest();
		tries += screen.LateOf(100) > 0;
		CHECK_EQ(screen.Pace.Behind(), 1);
	}
	CHECK_GE(tries, 2);
	CHECK_LE(tries, 5);
}

TEST_CASE("Pictures that take long may lie ready, and no longer than they do")
{
	ScreenModel screen;
	screen.Work = 2.2;
	screen.LateOf(50);
	CHECK_EQ(screen.Pace.Behind(), ScreenPace::s_MostBehind);
	screen.Work = 0.3;
	for (int i = 0; i < 4; i++)
	{
		screen.LateOf(5000);
		screen.Rest();
	}
	screen.LateOf(10);
	CHECK_EQ(screen.Pace.Behind(), 0);
}

TEST_CASE("A picture that is late now and then changes nothing")
{
	ScreenModel screen;
	for (int i = 0; i < 200; i++)
	{
		screen.Work = i % 10 == 0 ? 1.4 : 0.3;
		screen.LateOf(1);
	}
	CHECK_EQ(screen.Pace.Behind(), 0);
}

TEST_SUITE_END();
