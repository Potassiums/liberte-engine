#pragma once
// How a glTF file is read. Only for Gltf.cpp and GltfScene.cpp.
#include "Engine/Animation/Animation.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Json.h"
#include "Engine/Core/Log.h"

#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <set>

namespace Engine::Gltf
{

using Bytes = std::vector<std::byte>;

// More would not fit into the 32 bits of an index, and a file that claims more is broken.
inline constexpr int64_t MostElements = int64_t{1} << 31;

struct Container
{
	Json Document;
	Bytes Binary;        // Of a .glb.
	bool IsText = false; // Whether somebody could go to a line of it.
};

// Names in the editor are one line of text.
std::string OneLine(std::string name);

// Reads one document. The first mistake that is found is remembered and everything after it returns something empty, so
// that not every line has to ask; whoever starts something asks at its end.
class GltfFile : public AssetFile
{
public:
	GltfFile(std::filesystem::path path, AssetId id, Container content)
		: m_Path(std::move(path)),
		  m_Id(id),
		  m_Document(std::move(content.Document)),
		  m_Binary(std::move(content.Binary)),
		  m_IsText(content.IsText)
	{
	}

	Result<void> Check();
	std::vector<AssetPart> Parts() const override;
	Result<std::shared_ptr<const void>> Read(const AssetPart* part) override;

private:
	// --- the document ---
	void Fail(const Json& at, std::string message)
	{
		if (!m_Error)
			m_Error = m_IsText ? at.ErrorHere(std::move(message), PathToUtf8(m_Path))
							   : Error{std::move(message), PathToUtf8(m_Path)};
	}
	const Json& Member(const Json& object, const char* name) const
	{
		static const Json s_Null;
		const Json* member = object.Find(name);
		return member ? *member : s_Null;
	}
	// Checks what it finds; the default if there is nothing.
	int64_t Integer(const Json& object, const char* name, int64_t otherwise, int64_t most = MostElements);
	float Real(const Json& object, const char* name, float otherwise);
	bool Bool(const Json& object, const char* name, bool otherwise);
	std::string Text(const Json& object, const char* name);
	template <int N>
	glm::vec<N, float> Vector(const Json& object, const char* name, glm::vec<N, float> otherwise);
	// The elements of a list such as "meshes".
	const Json::Array& List(const Json& object, const char* name);
	// The element that a member such as "mesh": 3 names. Null if there is no such member.
	const Json* Follow(const Json& object, const char* name, const char* list);
	const Json* At(const Json& from, int64_t index, const char* list);
	const Json& Extension(const Json& object, const char* name) const
	{
		return Member(Member(object, "extensions"), name);
	}

	// --- names of the parts ---
	void NameAll(const char* list, const char* kind);
	AssetId IdOf(const char* list, const char* kind, int64_t index) const;

	// --- buffers ---
	std::span<const std::byte> Buffer(const Json& from, int64_t index);
	Result<Bytes> LoadUri(const std::string& uri);
	std::span<const std::byte> View(const Json& from, int64_t index, int64_t* stride = nullptr);
	struct Elements
	{
		std::vector<float> Values;
		int Components = 0;
		size_t Count = 0;
	};
	Elements ReadFloats(const Json& from, int64_t accessor);
	std::vector<uint32_t> ReadIndices(const Json& from, int64_t accessor);
	template <class T>
	std::vector<T> Attribute(const Json& attributes, const char* name, size_t vertices, int components);

	// --- the parts ---
	std::shared_ptr<const Mesh> ReadMesh(const Json& json, const std::string& name);
	std::vector<uint32_t> ReadTriangles(const Json& primitive, size_t vertices);
	std::shared_ptr<const Material> ReadMaterial(const Json& json, const std::string& name);
	std::shared_ptr<const Texture> ReadTexture(const Json& json);

	// --- the scene and what moves in it: GltfScene.cpp ---
	struct Node
	{
		int64_t Index = 0; // In the file.
		int Parent = -1;   // In the tree; comes before its children.
		int Joint = -1;    // In the skeleton.
		std::string Name;
		Placement Place;
	};
	// All of the scene, once it was read without a mistake; else what there is of it.
	const std::vector<Node>& Tree();
	void ReadNodes(const Json& from, int64_t index, int parent, std::set<int64_t>& seen);
	Placement ReadPlace(const Json& node);
	void FindJoints();
	const Node* FindNode(int64_t index); // Null: it is not in the scene.
	bool HasSkeleton() const;
	AssetId SkeletonId() const { return PartId(m_Id, Skeleton::s_AssetKind, Skeleton::s_AssetKind); }
	std::shared_ptr<const Model> ReadModel();
	void ReadLight(const Json& node, ModelNode& out);
	void ReadCamera(const Json& node, ModelNode& out);
	std::shared_ptr<const Skeleton> ReadSkeleton();
	std::shared_ptr<const Animation> ReadAnimation(const Json& json, const std::string& name);
	template <class T, class Convert>
	AnimationChannel<T> ReadChannel(const Json& sampler, Convert&& convert);
	// Which skin a mesh is bound to; null: none.
	const Json* FindSkin(int64_t mesh, const std::string& name);
	void ReadSkinJoints(const Json& skin, Mesh& mesh);
	std::vector<VertexSkin> ReadWeights(const Json& attributes, size_t vertices, size_t joints);

	std::filesystem::path m_Path;
	AssetId m_Id;
	Json m_Document;
	Bytes m_Binary;
	bool m_IsText;
	std::map<int64_t, Bytes> m_Buffers;
	std::map<std::string, std::vector<std::string>> m_Names; // By list.
	std::optional<std::vector<Node>> m_Tree;
	std::vector<std::string> m_Joints; // Their names, each once.
	std::optional<Error> m_Error;
};

template <int N>
glm::vec<N, float> GltfFile::Vector(const Json& object, const char* name, glm::vec<N, float> otherwise)
{
	const Json& value = Member(object, name);
	if (value.IsNull())
		return otherwise;
	glm::vec<N, float> out(0.0f);
	bool isGood = value.IsArray() && value.AsArray().size() == static_cast<size_t>(N);
	for (int i = 0; isGood && i < N; i++)
	{
		const Json& number = value.AsArray()[static_cast<size_t>(i)];
		out[i] = number.IsNumber() ? static_cast<float>(number.AsReal()) : INFINITY;
		isGood = std::isfinite(out[i]);
	}
	if (!isGood)
		Fail(value, std::format("\"{}\" has to be a list of {} numbers", name, N));
	return isGood ? out : otherwise;
}

template <class T>
std::vector<T> GltfFile::Attribute(const Json& attributes, const char* name, size_t vertices, int components)
{
	const int64_t index = Integer(attributes, name, -1);
	if (index < 0 || m_Error)
		return {};
	const Elements elements = ReadFloats(Member(attributes, name), index);
	if (!m_Error && (elements.Components != components || elements.Count != vertices))
		Fail(Member(attributes, name), std::format("{} has {} elements of {} numbers; it has to have {} of {}", name,
										   elements.Count, elements.Components, vertices, components));
	if (m_Error)
		return {};
	std::vector<T> out(vertices);
	if (vertices > 0)
		std::memcpy(static_cast<void*>(out.data()), elements.Values.data(), vertices * sizeof(T));
	return out;
}

} // namespace Engine::Gltf
