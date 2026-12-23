#pragma once
// glTF files for tests, put together piece by piece.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <cstring>

namespace Tests
{

using namespace Engine;

// A file with a buffer that is put together piece by piece.
class GltfMaker
{
public:
	Json Document = *ReadJson(R"({"asset": {"version": "2.0"}, "bufferViews": [], "accessors": []})");

	// Returns the number of the accessor.
	template <class T>
	int Add(const std::vector<T>& values, const char* type, int componentType, bool isNormalized = false)
	{
		while (m_Buffer.size() % 4 != 0)
			m_Buffer.push_back(std::byte(0));
		const size_t offset = m_Buffer.size(), bytes = values.size() * sizeof(T);
		const size_t numbers = type[0] == 'V' ? static_cast<size_t>(type[3] - '0') : type[0] == 'M' ? 16 : 1;
		const size_t numberSize = componentType >= 5125 ? 4 : componentType >= 5122 ? 2 : 1;
		m_Buffer.resize(offset + bytes);
		std::memcpy(m_Buffer.data() + offset, values.data(), bytes);
		Json::Array& views = Document.Find("bufferViews")->AsArray();
		Json::Array& accessors = Document.Find("accessors")->AsArray();
		views.push_back(Json::MakeObject({{"buffer", 0}, {"byteOffset", offset}, {"byteLength", bytes}}));
		accessors.push_back(Json::MakeObject({{"bufferView", views.size() - 1}, {"componentType", componentType},
			{"count", bytes / numbers / numberSize}, {"type", type}, {"normalized", isNormalized}}));
		return static_cast<int>(accessors.size()) - 1;
	}
	void Set(const char* name, std::string_view json) { Document.Set(name, *ReadJson(json)); }

	std::vector<std::byte> AsBinary() const
	{
		Json document = Document;
		document.Set("buffers", Json::MakeArray({Json::MakeObject({{"byteLength", m_Buffer.size()}})}));
		std::string text = WriteJson(document, JsonStyle::Compact);
		text.resize((text.size() + 3) / 4 * 4, ' ');
		std::vector<std::byte> bin = m_Buffer;
		bin.resize((bin.size() + 3) / 4 * 4);
		std::vector<std::byte> out;
		const auto number = [&](size_t value)
		{
			for (int shift = 0; shift < 32; shift += 8)
				out.push_back(std::byte(value >> shift & 0xff));
		};
		number(0x46546c67);
		number(2);
		number(12 + 8 + text.size() + 8 + bin.size());
		number(text.size());
		number(0x4e4f534a);
		for (const char c : text)
			out.push_back(std::byte(c));
		number(bin.size());
		number(0x004e4942);
		out.insert(out.end(), bin.begin(), bin.end());
		return out;
	}
	const std::vector<std::byte>& Buffer() const { return m_Buffer; }

private:
	std::vector<std::byte> m_Buffer;
};

struct Opened
{
	TemporaryFolder Folder;
	AssetDatabase Assets;
	std::vector<Error> Problems;

	explicit Opened(const std::vector<std::byte>& bytes, const char* name = "Thing.glb")
	{
		REQUIRE(WriteFile(Folder.Path() / name, bytes).IsOk());
		Problems = Assets.Open(Folder.Path());
	}
	explicit Opened(std::string_view text)
		: Opened({reinterpret_cast<const std::byte*>(text.data()),
					 reinterpret_cast<const std::byte*>(text.data()) + text.size()},
			  "Thing.gltf")
	{
	}
	AssetId Find(std::string_view kind, std::string_view name) const
	{
		for (const AssetEntry* entry : Assets.All())
			if (entry->Kind == kind && entry->Name == name)
				return entry->Id;
		return {};
	}
	template <class T>
	std::shared_ptr<const T> Load(std::string_view name)
	{
		const auto loaded = Assets.Load<T>(Find(T::s_AssetKind, name));
		REQUIRE_MESSAGE(loaded.IsOk(), loaded.GetError().Describe());
		return *loaded;
	}
	template <class T>
	std::string Failure(std::string_view name)
	{
		const auto loaded = Assets.Load<T>(Find(T::s_AssetKind, name));
		return loaded ? "none" : loaded.GetError().Message;
	}
};

inline GltfMaker Triangle()
{
	GltfMaker maker;
	maker.Add(std::vector<vec3>{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, "VEC3", 5126);
	maker.Add(std::vector<uint16_t>{0, 1, 2}, "SCALAR", 5123);
	maker.Set("meshes", R"([{"name": "Triangle", "primitives": [{"attributes": {"POSITION": 0}, "indices": 1}]}])");
	return maker;
}

// Two joints, the second a metre above the first, and a clip that moves both.
inline GltfMaker Arm()
{
	GltfMaker maker;
	const auto turn = [](float degrees) { return glm::angleAxis(glm::radians(degrees), vec3(0, 0, 1)); };
	const auto written = [](quat q) { return vec4(q.x, q.y, q.z, q.w); };
	maker.Add(std::vector<vec3>{{-0.1f, 0, 0}, {0.1f, 0, 0}, {0, 2, 0}}, "VEC3", 5126);                // 0
	maker.Add(std::vector<uint8_t>{0, 1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0}, "VEC4", 5121);                 // 1
	maker.Add(std::vector<vec4>{{0.75f, 0.25f, 0, 0}, {1, 0, 0, 0}, {1, 0, 0, 0}}, "VEC4", 5126);      // 2
	maker.Add(std::vector<mat4>{mat4(1), glm::translate(mat4(1), vec3(0, -1, 0))}, "MAT4", 5126);      // 3
	maker.Add(std::vector<float>{1, 2, 3}, "SCALAR", 5126);                                            // 4
	maker.Add(std::vector<vec4>{written(turn(0)), written(turn(90)), written(turn(0))}, "VEC4", 5126); // 5
	maker.Add(std::vector<vec3>{{0, 0, 0}, {0, 0, 4}, {0, 0, 8}}, "VEC3", 5126);                       // 6
	maker.Set("scenes", R"([{"nodes": [0]}])");
	maker.Set("nodes", R"([{"name": "Armature", "children": [1, 3]},
		{"name": "Lower", "children": [2]}, {"name": "Upper", "translation": [0, 1, 0]},
		{"name": "Sleeve", "mesh": 0, "skin": 0, "translation": [5, 5, 5]}])");
	maker.Set("meshes", R"([{"name": "Sleeve", "primitives": [
		{"attributes": {"POSITION": 0, "JOINTS_0": 1, "WEIGHTS_0": 2}}]}])");
	maker.Set("skins", R"([{"joints": [1, 2], "inverseBindMatrices": 3}])");
	maker.Set("animations", R"([{"name": "Wave", "samplers": [{"input": 4, "output": 5},
		{"input": 4, "output": 6, "interpolation": "STEP"}], "channels": [
		{"sampler": 0, "target": {"node": 2, "path": "rotation"}},
		{"sampler": 1, "target": {"node": 1, "path": "translation"}}]}])");
	return maker;
}

} // namespace Tests
