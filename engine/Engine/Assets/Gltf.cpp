#include "Engine/Assets/Gltf.h"

#include "Engine/Assets/GltfFile.h"
#include "Engine/Core/Base64.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <array>

namespace Engine::Gltf
{
namespace
{

constexpr std::array KnownExtensions = {"KHR_lights_punctual", "KHR_materials_emissive_strength", "KHR_materials_unlit",
	"KHR_mesh_quantization", "KHR_texture_transform"};

// "Stone%20wall.png"
std::string DecodePercent(std::string_view uri)
{
	const auto digit = [](char c)
	{
		return c >= '0' && c <= '9'   ? c - '0'
			   : c >= 'a' && c <= 'f' ? c - 'a' + 10
			   : c >= 'A' && c <= 'F' ? c - 'A' + 10
									  : -1;
	};
	std::string out;
	for (size_t i = 0; i < uri.size(); i++)
		if (uri[i] == '%' && i + 2 < uri.size() && digit(uri[i + 1]) >= 0 && digit(uri[i + 2]) >= 0)
		{
			out.push_back(static_cast<char>(digit(uri[i + 1]) * 16 + digit(uri[i + 2])));
			i += 2;
		}
		else
			out.push_back(uri[i]);
	return out;
}

Result<Container> ReadContainer(const std::filesystem::path& path)
{
	Result<Bytes> bytes = ReadFile(path);
	if (!bytes)
		return bytes.GetError();
	const std::string file = PathToUtf8(path);
	const auto number = [&](size_t at)
	{
		uint32_t value = 0;
		std::memcpy(&value, bytes->data() + at, 4);
		return value;
	};
	if (bytes->size() < 12 || std::memcmp(bytes->data(), "glTF", 4) != 0)
	{
		const char* text = reinterpret_cast<const char*>(bytes->data());
		Result<Json> json = ReadJson({text, bytes->size()}, file);
		if (!json)
			return json.GetError();
		return Container{json.Take(), {}, true};
	}
	if (number(4) != 2)
		return Error{std::format("is glTF of version {}; only version 2 is supported", number(4)), file};
	std::optional<Json> document;
	Bytes binary;
	for (size_t at = 12; bytes->size() - at >= 8;)
	{
		const size_t length = number(at);
		const uint32_t kind = number(at + 4);
		at += 8;
		if (length > bytes->size() - at)
			return Error{"is cut short", file};
		if (kind == 0x4e4f534a && !document) // "JSON"
		{
			const char* text = reinterpret_cast<const char*>(bytes->data() + at);
			Result<Json> json = ReadJson({text, length});
			if (!json)
				return Error{"its JSON part is damaged: " + json.GetError().Message, file};
			document = json.Take();
		}
		else if (kind == 0x004e4942 && binary.empty()) // "BIN"
			binary.assign(bytes->begin() + static_cast<std::ptrdiff_t>(at),
				bytes->begin() + static_cast<std::ptrdiff_t>(at + length));
		at += std::min((length + 3) / 4 * 4, bytes->size() - at);
	}
	if (!document)
		return Error{"is cut short: it has no JSON part", file};
	return Container{std::move(*document), std::move(binary), false};
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------

int64_t GltfFile::Integer(const Json& object, const char* name, int64_t otherwise, int64_t most)
{
	const Json& value = Member(object, name);
	if (value.IsNull())
		return otherwise;
	// Some programs write 3.0.
	const bool isWhole =
		value.IsNumber() && std::abs(value.AsReal()) < 1e15 && value.AsReal() == std::floor(value.AsReal());
	const int64_t number = isWhole ? static_cast<int64_t>(value.AsReal()) : -1;
	if (number < 0 || number > most)
	{
		Fail(value,
			std::format("\"{}\" has to be a whole number from 0 to {}, not {}", name, most, value.DescribeValue()));
		return otherwise;
	}
	return number;
}

float GltfFile::Real(const Json& object, const char* name, float otherwise)
{
	const Json& value = Member(object, name);
	if (value.IsNull())
		return otherwise;
	if (!value.IsNumber() || !std::isfinite(static_cast<float>(value.AsReal())))
	{
		Fail(value, std::format("\"{}\" has to be a number, not {}", name, value.DescribeValue()));
		return otherwise;
	}
	return static_cast<float>(value.AsReal());
}

bool GltfFile::Bool(const Json& object, const char* name, bool otherwise)
{
	const Json& value = Member(object, name);
	if (!value.IsNull() && !value.IsBool())
		Fail(value, std::format("\"{}\" has to be true or false, not {}", name, value.DescribeValue()));
	return value.IsBool() ? value.AsBool() : otherwise;
}

std::string GltfFile::Text(const Json& object, const char* name)
{
	const Json& value = Member(object, name);
	if (!value.IsNull() && !value.IsString())
		Fail(value, std::format("\"{}\" has to be a text, not {}", name, value.DescribeValue()));
	return value.IsString() ? value.AsString() : std::string();
}

const Json::Array& GltfFile::List(const Json& object, const char* name)
{
	static const Json::Array s_Empty;
	const Json& value = Member(object, name);
	if (!value.IsNull() && !value.IsArray())
		Fail(value, std::format("\"{}\" has to be a list, not {}", name, value.DescribeValue()));
	return value.IsArray() ? value.AsArray() : s_Empty;
}

const Json* GltfFile::At(const Json& from, int64_t index, const char* list)
{
	const Json::Array& elements = List(m_Document, list);
	if (index < 0 || static_cast<size_t>(index) >= elements.size())
	{
		Fail(from, std::format("there is no {}[{}]: the file has {}", list, index, elements.size()));
		return nullptr;
	}
	return &elements[static_cast<size_t>(index)];
}

const Json* GltfFile::Follow(const Json& object, const char* name, const char* list)
{
	const int64_t index = Integer(object, name, -1);
	return index < 0 ? nullptr : At(Member(object, name), index, list);
}

// ---------------------------------------------------------------------------------------------------------------------

Result<void> GltfFile::Check()
{
	if (!m_Document.IsObject())
		Fail(m_Document, "this is no glTF: it has to be an object");
	else if (const std::string version = Text(Member(m_Document, "asset"), "version"); !version.starts_with("2"))
		Fail(m_Document, version.empty() ? "this is no glTF: \"asset\" with a \"version\" is missing"
										 : std::format("is glTF of version {}; only version 2 is supported", version));
	for (const Json& extension : List(m_Document, "extensionsRequired"))
		if (!extension.IsString() || std::ranges::find(KnownExtensions, extension.AsString()) == KnownExtensions.end())
		{
			const std::string name = extension.IsString() ? extension.AsString() : extension.DescribeValue();
			const bool isPacked = name == "KHR_draco_mesh_compression" || name == "EXT_meshopt_compression";
			const bool isPicture = name == "KHR_texture_basisu" || name == "EXT_texture_webp";
			Fail(extension, std::format("needs the extension {}, which is not supported.{}", name,
								isPacked    ? " Export it without compressing the meshes"
								: isPicture ? " Export it with PNG or JPEG textures"
											: ""));
		}
	NameAll("textures", Texture::s_AssetKind);
	NameAll("materials", Material::s_AssetKind);
	NameAll("meshes", Mesh::s_AssetKind);
	NameAll("animations", Animation::s_AssetKind);
	if (m_Error)
		return *m_Error;
	return {};
}

std::string OneLine(std::string name)
{
	std::ranges::replace_if(name, [](char c) { return static_cast<unsigned char>(c) < 0x20; }, ' ');
	return name;
}

void GltfFile::NameAll(const char* list, const char* kind)
{
	std::vector<std::string>& names = m_Names[list];
	std::set<std::string> taken;
	for (const Json& element : List(m_Document, list))
	{
		std::string name = Text(element, "name");
		if (const int64_t source = Integer(element, "source", -1); name.empty() && list == std::string_view("textures"))
		{
			const Json::Array& images = List(m_Document, "images");
			if (source >= 0 && static_cast<size_t>(source) < images.size())
			{
				const Json& image = images[static_cast<size_t>(source)];
				name = Text(image, "name");
				if (const std::string uri = Text(image, "uri"); name.empty() && !uri.starts_with("data:"))
					name = PathToUtf8(PathFromUtf8(DecodePercent(uri)).stem());
			}
		}
		// The names go into ids, so one that comes twice gets a number by its order.
		if (name.empty())
			name = kind;
		name = OneLine(name);
		const std::string first = name;
		for (int number = 2; !taken.insert(name).second; number++)
			name = std::format("{} {}", first, number);
		names.push_back(name);
	}
}

AssetId GltfFile::IdOf(const char* list, const char* kind, int64_t index) const
{
	const std::vector<std::string>& names = m_Names.at(list);
	return index >= 0 && static_cast<size_t>(index) < names.size()
			   ? PartId(m_Id, kind, names[static_cast<size_t>(index)])
			   : AssetId();
}

namespace
{

struct PartList
{
	const char* Name;
	const char* Kind;
};
constexpr std::array PartLists = {PartList{"meshes", Mesh::s_AssetKind}, PartList{"materials", Material::s_AssetKind},
	PartList{"textures", Texture::s_AssetKind}, PartList{"animations", Animation::s_AssetKind}};

} // namespace

std::vector<AssetPart> GltfFile::Parts() const
{
	std::vector<AssetPart> parts;
	for (const PartList& list : PartLists)
		for (const std::string& name : m_Names.at(list.Name))
			parts.push_back({list.Kind, name});
	if (HasSkeleton())
		parts.push_back({Skeleton::s_AssetKind, Skeleton::s_AssetKind});
	return parts;
}

Result<std::shared_ptr<const void>> GltfFile::Read(const AssetPart* part)
{
	std::shared_ptr<const void> out;
	if (!part)
		out = ReadModel();
	else if (part->Kind == Skeleton::s_AssetKind)
		out = ReadSkeleton();
	else
	{
		const char* list = std::ranges::find(PartLists, part->Kind, &PartList::Kind)->Name;
		const std::vector<std::string>& names = m_Names[list];
		const auto found = std::ranges::find(names, part->Name);
		if (found == names.end())
			return Error{std::format("has no {} '{}'", part->Kind, part->Name), PathToUtf8(m_Path)};
		const Json& json = List(m_Document, list)[static_cast<size_t>(found - names.begin())];
		if (part->Kind == Mesh::s_AssetKind)
			out = ReadMesh(json, part->Name);
		else if (part->Kind == Material::s_AssetKind)
			out = ReadMaterial(json, part->Name);
		else if (part->Kind == Texture::s_AssetKind)
			out = ReadTexture(json);
		else
			out = ReadAnimation(json, part->Name);
	}
	if (m_Error)
	{
		const Error error = *m_Error;
		m_Error.reset();
		return error;
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------

Result<Bytes> GltfFile::LoadUri(const std::string& uri)
{
	if (uri.starts_with("data:"))
	{
		const size_t begin = uri.find(";base64,");
		if (begin == std::string::npos)
			return Error{"has data that is not base64"};
		std::optional<Bytes> bytes = DecodeBase64(std::string_view(uri).substr(begin + 8));
		if (!bytes)
			return Error{"has damaged base64 data"};
		return std::move(*bytes);
	}
	const std::filesystem::path relative = PathFromUtf8(DecodePercent(uri));
	if (relative.is_absolute() || relative.has_root_name() || uri.find("://") != std::string::npos)
		return Error{std::format("names '{}', which is no path from the file's own folder", uri)};
	Result<Bytes> bytes = ReadFile(m_Path.parent_path() / relative);
	if (!bytes)
		return Error{
			std::format("needs the file '{}' beside it, which {}", PathToUtf8(relative), bytes.GetError().Message)};
	return bytes;
}

std::span<const std::byte> GltfFile::Buffer(const Json& from, int64_t index)
{
	if (const auto found = m_Buffers.find(index); found != m_Buffers.end())
		return found->second;
	const Json* json = At(from, index, "buffers");
	if (!json)
		return {};
	const std::string uri = Text(*json, "uri");
	if (uri.empty())
		return index == 0 ? std::span<const std::byte>(m_Binary) : std::span<const std::byte>();
	Result<Bytes> bytes = LoadUri(uri);
	if (!bytes)
		Fail(*json, std::format("buffers[{}] {}", index, bytes.GetError().Message));
	return m_Buffers[index] = bytes ? bytes.Take() : Bytes();
}

std::span<const std::byte> GltfFile::View(const Json& from, int64_t index, int64_t* stride)
{
	const Json* json = At(from, index, "bufferViews");
	if (!json)
		return {};
	const std::span<const std::byte> buffer = Buffer(*json, Integer(*json, "buffer", 0));
	const size_t offset = static_cast<size_t>(Integer(*json, "byteOffset", 0, int64_t{1} << 40));
	const size_t length = static_cast<size_t>(Integer(*json, "byteLength", 0, int64_t{1} << 40));
	if (stride)
		*stride = Integer(*json, "byteStride", 0, 4096);
	if (m_Error)
		return {};
	if (offset > buffer.size() || length > buffer.size() - offset)
	{
		Fail(*json,
			std::format("bufferViews[{}] reaches beyond the end of its buffer ({} bytes)", index, buffer.size()));
		return {};
	}
	return buffer.subspan(offset, length);
}

namespace
{

struct NumberKind
{
	int64_t Code;
	size_t Size;
	float Most; // Of a normalized number.
};
constexpr std::array NumberKinds = {NumberKind{5120, 1, 127}, NumberKind{5121, 1, 255}, NumberKind{5122, 2, 32767},
	NumberKind{5123, 2, 65535}, NumberKind{5125, 4, 4294967295.0f}, NumberKind{5126, 4, 1}};

float LoadNumber(int64_t code, const std::byte* at)
{
	const auto load = [&]<class T>(T number)
	{
		std::memcpy(&number, at, sizeof(T));
		return static_cast<float>(number);
	};
	switch (code)
	{
	case 5120:
		return load(int8_t{});
	case 5121:
		return load(uint8_t{});
	case 5122:
		return load(int16_t{});
	case 5123:
		return load(uint16_t{});
	case 5125:
		return load(uint32_t{});
	default:
		return load(float{});
	}
}

} // namespace

GltfFile::Elements GltfFile::ReadFloats(const Json& from, int64_t index)
{
	const Json* json = At(from, index, "accessors");
	if (!json)
		return {};
	const std::string shape = Text(*json, "type");
	const int64_t code = Integer(*json, "componentType", 0);
	const size_t count = static_cast<size_t>(Integer(*json, "count", 0));
	const bool isNormalized = Bool(*json, "normalized", false);
	const auto kind = std::ranges::find(NumberKinds, code, &NumberKind::Code);
	const int components = shape == "SCALAR" ? 1
						   : shape == "VEC2" ? 2
						   : shape == "VEC3" ? 3
						   : shape == "VEC4" ? 4
						   : shape == "MAT4" ? 16
											 : 0;
	if (kind == NumberKinds.end() || components == 0)
		Fail(*json, std::format("accessors[{}] has a type that does not belong here: {} of {}", index,
						shape.empty() ? "?" : shape, code));
	if (m_Error)
		return {};

	const size_t size = kind->Size * static_cast<size_t>(components);
	Elements out{{}, components, count};
	const auto convert = [&](const std::byte* at, float* values)
	{
		for (int i = 0; i < components; i++)
		{
			const float number = LoadNumber(code, at + static_cast<size_t>(i) * kind->Size);
			values[i] = isNormalized ? std::max(number / kind->Most, -1.0f) : number;
		}
	};
	const auto read = [&](const Json& place, const char* what, size_t elements, size_t elementSize, auto&& each)
	{
		int64_t stride = 0;
		const std::span<const std::byte> bytes = View(place, Integer(place, "bufferView", -1), &stride);
		const size_t offset = static_cast<size_t>(Integer(place, "byteOffset", 0, int64_t{1} << 40));
		const size_t step = stride > 0 ? static_cast<size_t>(stride) : elementSize;
		if (m_Error)
			return;
		if (elements > 0 && (offset > bytes.size() || bytes.size() - offset < elementSize ||
								(bytes.size() - offset - elementSize) / step < elements - 1))
			return Fail(
				place, std::format("{} of accessors[{}] reach beyond the end of their buffer view", what, index));
		for (size_t i = 0; i < elements; i++)
			each(i, bytes.data() + offset + i * step);
	};
	// The memory is only taken once it is known that the file has as much to fill it with.
	if (!Member(*json, "bufferView").IsNull())
		read(*json, "the elements", count, size,
			[&](size_t i, const std::byte* at)
			{
				if (i == 0)
					out.Values.resize(count * static_cast<size_t>(components));
				convert(at, &out.Values[i * static_cast<size_t>(components)]);
			});
	else if (count > 50'000'000)
		Fail(*json, std::format("accessors[{}] has {} elements but no data", index, count));
	else
		out.Values.resize(count * static_cast<size_t>(components));

	if (const Json& sparse = Member(*json, "sparse"); !sparse.IsNull() && !m_Error)
	{
		const size_t changed = static_cast<size_t>(Integer(sparse, "count", 0));
		const Json &places = Member(sparse, "indices"), &values = Member(sparse, "values");
		const int64_t placeCode = Integer(places, "componentType", 0);
		const auto placeKind = std::ranges::find(NumberKinds, placeCode, &NumberKind::Code);
		if (placeKind == NumberKinds.end() || placeCode == 5126 || changed > count)
			Fail(sparse, std::format("accessors[{}].sparse makes no sense", index));
		else
		{
			std::vector<size_t> at;
			read(places, "the sparse indices", changed, placeKind->Size,
				[&](size_t, const std::byte* bytes)
				{
					uint32_t place = 0;
					std::memcpy(&place, bytes, placeKind->Size);
					at.push_back(place);
				});
			if (std::ranges::any_of(at, [&](size_t place) { return place >= count; }))
				Fail(sparse, std::format("accessors[{}].sparse changes elements that do not exist", index));
			if (!m_Error)
				read(values, "the sparse values", changed, size, [&](size_t i, const std::byte* bytes)
					{ convert(bytes, &out.Values[at[i] * static_cast<size_t>(components)]); });
		}
	}
	if (!m_Error && !std::ranges::all_of(out.Values, [](float number) { return std::isfinite(number); }))
		Fail(*json, std::format("accessors[{}] has numbers that are none (infinite or NaN)", index));
	return m_Error ? Elements() : std::move(out);
}

std::vector<uint32_t> GltfFile::ReadIndices(const Json& from, int64_t index)
{
	// Not through ReadFloats: a float cannot hold every large whole number.
	const Json* json = At(from, index, "accessors");
	if (!json)
		return {};
	const int64_t code = Integer(*json, "componentType", 0);
	const size_t count = static_cast<size_t>(Integer(*json, "count", 0));
	const size_t size = code == 5121 ? 1 : code == 5123 ? 2 : code == 5125 ? 4 : 0;
	if (size == 0 || Text(*json, "type") != "SCALAR" || Member(*json, "bufferView").IsNull())
		Fail(*json, std::format("accessors[{}] cannot be used for indices", index));
	const std::span<const std::byte> bytes =
		m_Error ? std::span<const std::byte>() : View(*json, Integer(*json, "bufferView", 0));
	const size_t offset = static_cast<size_t>(Integer(*json, "byteOffset", 0, int64_t{1} << 40));
	if (!m_Error && (offset > bytes.size() || (bytes.size() - offset) / size < count))
		Fail(*json, std::format("the elements of accessors[{}] reach beyond the end of their buffer view", index));
	if (m_Error)
		return {};
	std::vector<uint32_t> out(count);
	for (size_t i = 0; i < count; i++)
		std::memcpy(&out[i], bytes.data() + offset + i * size, size);
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------

std::vector<uint32_t> GltfFile::ReadTriangles(const Json& primitive, size_t vertices)
{
	std::vector<uint32_t> indices;
	if (const int64_t accessor = Integer(primitive, "indices", -1); accessor >= 0)
		indices = ReadIndices(Member(primitive, "indices"), accessor);
	else
		for (size_t i = 0; i < vertices; i++)
			indices.push_back(static_cast<uint32_t>(i));
	for (const uint32_t index : indices)
		if (index >= vertices)
		{
			Fail(primitive, std::format("a triangle uses vertex {} of {}", index, vertices));
			return {};
		}

	const int64_t mode = Integer(primitive, "mode", 4);
	std::vector<uint32_t> out;
	if (mode == 4)
	{
		out = std::move(indices);
		out.resize(out.size() / 3 * 3);
	}
	else if (mode == 5) // A strip: every other triangle is turned around.
		for (size_t i = 2; i < indices.size(); i++)
			out.insert(out.end(), {indices[i - 2], indices[i % 2 ? i : i - 1], indices[i % 2 ? i - 1 : i]});
	else if (mode == 6) // A fan.
		for (size_t i = 2; i < indices.size(); i++)
			out.insert(out.end(), {indices[0], indices[i - 1], indices[i]});
	return out;
}

std::shared_ptr<const Mesh> GltfFile::ReadMesh(const Json& json, const std::string& name)
{
	auto mesh = std::make_shared<Mesh>();
	const Json* skin = FindSkin(&json - List(m_Document, "meshes").data(), name);
	if (skin)
		ReadSkinJoints(*skin, *mesh);
	for (const Json& primitive : List(json, "primitives"))
	{
		const Json& attributes = Member(primitive, "attributes");
		const int64_t positions = Integer(attributes, "POSITION", -1);
		if (const int64_t mode = Integer(primitive, "mode", 4); mode < 4 || positions < 0)
		{
			Log::Warning("Assets", "{}: a part of the mesh '{}' is left out: it has no triangles",
				PathToUtf8(m_Path.filename()), name);
			continue;
		}
		const Json* accessor = At(attributes, positions, "accessors");
		const size_t vertices = accessor ? static_cast<size_t>(Integer(*accessor, "count", 0)) : 0;
		// Each part by itself: which of the lists there are may differ from one to the next.
		Mesh part;
		part.Positions = Attribute<vec3>(attributes, "POSITION", vertices, 3);
		part.Normals = Attribute<vec3>(attributes, "NORMAL", vertices, 3);
		part.Tangents = Attribute<vec4>(attributes, "TANGENT", vertices, 4);
		part.Uvs = Attribute<vec2>(attributes, "TEXCOORD_0", vertices, 2);
		part.SecondUvs = Attribute<vec2>(attributes, "TEXCOORD_1", vertices, 2);
		if (const int64_t colors = Integer(attributes, "COLOR_0", -1); colors >= 0 && !m_Error)
		{
			const Elements elements = ReadFloats(Member(attributes, "COLOR_0"), colors);
			if (!m_Error && (elements.Count != vertices || elements.Components < 3))
				Fail(attributes, "COLOR_0 has to have three or four numbers for each vertex");
			for (size_t i = 0; !m_Error && i < vertices; i++)
			{
				uint32_t color = elements.Components == 3 ? 0xff000000 : 0;
				for (int channel = 0; channel < elements.Components; channel++)
				{
					const float value =
						elements.Values[i * static_cast<size_t>(elements.Components) + static_cast<size_t>(channel)];
					color |= static_cast<uint32_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255)) << channel * 8;
				}
				part.Colors.push_back(color);
			}
		}
		if (skin && !m_Error)
			part.Skin = ReadWeights(attributes, vertices, mesh->SkinJoints.size());
		part.Indices = ReadTriangles(primitive, vertices);
		if (m_Error)
			return {};
		for (vec3& normal : part.Normals)
		{
			const float length = glm::length(normal);
			normal = length > 0 ? normal / length : vec3(0, 1, 0);
		}
		for (vec4& tangent : part.Tangents)
		{
			const float length = glm::length(vec3(tangent));
			tangent = vec4(length > 0 ? vec3(tangent) / length : vec3(1, 0, 0), tangent.w < 0 ? -1.0f : 1.0f);
		}
		const int64_t material = Integer(primitive, "material", -1);
		if (material >= 0 && !At(primitive, material, "materials"))
			return {};
		part.Parts.push_back(
			{0, static_cast<uint32_t>(part.Indices.size()), IdOf("materials", Material::s_AssetKind, material), {}});
		part.Complete();

		const uint32_t firstVertex = static_cast<uint32_t>(mesh->Positions.size());
		part.Parts[0].FirstIndex = static_cast<uint32_t>(mesh->Indices.size());
		const auto append = [](auto& to, const auto& from) { to.insert(to.end(), from.begin(), from.end()); };
		append(mesh->Positions, part.Positions);
		append(mesh->Normals, part.Normals);
		append(mesh->Tangents, part.Tangents);
		append(mesh->Uvs, part.Uvs);
		append(mesh->SecondUvs, part.SecondUvs);
		append(mesh->Colors, part.Colors);
		append(mesh->Skin, part.Skin);
		for (const uint32_t index : part.Indices)
			mesh->Indices.push_back(firstVertex + index);
		mesh->Box.Add(part.Box);
		mesh->Parts.push_back(part.Parts[0]);
	}
	MeasureSkin(*mesh);
	return mesh;
}

std::shared_ptr<const Material> GltfFile::ReadMaterial(const Json& json, const std::string& name)
{
	auto material = std::make_shared<Material>();
	const Json& surface = Member(json, "pbrMetallicRoughness");
	std::optional<std::array<vec2, 2>> placed; // The transform of the first texture, for all of them.
	const auto texture = [&](const Json& object, const char* member, bool mayUseSecondUv) -> AssetId
	{
		const Json& use = Member(object, member);
		if (!Follow(use, "index", "textures"))
			return {};
		const Json& transform = Extension(use, "KHR_texture_transform");
		const int64_t uv = Integer(transform, "texCoord", Integer(use, "texCoord", 0));
		const std::array<vec2, 2> place = {
			Vector<2>(transform, "scale", vec2(1)), Vector<2>(transform, "offset", vec2(0))};
		const float turn = glm::degrees(Real(transform, "rotation", 0));
		if (!placed)
		{
			placed = place;
			material->Tiling = place[0];
			material->Offset = place[1];
			material->Turn = turn;
		}
		else if (*placed != place || material->Turn != turn)
			Log::Warning("Assets",
				"{}: the textures of the material '{}' are placed differently; all get the place of "
				"the first",
				PathToUtf8(m_Path.filename()), name);
		if (uv > (mayUseSecondUv ? 1 : 0))
			Log::Warning("Assets",
				"{}: \"{}\" of the material '{}' uses texture coordinates {}, which is not supported "
				"for it; it gets the first",
				PathToUtf8(m_Path.filename()), member, name, uv);
		material->OcclusionOnSecondUv = material->OcclusionOnSecondUv || (mayUseSecondUv && uv == 1);
		return IdOf("textures", Texture::s_AssetKind, Integer(use, "index", -1));
	};

	material->Color = glm::clamp(Vector<4>(surface, "baseColorFactor", vec4(1)), 0.0f, 1.0f);
	material->ColorTexture = texture(surface, "baseColorTexture", false);
	material->Metalness = std::clamp(Real(surface, "metallicFactor", 1), 0.0f, 1.0f);
	material->Roughness = std::clamp(Real(surface, "roughnessFactor", 1), 0.0f, 1.0f);
	material->MetalRoughTexture = texture(surface, "metallicRoughnessTexture", false);
	material->NormalTexture = texture(json, "normalTexture", false);
	material->NormalStrength = std::clamp(Real(Member(json, "normalTexture"), "scale", 1), 0.0f, 10.0f);
	material->OcclusionTexture = texture(json, "occlusionTexture", true);
	material->OcclusionStrength = std::clamp(Real(Member(json, "occlusionTexture"), "strength", 1), 0.0f, 1.0f);
	material->Emission = glm::max(Vector<3>(json, "emissiveFactor", vec3(0)), vec3(0));
	material->EmissionTexture = texture(json, "emissiveTexture", false);
	material->EmissionStrength =
		std::max(Real(Extension(json, "KHR_materials_emissive_strength"), "emissiveStrength", 1), 0.0f);

	const std::string mode = Text(json, "alphaMode");
	if (mode != "" && mode != "OPAQUE" && mode != "MASK" && mode != "BLEND")
		Fail(json, std::format("\"alphaMode\" has to be OPAQUE, MASK or BLEND, not {}", mode));
	material->Mode = mode == "MASK"    ? MaterialMode::Cutout
					 : mode == "BLEND" ? MaterialMode::Transparent
									   : MaterialMode::Opaque;
	material->CutoutLevel = std::clamp(Real(json, "alphaCutoff", 0.5f), 0.0f, 1.0f);
	material->IsTwoSided = Bool(json, "doubleSided", false);
	material->IsUnlit = Extension(json, "KHR_materials_unlit").IsObject();
	return material;
}

std::shared_ptr<const Texture> GltfFile::ReadTexture(const Json& json)
{
	auto texture = std::make_shared<Texture>();
	const Json* image = Follow(json, "source", "images");
	if (!image)
	{
		Fail(json, "the texture has no picture that is PNG or JPEG");
		return {};
	}
	const int64_t view = Integer(*image, "bufferView", -1);
	Bytes loaded;
	std::span<const std::byte> bytes;
	if (view >= 0)
		bytes = View(*image, view);
	else if (Result<Bytes> file = LoadUri(Text(*image, "uri")); file)
		bytes = loaded = file.Take();
	else
		Fail(*image, "a picture " + file.GetError().Message);
	if (m_Error)
		return {};
	Result<Image> picture = DecodeImage(bytes);
	if (!picture)
	{
		const std::string uri = Text(*image, "uri");
		Fail(*image,
			std::format("the picture '{}' cannot be read: {}",
				uri.empty() || uri.starts_with("data:") ? Text(*image, "name") : uri, picture.GetError().Message));
		return {};
	}
	texture->Picture = picture.Take();

	if (const Json* sampler = Follow(json, "sampler", "samplers"))
	{
		const auto wrap = [&](const char* member)
		{
			const int64_t code = Integer(*sampler, member, 10497);
			return code == 33071 ? TextureWrap::Clamp : code == 33648 ? TextureWrap::Mirror : TextureWrap::Repeat;
		};
		texture->Settings.WrapU = wrap("wrapS");
		texture->Settings.WrapV = wrap("wrapT");
		if (Integer(*sampler, "magFilter", 9729) == 9728)
			texture->Settings.Filter = TextureFilter::Pixelated;
	}
	return texture;
}

// ---------------------------------------------------------------------------------------------------------------------

static Result<std::vector<std::string>> ListCompanions(const std::filesystem::path& path)
{
	const Result<Container> content = ReadContainer(path);
	if (!content)
		return content.GetError();
	std::vector<std::string> files;
	for (const char* list : {"buffers", "images"})
		if (const Json* elements = content->Document.Find(list); elements && elements->IsArray())
			for (const Json& element : elements->AsArray())
				if (const Json* uri = element.Find("uri");
					uri && uri->IsString() && !uri->AsString().starts_with("data:"))
					files.push_back(DecodePercent(uri->AsString()));
	return files;
}

} // namespace Engine::Gltf

namespace Engine
{

AssetImporter MakeGltfImporter()
{
	using namespace Gltf;
	return {.Kind = Model::s_AssetKind,
		.Extensions = {".gltf", ".glb"},
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{
			Result<Container> content = ReadContainer(source.Path);
			if (!content)
				return content.GetError();
			auto file = std::make_unique<GltfFile>(source.Path, source.Id, content.Take());
			if (const Result<void> good = file->Check(); !good)
				return good.GetError();
			return std::unique_ptr<AssetFile>(std::move(file));
		},
		.ListCompanions = ListCompanions};
}

} // namespace Engine
