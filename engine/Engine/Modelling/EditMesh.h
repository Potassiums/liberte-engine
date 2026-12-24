#pragma once
// Meshes that are made in the editor instead of being imported: triangles that know which face they are part of, and
// lines. They are kept in the scene, in metres of the entity they belong to. Working on them is the editor's business
// (Editor/Modelling); here is what a game needs to show them.
//
// Points are kept in double, because shapes are cut out of each other again and again and have to stay closed.
#include "Engine/Math/Math.h"

#include <array>
#include <cstdint>
#include <vector>

namespace Engine
{

struct Mesh;

struct EditTriangle
{
	std::array<uint32_t, 3> At{}; // Its corners, counter-clockwise seen from outside.
	std::array<vec2, 3> Uv{};
	uint32_t Group = 0;    // The face it is part of: what is outlined, coloured and taken as one. Not always flat.
	uint32_t Smooth = 0;   // 0: flat. Else it is shaded as one round surface with its neighbours of the same number.
	uint16_t Material = 0; // Which of the MeshRenderer's materials.
	bool operator==(const EditTriangle&) const = default;
};

struct EditMesh
{
	static constexpr int MostMaterials = 256;

	std::vector<dvec3> Points;
	std::vector<EditTriangle> Triangles;
	bool IsEmpty() const { return Triangles.empty(); }
	uint32_t FreeGroup() const;  // Above all there are.
	uint32_t FreeSmooth() const; // The same, never 0.
	bool operator==(const EditMesh&) const = default;
};

// As it is drawn: normals from the smooth numbers, and a part for each material up to the highest that is used. One
// that no triangle has is a part without triangles, so that the numbers of both are the same.
Mesh ToMesh(const EditMesh& mesh);

struct SplineKnot
{
	dvec3 At{0.0}, In{0.0}, Out{0.0}; // The two handles, counted from the knot.
	bool Corner = false;              // The line may have a kink here.
	bool operator==(const SplineKnot&) const = default;
};

struct Spline // A cubic Bezier curve from knot to knot.
{
	std::vector<SplineKnot> Knots;
	bool IsClosed = false;
	bool operator==(const Spline&) const = default;
};

} // namespace Engine
