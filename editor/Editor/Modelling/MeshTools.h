#pragma once
// What can be done with the meshes that are made in the editor: measuring them, cutting them out of each other, and the
// lines beside them. In metres, and in double. Nothing of a window or a graphics card in here.
#include "Engine/Core/Result.h"
#include "Engine/Modelling/EditMesh.h"

#include <cmath>
#include <optional>
#include <span>
#include <string>

namespace Engine::Editor::Modelling
{

// One metre long; nothing stays nothing.
inline dvec3 Direction(const dvec3& a)
{
	const double l = glm::length(a);
	return l > 0 ? a * (1 / l) : dvec3{0.0};
}

struct Extent
{
	dvec3 Min{1e300, 1e300, 1e300}, Max{-1e300, -1e300, -1e300};
	bool IsEmpty() const { return Max.x < Min.x; }
	void Add(const dvec3& p);
	dvec3 Middle() const { return (Min + Max) * 0.5; }
	dvec3 Size() const { return Max - Min; }
};

// --- what a mesh is ---
dvec3 NormalOf(const EditMesh& mesh, const EditTriangle& t); // One metre long, outward; 0: it has no area.
double VolumeOf(const EditMesh& mesh);                       // Of a closed one.
double AreaOf(const EditMesh& mesh);
Extent BoxOf(const EditMesh& mesh);
bool IsClosed(const EditMesh& mesh); // Every edge has as many triangles on the one side as on the other.
// "" if nothing is: points that are not there, that are no numbers, no area, the same triangle twice.
std::string WhatIsWrong(const EditMesh& mesh);
// The edges between two faces, and those with nothing beyond.
std::vector<std::array<uint32_t, 2>> Borders(const EditMesh& mesh);

struct MeshHit
{
	double Distance = 0; // In lengths of `way`.
	uint32_t Triangle = 0;
	dvec3 At{0.0}, Normal{0.0};
};
// The first triangle on a way. With `cull` none that is seen from behind.
std::optional<MeshHit> FindHit(const EditMesh& mesh, const dvec3& from, const dvec3& way, bool cull = true);

// --- changing one ---
void Move(EditMesh& mesh, const dvec3& by);
void Move(EditMesh& mesh, const dmat4& by);      // When that mirrors it, it is turned right side out again.
void Flip(EditMesh& mesh);                       // Inside out.
void Append(EditMesh& to, const EditMesh& from); // Its groups and smooth numbers stay its own.
// Puts points together that are no farther apart than that, drops what has no area, closes the gaps of points that lie
// on another's edge, and covers each flat face of a group again with as few triangles as it takes. The shape stays.
void Tidy(EditMesh& mesh, double within = 1e-5);
// Lays the picture on from the sides, as if a box stood round it: so many metres to one picture. For these groups only;
// without any, for all.
void MapUv(EditMesh& mesh, double metres, std::span<const uint32_t> groups = {});

enum class Joining : uint8_t
{
	Unite,
	Subtract,
	Intersect,
};
// Of two closed bodies. Faces that lie in one another count once. What comes out is closed and tidy, and keeps the
// groups, smooth numbers, UVs and materials of where it came from (those of b get numbers of their own, above a's). An
// empty one is allowed.
Result<EditMesh> Combine(const EditMesh& a, const EditMesh& b, Joining op);

// --- lines ---
size_t PiecesOf(const Spline& s);
// `t` goes from 0 to PiecesOf: the whole part says which piece.
dvec3 Along(const Spline& s, double t);
// In straight pieces that stay that near to it. Of a closed one the first point is not said twice.
std::vector<dvec3> LineOf(const Spline& s, double within);
// Sets the handles so that it runs roundly through its knots; those of corners stay.
void Smooth(Spline& s);

} // namespace Engine::Editor::Modelling
