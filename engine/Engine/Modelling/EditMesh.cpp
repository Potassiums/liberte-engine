#include "Engine/Modelling/EditMesh.h"

#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Mesh.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <unordered_map>

namespace Engine
{

uint32_t EditMesh::FreeGroup() const
{
	uint32_t free = 0;
	for (const EditTriangle& triangle : Triangles)
		free = std::max(free, triangle.Group + 1);
	return free;
}

uint32_t EditMesh::FreeSmooth() const
{
	uint32_t free = 1;
	for (const EditTriangle& triangle : Triangles)
		free = std::max(free, triangle.Smooth + 1);
	return free;
}

namespace
{

// The sum of the normals round each point for each smooth number there, each by the angle its triangle has there: so it
// does not matter how a face is cut into triangles.
class RoundNormals
{
public:
	RoundNormals(const EditMesh& mesh, std::span<const dvec3> normals)
	{
		for (size_t i = 0; i < mesh.Triangles.size(); i++)
		{
			const EditTriangle& triangle = mesh.Triangles[i];
			if (triangle.Smooth == 0 || normals[i] == dvec3(0.0))
				continue;
			std::array<dvec3, 3> sides;
			for (size_t c = 0; c < 3; c++)
				sides[c] = glm::normalize(mesh.Points[triangle.At[(c + 1) % 3]] - mesh.Points[triangle.At[c]]);
			for (size_t c = 0; c < 3; c++)
				m_Sums.try_emplace(KeyOf(triangle, c), dvec3(0.0)).first->second +=
					normals[i] * std::acos(std::clamp(-glm::dot(sides[c], sides[(c + 2) % 3]), -1.0, 1.0));
		}
	}
	dvec3 At(const EditTriangle& triangle, size_t corner, const dvec3& flat) const
	{
		if (triangle.Smooth == 0)
			return flat;
		const dvec3& sum = m_Sums.at(KeyOf(triangle, corner));
		const double length = glm::length(sum);
		return length > 1e-9 ? sum / length : flat; // Two that lie back to back leave nothing.
	}

private:
	static uint64_t KeyOf(const EditTriangle& triangle, size_t corner)
	{
		return uint64_t(triangle.At[corner]) << 32 | triangle.Smooth;
	}
	std::unordered_map<uint64_t, dvec3> m_Sums;
};

} // namespace

Mesh ToMesh(const EditMesh& mesh)
{
	std::vector<dvec3> normals(mesh.Triangles.size(), dvec3(0.0)); // 0: it has no area, so there is nothing to see.
	size_t parts = 0;
	for (size_t i = 0; i < normals.size(); i++)
	{
		const auto& [a, b, c] = mesh.Triangles[i].At;
		const dvec3 normal = glm::cross(mesh.Points[b] - mesh.Points[a], mesh.Points[c] - mesh.Points[a]);
		if (const double area = glm::length(normal); area > 1e-14)
			normals[i] = normal / area;
		parts = std::max<size_t>(parts, mesh.Triangles[i].Material + size_t(1));
	}
	const RoundNormals round(mesh, normals);

	std::vector<std::vector<uint32_t>> ofPart(parts);
	for (uint32_t i = 0; i < normals.size(); i++)
		if (normals[i] != dvec3(0.0))
			ofPart[mesh.Triangles[i].Material].push_back(i);

	Mesh out;
	constexpr uint32_t None = ~0u;
	std::vector<uint32_t> newest(mesh.Points.size(), None); // Of the vertices at each point,
	std::vector<uint32_t> before;                           // and the one before each: alike ones are one.
	for (const std::vector<uint32_t>& triangles : ofPart)
	{
		const auto firstVertex = static_cast<uint32_t>(out.Positions.size());
		MeshPart part{.FirstIndex = static_cast<uint32_t>(out.Indices.size()),
			.IndexCount = static_cast<uint32_t>(triangles.size() * 3),
			.Material = PartId(s_BuiltInFile, "Material", "Grid")};
		for (const uint32_t i : triangles)
			for (size_t c = 0; c < 3; c++)
			{
				const EditTriangle& triangle = mesh.Triangles[i];
				const uint32_t point = triangle.At[c];
				const vec3 normal(round.At(triangle, c, normals[i]));
				uint32_t vertex = newest[point];
				while (vertex != None && vertex >= firstVertex &&
					   (out.Uvs[vertex] != triangle.Uv[c] || glm::distance(out.Normals[vertex], normal) > 1e-5f))
					vertex = before[vertex];
				if (vertex == None || vertex < firstVertex)
				{
					vertex = static_cast<uint32_t>(out.Positions.size());
					out.Positions.push_back(vec3(mesh.Points[point]));
					out.Normals.push_back(normal);
					out.Uvs.push_back(triangle.Uv[c]);
					before.push_back(newest[point]);
					newest[point] = vertex;
				}
				out.Indices.push_back(vertex);
			}
		out.Parts.push_back(part);
	}
	out.Complete();
	return out;
}

} // namespace Engine
