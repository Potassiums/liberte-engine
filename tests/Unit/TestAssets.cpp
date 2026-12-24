#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <set>

using namespace Engine;

namespace
{

Image Plain(uint8_t red, uint32_t side = 2)
{
	Image image(side, side);
	for (size_t i = 0; i < image.Pixels.size(); i++)
		image.Pixels[i] = i % 4 == 0 ? red : uint8_t(255);
	return image;
}

struct ProjectFolder
{
	Tests::TemporaryFolder Folder;
	AssetDatabase Assets;

	std::filesystem::path At(const char* path) const { return Folder.Path() / path; }
	void Picture(const char* path, uint8_t red) { REQUIRE(SavePng(At(path), Plain(red)).IsOk()); }
	void Move(const char* from, const char* to)
	{
		std::filesystem::create_directories(At(to).parent_path());
		std::filesystem::rename(At(from), At(to));
	}
	AssetId IdOf(const char* path)
	{
		const AssetEntry* entry = Assets.FindFile(path);
		return entry ? entry->Id : AssetId();
	}
	uint8_t RedOf(AssetId id)
	{
		const auto texture = Assets.Load<Texture>(id);
		REQUIRE_MESSAGE(texture.IsOk(), texture.GetError().Describe());
		return (*texture)->Picture.Pixels[0];
	}
};

// The first problem, without the path of the temporary folder.
std::string FirstOf(const std::vector<Error>& problems, const ProjectFolder& project)
{
	if (problems.empty())
		return "none";
	std::string text = problems[0].Describe();
	const std::string folder = PathToUtf8(project.Assets.Folder()) + "/";
	if (const size_t at = text.find(folder); at != std::string::npos)
		text.erase(at, folder.size());
	return text;
}

} // namespace

TEST_SUITE_BEGIN("Assets");

TEST_CASE("An asset keeps its id when its file is renamed or moved, with its label or without")
{
	ProjectFolder project;
	project.Picture("Wall.png", 10);
	project.Picture("Floor.png", 20);
	CHECK(project.Assets.Open(project.Folder.Path()).empty());
	const AssetId wall = project.IdOf("Wall.png"), floor = project.IdOf("Floor.png");
	REQUIRE(wall);
	CHECK_NE(wall, floor);
	CHECK_EQ(project.Assets.Find(wall)->Kind, "Texture");
	CHECK_EQ(project.Assets.Find(wall)->Name, "Wall");

	SUBCASE("together with its label")
	{
		project.Move("Wall.png", "Pictures/Stone wall.png");
		project.Move("Wall.png.asset", "Pictures/Stone wall.png.asset");
	}
	SUBCASE("without it")
	{
		project.Move("Wall.png", "Pictures/Stone wall.png");
	}
	CHECK_EQ(FirstOf(project.Assets.Refresh(), project), "none");
	CHECK_EQ(project.IdOf("Pictures/Stone wall.png"), wall);
	CHECK_EQ(project.IdOf("Floor.png"), floor);
	CHECK_EQ(project.Assets.Find(wall)->Name, "Stone wall");
	CHECK_EQ(project.RedOf(wall), 10);
	CHECK(std::filesystem::exists(project.At("Pictures/Stone wall.png.asset")));
	CHECK_FALSE(std::filesystem::exists(project.At("Wall.png.asset")));

	AssetDatabase another; // As on the computer of somebody else.
	CHECK(another.Open(project.Folder.Path()).empty());
	CHECK_EQ(another.FindFile("Pictures/Stone wall.png")->Id, wall);
}

TEST_CASE("While a folder is opened it is told how far that is, and later no more")
{
	ProjectFolder project;
	for (const char* name : {"A.png", "B.png", "C.png"})
		project.Picture(name, 10);
	std::vector<std::pair<size_t, size_t>> told;
	project.Assets.FollowOpening([&](size_t done, size_t all) { told.emplace_back(done, all); });
	CHECK(project.Assets.Open(project.Folder.Path()).empty());
	REQUIRE_FALSE(told.empty());
	CHECK_GE(told.size(), 3);
	for (size_t i = 0; i < told.size(); i++)
	{
		CHECK_EQ(told[i].first, i + 1);
		CHECK_EQ(told[i].second, told.size());
	}
	told.clear();
	project.Picture("D.png", 10);
	CHECK(project.Assets.Refresh().empty());
	CHECK(told.empty());
}

TEST_CASE("A copied file gets an id of its own, and the first one keeps its")
{
	ProjectFolder project;
	project.Picture("Crate.png", 1);
	CHECK(project.Assets.Open(project.Folder.Path()).empty());
	const AssetId id = project.IdOf("Crate.png");
	for (const char* name : {"Crate.png", "Crate.png.asset"})
		std::filesystem::copy_file(
			project.At(name), project.At(name == std::string("Crate.png") ? "A copy.png" : "A copy.png.asset"));

	SUBCASE("while it was open")
	{
		CHECK(project.Assets.Refresh().empty());
	}
	SUBCASE("while it was not")
	{
		CHECK(project.Assets.Open(project.Folder.Path()).empty());
	}
	CHECK_EQ(project.IdOf("Crate.png"), id);
	CHECK(project.IdOf("A copy.png"));
	CHECK_NE(project.IdOf("A copy.png"), id);
}

TEST_CASE("A changed file is read again")
{
	ProjectFolder project;
	project.Picture("Wall.png", 10);
	CHECK(project.Assets.Open(project.Folder.Path()).empty());
	const AssetId id = project.IdOf("Wall.png");
	const std::shared_ptr<const Texture> before = *project.Assets.Load<Texture>(id);
	CHECK_EQ(*project.Assets.Load<Texture>(id), before); // Shared, not read twice.
	const uint32_t version = project.Assets.Find(id)->Version;
	CHECK(project.Assets.Refresh().empty());
	CHECK_EQ(project.Assets.Find(id)->Version, version);

	REQUIRE(SavePng(project.At("Wall.png"), Plain(99, 3)).IsOk());
	CHECK(project.Assets.Refresh().empty());
	CHECK_EQ(project.IdOf("Wall.png"), id);
	const uint32_t changed = project.Assets.Find(id)->Version;
	CHECK_NE(changed, version);
	CHECK_EQ(project.RedOf(id), 99);
	CHECK_EQ(before->Picture.Pixels[0], 10); // Whoever still has the old one is not surprised.

	// What was made from it may be out of date after the project was closed for a while.
	CHECK(project.Assets.Open(project.Folder.Path()).empty());
	CHECK_NE(project.Assets.Find(id)->Version, version);
	CHECK_NE(project.Assets.Find(id)->Version, changed);
}

TEST_CASE("A file that changes twice in no time is read again as well")
{
	ProjectFolder project;
	const std::filesystem::path path = project.At("Wall.png");
	project.Picture("Wall.png", 10);
	const auto time = std::filesystem::last_write_time(path);
	const auto size = std::filesystem::file_size(path);
	project.Assets.Open(project.Folder.Path());
	const AssetId wall = project.IdOf("Wall.png");
	const std::shared_ptr<const Texture> before = *project.Assets.Load<Texture>(wall); // In use, so it stays.
	CHECK_EQ(before->Picture.Pixels[0], 10);
	// Clocks of file systems stand still for some milliseconds at a time: neither time nor size tell of the change.
	project.Picture("Wall.png", 11);
	std::filesystem::last_write_time(path, time);
	REQUIRE_EQ(std::filesystem::file_size(path), size);
	CHECK(project.Assets.Refresh().empty());
	CHECK_EQ(project.RedOf(wall), 11);
}

TEST_CASE("A model is read again when a file changes that it needs, and otherwise not opened twice")
{
	int opened = 0;
	struct Thing : AssetFile
	{
		std::vector<AssetPart> Parts() const override { return {{"Leg", "Left"}}; }
		Result<std::shared_ptr<const void>> Read(const AssetPart*) override { return Error{"not here"}; }
	};
	ProjectFolder project;
	project.Assets.AddImporter({.Kind = "Thing",
		.Extensions = {".thing"},
		.Open = [&](const AssetSource&) -> Result<std::unique_ptr<AssetFile>>
		{
			opened++;
			return std::unique_ptr<AssetFile>(std::make_unique<Thing>());
		},
		.ListCompanions = [](const std::filesystem::path&) -> Result<std::vector<std::string>>
		{ return std::vector<std::string>{"Legs/Left.leg", "Missing.leg"}; }});
	REQUIRE(WriteTextFile(project.At("Chair.thing"), "chair").IsOk());
	REQUIRE(WriteTextFile(project.At("Legs/Left.leg"), "wood").IsOk());
	project.Assets.Open(project.Folder.Path());
	const AssetId leg = PartId(project.IdOf("Chair.thing"), "Leg", "Left");
	REQUIRE(project.Assets.Find(leg));
	const uint32_t version = project.Assets.Find(leg)->Version;
	project.Assets.Refresh();
	CHECK_EQ(opened, 1);
	CHECK_EQ(project.Assets.All().at(1)->Id, leg);
	CHECK_EQ(project.Assets.Find(leg)->Version, version);

	REQUIRE(WriteTextFile(project.At("Legs/Left.leg"), "steel").IsOk());
	project.Assets.Refresh();
	CHECK_EQ(opened, 2);
	const uint32_t steel = project.Assets.Find(leg)->Version;
	CHECK_NE(steel, version);
	REQUIRE(WriteTextFile(project.At("Missing.leg"), "found").IsOk());
	project.Assets.Refresh();
	CHECK_NE(project.Assets.Find(leg)->Version, steel);
}

TEST_CASE("Nothing is put where it would not be looked for")
{
	ProjectFolder project;
	project.Picture("Wall.png", 1);
	project.Assets.Open(project.Folder.Path());
	const AssetId id = project.IdOf("Wall.png");
	const Result<void> moved = project.Assets.Move(id, ".Old/Wall.png");
	REQUIRE_FALSE(moved.IsOk());
	CHECK_EQ(moved.GetError().Describe(),
		".Old/Wall.png: no assets are looked for there: folders and files whose names begin with a dot are left out");
	CHECK_EQ(project.IdOf("Wall.png"), id);
	CHECK_FALSE(project.Assets.Create("A/.B/New.material", AnyValue(TypeOf<Material>())).IsOk());
	CHECK_FALSE(std::filesystem::exists(project.At("A")));
}

TEST_CASE("It does not matter how the path of the folder is spelled")
{
	// Another path to the same folder, as with links and the short names of Windows (C:/Users/RUNNER~1).
	ProjectFolder project;
	std::filesystem::create_directories(project.At("Game/Sub"));
	project.Picture("Game/Red.png", 255);
	if (!std::filesystem::exists(project.At("GAME"))) // Where it is another name.
		std::filesystem::create_directory_symlink(project.At("Game"), project.At("GAME"));
	CHECK(project.Assets.Open(project.At("GAME")).empty());
	CHECK(project.IdOf("Red.png"));
	const Result<AssetId> made = project.Assets.Create("Paint/New.material", AnyValue(TypeOf<Material>()));
	REQUIRE_MESSAGE(made.IsOk(), made.GetError().Describe());
	CHECK_EQ(project.IdOf("Paint/New.material"), *made);
	CHECK(project.Assets.Move(*made, "Sub/Old.material").IsOk());
	CHECK_EQ(project.IdOf("Sub/Old.material"), *made);
}

TEST_CASE("What is wrong with an asset is said, and nothing of it is thrown away")
{
	ProjectFolder project;
	project.Picture("Wall.png", 10);
	REQUIRE(WriteTextFile(project.At("Broken.gltf"), "{\n\t\"asset\": 3,\n}").IsOk());
	const std::vector<Error> problems = project.Assets.Open(project.Folder.Path());
	CHECK_EQ(problems.size(), 1);
	CHECK_EQ(FirstOf(problems, project), "Broken.gltf:3:1: a ',' before the closing '}'");
	const AssetId wall = project.IdOf("Wall.png"), broken = project.IdOf("Broken.gltf");
	REQUIRE(broken);
	CHECK_NE(project.Assets.Find(broken)->Problem, "");

	const auto failure = [&](AssetId id, std::string_view kind)
	{
		const Result<const AssetEntry*> found = project.Assets.Expect(id, kind);
		return found ? std::string("none") : found.GetError().Message;
	};
	CHECK_EQ(failure(wall, "Texture"), "none");
	CHECK_EQ(failure(wall, "Mesh"),
		wall.ToText() + " ('Wall' in Wall.png) is of the kind Texture, but one of the kind Mesh is needed here");
	CHECK_EQ(failure({17}, "Mesh"), "there is no asset 0000000000000011 (one of the kind Mesh is needed here)");

	std::filesystem::remove(project.At("Wall.png"));
	CHECK_EQ(FirstOf(project.Assets.Refresh(), project), "Broken.gltf:3:1: a ',' before the closing '}'");
	CHECK_EQ(failure(wall, "Texture"), "the file of the Texture " + wall.ToText() + " is missing: Wall.png");
	project.Picture("Wall.png", 11);
	project.Assets.Refresh();
	CHECK_EQ(project.IdOf("Wall.png"), wall);

	// A label that somebody damaged is not replaced: its id is in there and everything depends on it.
	const std::string label = *ReadTextFile(project.At("Wall.png.asset"));
	REQUIRE(WriteTextFile(project.At("Wall.png.asset"), "<<<<<<< HEAD\n" + label).IsOk());
	std::filesystem::remove(project.At("Broken.gltf"));
	std::filesystem::remove(project.At("Broken.gltf.asset"));
	CHECK_EQ(FirstOf(project.Assets.Refresh(), project), "Wall.png.asset:1:1: expected a value, found '<'");
	CHECK_FALSE(project.IdOf("Wall.png"));
	CHECK_EQ(*ReadTextFile(project.At("Wall.png.asset")), "<<<<<<< HEAD\n" + label);
	REQUIRE(WriteTextFile(project.At("Wall.png.asset"), label).IsOk());
	CHECK(project.Assets.Refresh().empty());
	CHECK_EQ(project.IdOf("Wall.png"), wall);
}

TEST_CASE("Settings of a file are kept in its label")
{
	ProjectFolder project;
	project.Picture("Wall.png", 10);
	CHECK(project.Assets.Open(project.Folder.Path()).empty());
	const AssetId id = project.IdOf("Wall.png");
	const Type* type = project.Assets.EditableTypeOf(id);
	REQUIRE_EQ(type, &TypeOf<TextureSettings>());
	const uint32_t version = project.Assets.Find(id)->Version;
	AnyValue changed = project.Assets.ReadValues(id).Take();
	REQUIRE(SetFields(*type, changed.Data(), *ReadJson(R"({"Filter": "Pixelated"})"), "s").IsOk());
	REQUIRE(project.Assets.WriteValues(id, changed).IsOk());
	CHECK_NE(project.Assets.Find(id)->Version, version);
	CHECK_EQ((*project.Assets.Load<Texture>(id))->Settings.Filter, TextureFilter::Pixelated);

	AssetDatabase another;
	CHECK(another.Open(project.Folder.Path()).empty());
	CHECK_EQ((*another.Load<Texture>(id))->Settings.Filter, TextureFilter::Pixelated);
	CHECK_EQ(project.Assets.EditableTypeOf(BuiltInMesh("Cube")), nullptr);
}

TEST_CASE("Materials are files that can be read and written")
{
	ProjectFolder project;
	Material gold;
	gold.Color = {1, 0.8f, 0.3f, 1};
	gold.Metalness = 1;
	REQUIRE(SaveMaterialFile(project.At("Gold.material"), gold).IsOk());
	CHECK(project.Assets.Open(project.Folder.Path()).empty());
	const auto read = project.Assets.Load<Material>(project.IdOf("Gold.material"));
	REQUIRE(read.IsOk());
	CHECK(AreEqual(TypeOf<Material>(), &gold, read->get()));

	REQUIRE(WriteTextFile(project.At("Gold.material"),
		"{\n\"format\": 1, \"kind\": \"Material\", \"version\": 1,\n\"material\": {\"Metalness\": 2}\n}")
			.IsOk());
	project.Assets.Refresh();
	const auto bad = project.Assets.Load<Material>(project.IdOf("Gold.material"));
	REQUIRE_FALSE(bad.IsOk());
	CHECK_EQ(FirstOf({bad.GetError()}, project),
		"Gold.material:3:27: material.Metalness has to be a number from 0 to 1, "
		"not the number 2");
}

TEST_CASE("The engine's own shapes are closed, face outwards and have a size of a metre")
{
	AssetDatabase assets;
	for (const char* name : {"Cube", "Sphere", "Cylinder", "Cone", "Plane"})
	{
		CAPTURE(std::string(name));
		const auto loaded = assets.Load<Mesh>(BuiltInMesh(name));
		REQUIRE(loaded.IsOk());
		const Mesh& mesh = **loaded;
		CHECK_EQ(mesh.Box.Max.x, doctest::Approx(0.5));
		CHECK_EQ(mesh.Box.Min.z, doctest::Approx(-0.5));
		CHECK(assets.Load<Material>(mesh.Parts[0].Material).IsOk());
		float volume = 0;
		for (size_t i = 0; i < mesh.Indices.size(); i += 3)
		{
			const vec3 a = mesh.Positions[mesh.Indices[i]], b = mesh.Positions[mesh.Indices[i + 1]],
					   c = mesh.Positions[mesh.Indices[i + 2]];
			volume += glm::dot(a, glm::cross(b, c)) / 6;
			CHECK_GT(glm::dot(glm::cross(b - a, c - a), mesh.Normals[mesh.Indices[i]]), 0);
		}
		const float expected = name == std::string("Cube")       ? 1.0f
							   : name == std::string("Sphere")   ? 0.5236f
							   : name == std::string("Cylinder") ? 0.7854f
							   : name == std::string("Cone")     ? 0.2618f
																 : 0.0f;
		CHECK_EQ(volume, doctest::Approx(expected).epsilon(0.01));
		for (size_t i = 0; i < mesh.Positions.size(); i++)
		{
			CHECK_EQ(glm::length(vec3(mesh.Tangents[i])), doctest::Approx(1));
			CHECK_LT(std::abs(glm::dot(vec3(mesh.Tangents[i]), mesh.Normals[i])), 1e-4f);
		}
	}
}

TEST_CASE("Tangents follow the texture, also where it is mirrored")
{
	// Two squares side by side in the plane; the texture is mirrored at the edge they share, as on a face with one half
	// drawn. Seen from +Z, the left one has U to the right and V down.
	Mesh mesh;
	mesh.Positions = {{-1, 1, 0}, {-1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 0, 0}, {1, 1, 0}};
	mesh.Normals.assign(6, vec3(0, 0, 1));
	mesh.Uvs = {{0, 0}, {0, 1}, {1, 1}, {1, 0}, {0, 1}, {0, 0}};
	mesh.Indices = {0, 1, 2, 0, 2, 3, 3, 2, 4, 3, 4, 5};
	mesh.Parts = {{0, 12, {}, {}}};
	mesh.Complete();
	CHECK_EQ(mesh.Positions.size(), 8); // The two on the edge are there twice.
	CHECK_EQ(mesh.Colors.size(), 8);
	CHECK_EQ(mesh.Tangents[0], vec4(1, 0, 0, 1));
	CHECK_EQ(mesh.Tangents[5], vec4(-1, 0, 0, -1));
	// The bitangent points to where the picture is up on both sides.
	for (size_t i = 0; i < mesh.Tangents.size(); i++)
		CHECK_EQ(glm::cross(mesh.Normals[i], vec3(mesh.Tangents[i])) * mesh.Tangents[i].w, vec3(0, 1, 0));
	for (size_t i = 6; i < 12; i++)
		CHECK_LT(mesh.Tangents[mesh.Indices[i]].w, 0);
}

TEST_CASE("Contents have the same number everywhere")
{
	std::vector<std::byte> bytes(100);
	for (size_t i = 0; i < bytes.size(); i++)
		bytes[i] = std::byte(i);
	const uint64_t hash = HashBytes(bytes);
	CHECK_EQ(hash, HashBytes(bytes));
	std::set<uint64_t> others = {hash};
	for (std::byte& byte : bytes) // Every single byte counts, and so does the length.
	{
		byte ^= std::byte(1);
		CHECK(others.insert(HashBytes(bytes)).second);
		byte ^= std::byte(1);
	}
	for (size_t length = 0; length < bytes.size(); length++)
		CHECK(others.insert(HashBytes(std::span(bytes).first(length))).second);
	// Written into files, so they must never change.
	CHECK_EQ(HashText("Mesh/Cube"), 3015422037469026340u);
	CHECK_EQ(hash, 18330920512778051254u);
	CHECK_EQ(BuiltInMesh("Cube").ToText(), "a773c32dcbb30adf");
}

TEST_SUITE_END();
