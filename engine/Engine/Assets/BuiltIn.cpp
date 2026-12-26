#include "Engine/Assets/BuiltIn.h"

#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Interface/Font.h"
#include "Engine/Math/Color.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

#include "Embedded/InterRegular.h"
#include "Embedded/InterSemiBold.h"

namespace Engine
{
namespace
{

constexpr float TwoPi = 6.28318531f;

// A net of `columns` times `rows` squares whose points and normals come from a function of u and v.
template <class Place>
void AddNet(Mesh& mesh, uint32_t columns, uint32_t rows, Place place)
{
	const uint32_t first = static_cast<uint32_t>(mesh.Positions.size());
	for (uint32_t row = 0; row <= rows; row++)
		for (uint32_t column = 0; column <= columns; column++)
		{
			const vec2 uv(float(column) / float(columns), float(row) / float(rows));
			const auto [position, normal] = place(uv);
			mesh.Positions.push_back(position);
			mesh.Normals.push_back(normal);
			mesh.Uvs.push_back(uv);
		}
	for (uint32_t row = 0; row < rows; row++)
		for (uint32_t column = 0; column < columns; column++)
		{
			const uint32_t corner = first + row * (columns + 1) + column, below = corner + columns + 1;
			for (const uint32_t index : {corner, below, below + 1, corner, below + 1, corner + 1})
				mesh.Indices.push_back(index);
		}
}

using Point = std::pair<vec3, vec3>; // Position and normal.

// A square of a metre, u to the right and v down when seen from where the normal points.
void AddSquare(Mesh& mesh, vec3 center, vec3 right, vec3 up)
{
	const vec3 normal = glm::cross(right, up);
	AddNet(mesh, 1, 1, [&](vec2 uv) { return Point(center + right * (uv.x - 0.5f) + up * (0.5f - uv.y), normal); });
}

// Lies flat and closes a cylinder or cone.
void AddDisk(Mesh& mesh, float height, float side, uint32_t corners)
{
	const uint32_t first = static_cast<uint32_t>(mesh.Positions.size());
	for (uint32_t i = 0; i < corners; i++)
	{
		const float angle = TwoPi * float(i) / float(corners);
		const vec2 at(std::cos(angle), std::sin(angle));
		mesh.Positions.push_back({at.x * 0.5f, height, at.y * 0.5f});
		mesh.Normals.push_back({0, side, 0});
		mesh.Uvs.push_back({at.x * 0.5f + 0.5f, at.y * side * 0.5f + 0.5f});
	}
	for (uint32_t i = 1; i + 1 < corners; i++)
		for (const uint32_t index : {0u, side > 0 ? i + 1 : i, side > 0 ? i : i + 1})
			mesh.Indices.push_back(first + index);
}

void AddSphere(Mesh& mesh)
{
	AddNet(mesh, 48, 24,
		[](vec2 uv)
		{
			const float around = uv.x * TwoPi, down = uv.y * TwoPi / 2;
			const vec3 normal(-std::sin(down) * std::cos(around), std::cos(down), std::sin(down) * std::sin(around));
			return Point(normal * 0.5f, normal);
		});
}

// Where a net narrows to a point, one of the two triangles of every square is only a line.
void RemoveLines(Mesh& mesh)
{
	std::vector<uint32_t> indices;
	for (size_t i = 0; i < mesh.Indices.size(); i += 3)
	{
		const vec3 a = mesh.Positions[mesh.Indices[i]], b = mesh.Positions[mesh.Indices[i + 1]],
				   c = mesh.Positions[mesh.Indices[i + 2]];
		if (glm::length(glm::cross(b - a, c - a)) > 1e-7f)
			indices.insert(indices.end(), {mesh.Indices[i], mesh.Indices[i + 1], mesh.Indices[i + 2]});
	}
	mesh.Indices = std::move(indices);
}

// The side of a cylinder, or of a cone if it narrows to nothing.
void AddRound(Mesh& mesh, float top)
{
	const float slope = 0.5f - top;
	AddNet(mesh, 48, 1,
		[&](vec2 uv)
		{
			const float around = uv.x * TwoPi;
			const vec3 out(-std::cos(around), 0, std::sin(around));
			const float radius = top + (0.5f - top) * uv.y;
			return Point(out * radius + vec3(0, 0.5f - uv.y, 0), glm::normalize(out + vec3(0, slope, 0)));
		});
}

// A metre: a plain field with a slightly lighter line each 25 cm and a clear one round it.
Texture MakeGrid()
{
	constexpr uint32_t Size = 1024;
	// How much of a pixel lies on the lines that are `each` pixels apart.
	const auto line = [](uint32_t at, uint32_t each, float half)
	{
		const float place = std::fmod(float(at) + 0.5f, float(each));
		return std::clamp(half + 0.5f - std::min(place, float(each) - place), 0.0f, 1.0f);
	};
	std::array<float, Size> quarter, whole;
	for (uint32_t i = 0; i < Size; i++)
	{
		quarter[i] = line(i, Size / 4, 3);
		whole[i] = line(i, Size, 10);
	}
	const vec3 levels = FromSrgb(vec3(0.4f, 0.48f, 1));
	Texture out;
	out.Picture = Image(Size, Size);
	for (uint32_t y = 0; y < Size; y++)
		for (uint32_t x = 0; x < Size; x++)
		{
			const float light = glm::mix(
				glm::mix(levels.x, levels.y, std::max(quarter[x], quarter[y])), levels.z, std::max(whole[x], whole[y]));
			uint8_t* pixel = out.Picture.At(x, y);
			std::fill_n(pixel, 3, static_cast<uint8_t>(std::lround(ToSrgb(vec3(light)).x * 255)));
			pixel[3] = 255;
		}
	return out;
}

class BuiltIn : public AssetFile
{
public:
	std::vector<AssetPart> Parts() const override
	{
		return {{"Mesh", "Cube"}, {"Mesh", "Sphere"}, {"Mesh", "Plane"}, {"Mesh", "Cylinder"}, {"Mesh", "Cone"},
			{"Material", "Default"}, {"Material", "Grid"}, {"Texture", "Grid"}, {"Font", "Inter"},
			{"Font", "Inter SemiBold"}};
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart* part) override
	{
		if (!part)
			return Error{"the engine's own assets are no asset themselves"};
		if (part->Kind == "Material")
		{
			auto material = std::make_shared<Material>();
			material->Color = vec4(0.6f, 0.6f, 0.6f, 1);
			if (part->Name == "Grid")
			{
				material->Color = vec4(0.34f, 0.34f, 0.34f, 1);
				material->Roughness = 0.85f;
				material->ColorTexture = PartId(s_BuiltInFile, "Texture", "Grid");
			}
			return std::shared_ptr<const void>(std::move(material));
		}
		if (part->Kind == "Texture")
			return std::shared_ptr<const void>(std::make_shared<Texture>(MakeGrid()));
		if (part->Kind == "Font")
		{
			std::span<const std::byte> bytes = std::as_bytes(std::span(Embedded::s_InterRegular));
			if (part->Name == "Inter SemiBold")
				bytes = std::as_bytes(std::span(Embedded::s_InterSemiBold));
			Result<Font> font = Font::Parse({bytes.begin(), bytes.end()});
			if (!font)
				return font.GetError();
			return std::shared_ptr<const void>(std::make_shared<const Font>(font.Take()));
		}
		auto mesh = std::make_shared<Mesh>();
		if (part->Name == "Cube")
		{
			const vec3 x(1, 0, 0), y(0, 1, 0), z(0, 0, 1);
			AddSquare(*mesh, z * 0.5f, x, y);
			AddSquare(*mesh, z * -0.5f, -x, y);
			AddSquare(*mesh, x * 0.5f, -z, y);
			AddSquare(*mesh, x * -0.5f, z, y);
			AddSquare(*mesh, y * 0.5f, x, -z);
			AddSquare(*mesh, y * -0.5f, x, z);
		}
		else if (part->Name == "Plane")
			AddSquare(*mesh, vec3(0), vec3(1, 0, 0), vec3(0, 0, -1));
		else if (part->Name == "Sphere")
			AddSphere(*mesh);
		else
		{
			const bool isCone = part->Name == "Cone";
			AddRound(*mesh, isCone ? 0.0f : 0.5f);
			AddDisk(*mesh, -0.5f, -1, 48);
			if (!isCone)
				AddDisk(*mesh, 0.5f, 1, 48);
		}
		RemoveLines(*mesh);
		mesh->Parts = {
			{0, static_cast<uint32_t>(mesh->Indices.size()), PartId(s_BuiltInFile, "Material", "Default"), {}}};
		mesh->Complete();
		return std::shared_ptr<const void>(std::move(mesh));
	}
};

} // namespace

std::unique_ptr<AssetFile> OpenBuiltIn()
{
	return std::make_unique<BuiltIn>();
}

} // namespace Engine
