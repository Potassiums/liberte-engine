#pragma once
#include "Engine/Assets/Asset.h"
#include "Engine/Math/Bounds.h"

#include <array>

namespace Engine
{

struct MeshPart // What is drawn with one material.
{
	uint32_t FirstIndex = 0;
	uint32_t IndexCount = 0;
	AssetId Material; // Unless whoever draws the mesh names another.
	Bounds Box;
};

struct VertexSkin // Which joints a vertex follows, and how much. The weights add up to 65535.
{
	std::array<uint16_t, 4> Joints{};
	std::array<uint16_t, 4> Weights{};
};

struct SkinJoint
{
	std::string Name; // In the skeleton.
	mat4 JointFromMesh{1.0f};
	Bounds Box; // Around the vertices that follow it, as the joint sees them.
};

// Triangles whose corners go counter-clockwise seen from the front. Each list has an element per vertex or, but for the
// positions, may be empty until Complete() was called.
struct Mesh
{
	static constexpr const char* s_AssetKind = "Mesh";

	std::vector<vec3> Positions;
	std::vector<vec3> Normals;
	std::vector<vec4> Tangents; // w is 1 or -1: bitangent = cross(normal, tangent) * w.
	std::vector<vec2> Uvs;      // (0, 0) is the upper left corner of a picture.
	std::vector<vec2> SecondUvs;
	std::vector<uint32_t> Colors; // Red in the lowest byte, then green, blue and opacity; linear.
	std::vector<VertexSkin> Skin; // Empty: it follows no joints.
	std::vector<uint32_t> Indices;
	std::vector<MeshPart> Parts;
	std::vector<SkinJoint> SkinJoints; // What the joints in Skin are.
	Bounds Box;

	// Fills in what is missing: flat normals, tangents that follow the texture, white, and the boxes.
	void Complete();
};

// Each triangle gets corners of its own and the direction it faces.
void MakeFlatNormals(Mesh& mesh);
// Along the texture's U axis, as normal maps are baked against it. A vertex whose triangles disagree about which way
// around the texture lies is split, so the mesh may grow.
void MakeTangents(Mesh& mesh);
// The box of each joint.
void MeasureSkin(Mesh& mesh);

} // namespace Engine
