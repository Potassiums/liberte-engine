#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"
#include "Engine/Assets/Texture.h"
#include "Unit/GltfMaker.h"

#include <doctest/doctest.h>

#include <random>

using namespace Engine;
using Tests::GltfMaker;
using Tests::Opened;
using Tests::Triangle;

TEST_SUITE_BEGIN("Assets");

TEST_CASE("A glTF mesh is read with everything it has")
{
	GltfMaker maker;
	maker.Add(std::vector<vec3>{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}, "VEC3", 5126);
	maker.Add(std::vector<vec3>(4, vec3(0, 0, 2)), "VEC3", 5126);
	maker.Add(std::vector<uint16_t>{0, 65535, 65535, 65535, 65535, 0, 0, 0}, "VEC2", 5123, true);
	maker.Add(std::vector<uint8_t>{255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 9, 9, 9, 128}, "VEC4", 5121, true);
	maker.Add(std::vector<uint8_t>{0, 1, 2, 0, 2, 3}, "SCALAR", 5121);
	maker.Add(std::vector<uint32_t>{0, 1, 3, 2}, "SCALAR", 5125);
	maker.Set("materials", R"([{"name": "Red"}, {"name": "Blue"}])");
	maker.Set("meshes", R"([{"name": "Two parts", "primitives": [
		{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2, "COLOR_0": 3}, "indices": 4, "material": 1},
		{"attributes": {"POSITION": 0}, "indices": 5, "mode": 5},
		{"attributes": {"POSITION": 0}, "mode": 0}]}])");
	Opened file(maker.AsBinary());
	CHECK(file.Problems.empty());
	const auto mesh = file.Load<Mesh>("Two parts");
	REQUIRE_EQ(mesh->Parts.size(), 2);
	CHECK_EQ(mesh->Parts[0].IndexCount, 6);
	CHECK_EQ(mesh->Parts[0].Material, file.Find("Material", "Blue"));
	CHECK_EQ(mesh->Parts[1].FirstIndex, 6);
	CHECK_EQ(mesh->Parts[1].IndexCount, 6);
	CHECK_FALSE(mesh->Parts[1].Material);
	CHECK_EQ(mesh->Normals[0], vec3(0, 0, 1)); // Made as long as it should be.
	CHECK_EQ(mesh->Uvs[1], vec2(1, 1));
	CHECK_EQ(mesh->Tangents[0], vec4(1, 0, 0, 1));
	CHECK_EQ(mesh->Colors[0], 0xff0000ff);
	CHECK_EQ(mesh->Colors[3], 0x80090909);
	CHECK_EQ(mesh->Box.Max, vec3(1, 1, 0));
	// The strip has no normals: its two triangles got corners of their own, and both face the same way.
	for (uint32_t i = 6; i < 12; i++)
		CHECK_EQ(mesh->Normals[mesh->Indices[i]], vec3(0, 0, 1));
}

TEST_CASE("Elements that only differ in places, or lie apart from each other, are read")
{
	GltfMaker maker = Triangle();
	maker.Add(std::vector<uint8_t>{2}, "SCALAR", 5121);
	maker.Add(std::vector<vec3>{{0, 5, 0}}, "VEC3", 5126);
	maker.Add(std::vector<vec4>{{0, 0, 0, 9}, {2, 0, 0, 9}, {0, 2, 0, 9}}, "VEC4", 5126);
	Json& positions = maker.Document.Find("accessors")->AsArray()[0];
	SUBCASE("sparse")
	{
		positions.Set("sparse", *ReadJson(R"({"count": 1, "indices": {"bufferView": 2, "componentType": 5121},
			"values": {"bufferView": 3}})"));
		CHECK_EQ(Opened(maker.AsBinary()).Load<Mesh>("Triangle")->Positions[2], vec3(0, 5, 0));
	}
	SUBCASE("sparse, changing what is not there")
	{
		positions.Set("sparse", *ReadJson(R"({"count": 1, "indices": {"bufferView": 2, "componentType": 5121},
			"values": {"bufferView": 3}})"));
		positions.Set("count", 2);
		CHECK_EQ(Opened(maker.AsBinary()).Failure<Mesh>("Triangle"),
			"accessors[0].sparse changes elements that do not exist");
	}
	SUBCASE("apart")
	{
		maker.Document.Find("bufferViews")->AsArray()[4].Set("byteStride", 16);
		positions.Set("bufferView", 4);
		CHECK_EQ(Opened(maker.AsBinary()).Load<Mesh>("Triangle")->Positions[2], vec3(0, 2, 0));
	}
}

TEST_CASE("A glTF material is read with its textures")
{
	GltfMaker maker;
	Image image(1, 1);
	image.Pixels = {10, 20, 30, 255};
	maker.Add(EncodePng(image), "SCALAR", 5121);
	maker.Set("images", R"([{"bufferView": 0, "mimeType": "image/png", "name": "Bark"}])");
	maker.Set("samplers", R"([{"wrapS": 33071, "wrapT": 33648, "magFilter": 9728}])");
	maker.Set("textures", R"([{"source": 0, "sampler": 0}, {"source": 0}])");
	maker.Set("materials", R"([{"name": "Tree", "doubleSided": true, "alphaMode": "MASK", "alphaCutoff": 0.25,
		"pbrMetallicRoughness": {"baseColorFactor": [1, 0.5, 0.25, 1], "metallicFactor": 0, "roughnessFactor": 0.75,
			"baseColorTexture": {"index": 0, "extensions": {"KHR_texture_transform":
				{"scale": [2, 3], "offset": [0.5, 0], "rotation": 1.5707963}}}},
		"occlusionTexture": {"index": 1, "texCoord": 1, "strength": 0.5,
			"extensions": {"KHR_texture_transform": {"scale": [2, 3], "offset": [0.5, 0], "rotation": 1.5707963}}},
		"emissiveFactor": [1, 0, 0],
		"extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 5}}},
		{"name": "Tree", "extensions": {"KHR_materials_unlit": {}}}])");
	Opened file(maker.AsBinary());
	REQUIRE(file.Problems.empty());
	const auto material = file.Load<Material>("Tree");
	CHECK_EQ(material->Mode, MaterialMode::Cutout);
	CHECK_EQ(material->CutoutLevel, 0.25f);
	CHECK(material->IsTwoSided);
	CHECK_EQ(material->Color, vec4(1, 0.5f, 0.25f, 1));
	CHECK_EQ(material->Metalness, 0);
	CHECK_EQ(material->Roughness, 0.75f);
	CHECK_EQ(material->EmissionStrength, 5);
	CHECK_EQ(material->Tiling, vec2(2, 3));
	CHECK_EQ(material->Turn, doctest::Approx(90));
	CHECK(material->OcclusionOnSecondUv);
	CHECK_EQ(material->ColorTexture, file.Find("Texture", "Bark"));
	CHECK_EQ(material->OcclusionTexture, file.Find("Texture", "Bark 2"));
	CHECK(file.Load<Material>("Tree 2")->IsUnlit);
	CHECK_EQ(file.Load<Material>("Tree 2")->Metalness, 1); // What glTF says when a file says nothing.

	const auto texture = file.Load<Texture>("Bark");
	CHECK_EQ(texture->Picture.Pixels, image.Pixels);
	CHECK_EQ(texture->Settings.WrapU, TextureWrap::Clamp);
	CHECK_EQ(texture->Settings.WrapV, TextureWrap::Mirror);
	CHECK_EQ(texture->Settings.Filter, TextureFilter::Pixelated);
}

TEST_CASE("The scene in a glTF file is read as a tree with its lights and cameras")
{
	GltfMaker maker = Triangle();
	maker.Set("extensions", R"({"KHR_lights_punctual": {"lights": [
		{"type": "directional", "intensity": 2, "color": [1, 0.5, 0]},
		{"type": "spot", "intensity": 30, "range": 8, "spot": {"innerConeAngle": 0.5, "outerConeAngle": 1}},
		{"type": "point", "intensity": 2}]}})");
	maker.Set("cameras", R"([{"type": "perspective", "perspective": {"yfov": 1.5707963, "znear": 0.5}},
		{"type": "orthographic", "orthographic": {"xmag": 3, "ymag": 2, "zfar": 9, "znear": 1}}])");
	maker.Set("nodes", R"([
		{"name": "Root", "children": [2, 1], "translation": [1, 2, 3]},
		{"name": "Child", "mesh": 0, "matrix": [0,0,-2,0, 0,2,0,0, 2,0,0,0, 5,6,7,1]},
		{"camera": 0, "children": [3], "rotation": [0, 0.7071068, 0, 0.7071068]},
		{"name": "Sun", "extensions": {"KHR_lights_punctual": {"light": 0}}},
		{"name": "Spot", "extensions": {"KHR_lights_punctual": {"light": 1}}},
		{"name": "Lamp", "extensions": {"KHR_lights_punctual": {"light": 2}}},
		{"name": "Flat", "camera": 1},
		{"name": "In no scene"}])");
	maker.Set("scenes", R"([{"nodes": [7]}, {"nodes": [0, 4, 5, 6]}])");
	maker.Set("scene", "1");
	Opened file(maker.AsBinary());
	REQUIRE(file.Problems.empty());
	const auto model = file.Load<Model>("Thing");
	REQUIRE_EQ(model->Nodes.size(), 7);
	std::string order;
	for (const ModelNode& node : model->Nodes)
		order += std::format("{}<{} ", node.Name, node.Parent);
	CHECK_EQ(order, "Root<-1 Node 2<0 Sun<1 Child<0 Spot<-1 Lamp<-1 Flat<-1 ");
	CHECK_EQ(model->Nodes[0].Place.Position, vec3(1, 2, 3));
	const ModelNode& child = model->Nodes[3];
	CHECK_EQ(child.Mesh, file.Find("Mesh", "Triangle"));
	CHECK_EQ(child.Place.Position, vec3(5, 6, 7));
	CHECK_EQ(child.Place.Scale.x, doctest::Approx(2));
	CHECK_LT(glm::length(child.Place.Rotation * vec3(1, 0, 0) - vec3(0, 0, -1)), 1e-5f);
	CHECK_EQ(std::get<Camera>(model->Nodes[1].Extra).FieldOfView, doctest::Approx(90));
	CHECK_EQ(std::get<Camera>(model->Nodes[6].Extra).Height, 4);
	CHECK_EQ(std::get<DirectionalLight>(model->Nodes[2].Extra).Color, vec3(1, 0.5f, 0));
	const auto& spot = std::get<SpotLight>(model->Nodes[4].Extra);
	CHECK_EQ(spot.Range, 8);
	CHECK_EQ(spot.OuterAngle, doctest::Approx(57.29578));
	CHECK_EQ(std::get<PointLight>(model->Nodes[5].Extra).Range, doctest::Approx(20)); // Where little of it is left.
}

TEST_CASE("Files beside a .gltf file are found, and said when they are missing")
{
	const GltfMaker maker = Triangle();
	Json document = maker.Document;
	document.Set("buffers", *ReadJson(R"([{"byteLength": 42, "uri": "The%20data.bin"}])"));
	Opened file(WriteJson(document));
	CHECK(file.Problems.empty());
	CHECK_EQ(
		file.Failure<Mesh>("Triangle"), "buffers[0] needs the file 'The data.bin' beside it, which cannot be opened");
	REQUIRE(WriteFile(file.Folder.Path() / "The data.bin", maker.Buffer()).IsOk());
	file.Assets.CloseFiles();
	CHECK_EQ(file.Load<Mesh>("Triangle")->Indices.size(), 3);
	const auto companions = file.Assets.ImporterFor("a.gltf")->ListCompanions(file.Folder.Path() / "Thing.gltf");
	REQUIRE(companions.IsOk());
	CHECK_EQ(*companions, std::vector<std::string>{"The data.bin"});

	document.Set("buffers", *ReadJson(R"([{"byteLength": 3, "uri": "data:application/octet-stream;base64,AQID"}])"));
	document.Find("accessors")->AsArray()[1].Set("componentType", 5121);
	document.Find("bufferViews")->AsArray()[1] = *ReadJson(R"({"buffer": 0, "byteLength": 3})");
	document.Find("accessors")->AsArray()[0].Remove("bufferView"); // Without data everything is 0.
	document.Find("accessors")->AsArray()[0].Set("count", 4);
	CHECK_EQ(Opened(WriteJson(document)).Load<Mesh>("Triangle")->Indices.size(), 3);
}

TEST_CASE("Mistakes in a glTF file are named with their place")
{
	const auto problem = [](std::string_view text)
	{
		const Opened file(text);
		return file.Problems.empty()
				   ? std::string("none")
				   : std::format("{}:{}: {}", file.Problems[0].Line, file.Problems[0].Column, file.Problems[0].Message);
	};
	CHECK_EQ(problem("[]"), "1:1: this is no glTF: it has to be an object");
	CHECK_EQ(problem("{}"), "1:1: this is no glTF: \"asset\" with a \"version\" is missing");
	CHECK_EQ(problem(R"({"asset": {"version": "1.0"}})"), "1:1: is glTF of version 1.0; only version 2 is supported");
	CHECK_EQ(problem("{\"asset\": {\"version\": \"2.0\"},\n\"extensionsRequired\": [\"KHR_draco_mesh_compression\"]}"),
		"2:24: needs the extension KHR_draco_mesh_compression, which is not supported. Export it without compressing "
		"the meshes");
	CHECK_EQ(problem("{\"asset\": {\"version\": \"2.0\"},\n\"meshes\": 3}"),
		"2:11: \"meshes\" has to be a list, not the number 3");

	const auto failure = [](const char* list, int index, const char* member, Json value)
	{
		GltfMaker maker = Triangle();
		maker.Document.Find(list)->AsArray()[static_cast<size_t>(index)].Set(member, std::move(value));
		Opened file(maker.AsBinary());
		return file.Failure<Mesh>("Triangle");
	};
	CHECK_EQ(
		failure("accessors", 0, "count", 4), "the elements of accessors[0] reach beyond the end of their buffer view");
	CHECK_EQ(failure("accessors", 0, "count", 2000000000),
		"the elements of accessors[0] reach beyond the end of their buffer view");
	CHECK_EQ(failure("accessors", 0, "count", -1),
		"\"count\" has to be a whole number from 0 to 2147483648, not the number -1");
	CHECK_EQ(failure("accessors", 0, "type", "VEC2"), "POSITION has 3 elements of 2 numbers; it has to have 3 of 3");
	CHECK_EQ(failure("accessors", 1, "componentType", 5126), "accessors[1] cannot be used for indices");
	CHECK_EQ(
		failure("bufferViews", 1, "byteLength", 9), "bufferViews[1] reaches beyond the end of its buffer (44 bytes)");
	CHECK_EQ(failure("bufferViews", 1, "buffer", 3), "there is no buffers[3]: the file has 1");
	CHECK_EQ(failure("bufferViews", 1, "byteOffset", 12), "a triangle uses vertex 16256 of 3");

	GltfMaker loop;
	loop.Set("nodes", R"([{"children": [1]}, {"children": [0]}])");
	loop.Set("scenes", R"([{"nodes": [0]}])");
	CHECK_EQ(Opened(loop.AsBinary()).Failure<Model>("Thing"), "nodes[0] is in the tree twice");
}

TEST_CASE("No damaged glTF file makes the reader crash")
{
	GltfMaker maker = Triangle();
	maker.Set("nodes", R"([{"mesh": 0, "children": [1]}, {"rotation": [0, 0, 0, 1]}])");
	maker.Set("scenes", R"([{"nodes": [0]}])");
	const std::vector<std::byte> thing = maker.AsBinary(), arm = Tests::Arm().AsBinary();
	Tests::TemporaryFolder folder;
	const std::filesystem::path path = folder.Path() / "Thing.glb";
	const AssetDatabase assets;
	const AssetImporter& importer = *assets.ImporterFor(path);
	std::mt19937 random(1); // The same mistakes every time.
	int opened = 0, read = 0;
	for (int round = 0; round < 1000; round++)
	{
		std::vector<std::byte> bytes = round % 4 < 2 ? thing : arm;
		// Digits for digits, so that most of them are still JSON; or anything at all.
		for (int change = 0; change < 1 + round % 3; change++)
		{
			std::byte& byte = bytes[random() % bytes.size()];
			if (round % 2 == 0)
				byte = std::byte(random() % 256);
			else if (byte >= std::byte('0') && byte <= std::byte('9'))
				byte = std::byte('0' + random() % 10);
		}
		if (round % 7 == 0)
			bytes.resize(random() % bytes.size());
		REQUIRE(WriteFile(path, bytes).IsOk());
		const auto file = importer.Open({path, {1}, nullptr});
		if (!file)
			continue;
		opened++;
		read += (*file)->Read(nullptr).IsOk();
		for (const AssetPart& part : (*file)->Parts())
			read += (*file)->Read(&part).IsOk();
	}
	CHECK_GT(opened, 200);
	CHECK_GT(read, 200);
}

TEST_SUITE_END();
