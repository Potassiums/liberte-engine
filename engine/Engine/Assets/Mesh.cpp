#include "Engine/Assets/Mesh.h"

#include <algorithm>
#include <cmath>

namespace Engine
{

void MakeFlatNormals(Mesh& mesh)
{
	const auto spread = [&]<class T>(std::vector<T>& values)
	{
		if (values.empty())
			return;
		std::vector<T> out(mesh.Indices.size());
		for (size_t i = 0; i < out.size(); i++)
			out[i] = values[mesh.Indices[i]];
		values = std::move(out);
	};
	spread(mesh.Positions);
	spread(mesh.Tangents);
	spread(mesh.Uvs);
	spread(mesh.SecondUvs);
	spread(mesh.Colors);
	spread(mesh.Skin);
	mesh.Normals.resize(mesh.Indices.size());
	for (uint32_t i = 0; i < mesh.Indices.size(); i++)
		mesh.Indices[i] = i;
	for (size_t i = 0; i + 2 < mesh.Indices.size(); i += 3)
	{
		const vec3 normal =
			glm::cross(mesh.Positions[i + 1] - mesh.Positions[i], mesh.Positions[i + 2] - mesh.Positions[i]);
		const float length = glm::length(normal);
		for (size_t corner = 0; corner < 3; corner++)
			mesh.Normals[i + corner] = length > 0 ? normal / length : vec3(0, 1, 0);
	}
}

static vec3 AnyAcross(vec3 normal)
{
	const vec3 other = std::abs(normal.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0);
	return glm::normalize(glm::cross(other, normal));
}

void MakeTangents(Mesh& mesh)
{
	const size_t count = mesh.Positions.size();
	mesh.Tangents.assign(count, vec4(0));
	if (mesh.Uvs.empty())
	{
		for (size_t i = 0; i < count; i++)
			mesh.Tangents[i] = vec4(AnyAcross(mesh.Normals[i]), 1);
		return;
	}

	// The side a triangle takes, for each vertex the first one's; a triangle that differs gets a copy of the vertex.
	std::vector<int8_t> sides(count, 0);
	std::vector<uint32_t> twins(count, 0);
	for (size_t i = 0; i + 2 < mesh.Indices.size(); i += 3)
	{
		uint32_t* corners = &mesh.Indices[i];
		const vec3 position[3] = {mesh.Positions[corners[0]], mesh.Positions[corners[1]], mesh.Positions[corners[2]]};
		const vec2 uv[3] = {mesh.Uvs[corners[0]], mesh.Uvs[corners[1]], mesh.Uvs[corners[2]]};
		const vec2 a = uv[1] - uv[0], b = uv[2] - uv[0];
		const float area = a.x * b.y - a.y * b.x;
		vec3 along = ((position[1] - position[0]) * b.y - (position[2] - position[0]) * a.y);
		const float length = glm::length(along);
		if (area == 0 || !(length > 0))
			continue; // The texture is a line or a point here: any direction is as good.
		along *= (area > 0 ? 1.0f : -1.0f) / length;
		// Our V goes down in the picture while the bitangent of glTF goes up: the sign is the other way around.
		const int8_t side = area > 0 ? int8_t(-1) : int8_t(1);
		for (int corner = 0; corner < 3; corner++)
		{
			uint32_t& vertex = corners[corner];
			if (sides[vertex] != 0 && sides[vertex] != side)
			{
				if (twins[vertex] == 0)
				{
					twins[vertex] = static_cast<uint32_t>(mesh.Positions.size());
					const auto repeat = [&]<class T>(std::vector<T>& values)
					{
						if (!values.empty())
							values.push_back(T(values[vertex]));
					};
					repeat(mesh.Positions);
					repeat(mesh.Normals);
					repeat(mesh.Uvs);
					repeat(mesh.SecondUvs);
					repeat(mesh.Colors);
					repeat(mesh.Skin);
					mesh.Tangents.push_back(vec4(0));
					sides.push_back(side);
					twins.push_back(vertex);
				}
				vertex = twins[vertex];
			}
			sides[vertex] = side;
			// Each triangle counts as much as the angle it has here.
			const vec3 toNext = position[(corner + 1) % 3] - position[corner];
			const vec3 toLast = position[(corner + 2) % 3] - position[corner];
			const float lengths = glm::length(toNext) * glm::length(toLast);
			const float angle =
				lengths > 0 ? std::acos(std::clamp(glm::dot(toNext, toLast) / lengths, -1.0f, 1.0f)) : 0.0f;
			mesh.Tangents[vertex] += vec4(along * angle, 0);
		}
	}
	for (size_t i = 0; i < mesh.Tangents.size(); i++)
	{
		const vec3 normal = mesh.Normals[i], sum(mesh.Tangents[i]);
		const vec3 flat = sum - normal * glm::dot(normal, sum);
		const float length = glm::length(flat);
		mesh.Tangents[i] = vec4(length > 1e-6f ? flat / length : AnyAcross(normal), sides[i] < 0 ? -1.0f : 1.0f);
	}
}

void MeasureSkin(Mesh& mesh)
{
	for (SkinJoint& joint : mesh.SkinJoints)
		joint.Box = {};
	for (size_t i = 0; i < mesh.Skin.size(); i++)
		for (size_t influence = 0; influence < 4; influence++)
			if (mesh.Skin[i].Weights[influence] > 0)
			{
				SkinJoint& joint = mesh.SkinJoints[mesh.Skin[i].Joints[influence]];
				joint.Box.Add(vec3(joint.JointFromMesh * vec4(mesh.Positions[i], 1)));
			}
}

void Mesh::Complete()
{
	if (Normals.size() != Positions.size())
		MakeFlatNormals(*this);
	if (Tangents.size() != Positions.size())
		MakeTangents(*this);
	Uvs.resize(Positions.size());
	SecondUvs.resize(Positions.size());
	Colors.resize(Positions.size(), 0xffffffff);
	Box = {};
	for (MeshPart& part : Parts)
	{
		part.Box = {};
		for (uint32_t i = 0; i < part.IndexCount; i++)
			part.Box.Add(Positions[Indices[part.FirstIndex + i]]);
		Box.Add(part.Box);
	}
}

} // namespace Engine
