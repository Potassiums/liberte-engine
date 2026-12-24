#pragma once
// What the parts of MeshTools.h and CubeGrid.h share among themselves.
#include "Editor/Modelling/MeshTools.h"

#include <functional>
#include <string_view>

namespace Engine::Editor::Modelling
{

inline dvec3 CrossOf(const EditMesh& m, const EditTriangle& t)
{
	return glm::cross(m.Points[t.At[1]] - m.Points[t.At[0]], m.Points[t.At[2]] - m.Points[t.At[0]]);
}
inline int Steepest(const dvec3& n)
{
	return std::abs(n.x) > std::abs(n.y) && std::abs(n.x) > std::abs(n.z) ? 0 : std::abs(n.y) > std::abs(n.z) ? 1 : 2;
}
// Without the axis a surface looks along most: what goes round the same way stays so.
inline dvec2 Onto(const dvec3& p, int axis, bool positive)
{
	const double u = p[(axis + 1) % 3], v = p[(axis + 2) % 3];
	return positive ? dvec2{u, v} : dvec2{v, u};
}
inline double Turn(const dvec2& a, const dvec2& b, const dvec2& c)
{
	return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}
inline double Apart(const dvec2& a, const dvec2& b)
{
	return std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
}

// The picture's place on the side of a box that a normal looks out of: upright, and not mirrored seen from outside.
vec2 BoxUv(const dvec3& p, const dvec3& normal, double metres);

inline constexpr uint32_t ListEnd = ~0u;
// Things that hang at a number, without a heap block for each: an edge's triangles, a point's corners.
struct Lists
{
	std::vector<uint32_t> First, Next;
	Lists(size_t keys, size_t things)
		: First(keys, ListEnd),
		  Next(things, ListEnd)
	{
	}
	void Put(uint32_t key, uint32_t thing)
	{
		Next[thing] = First[key];
		First[key] = thing;
	}
};

// A table from pairs of numbers to numbers.
class Pairs
{
public:
	explicit Pairs(size_t about = 16);
	uint32_t* Find(uint32_t a, uint32_t b);
	uint32_t& Put(uint32_t a, uint32_t b, uint32_t fresh); // What is there already, or this.
	size_t Size() const { return m_Count; }

private:
	struct Slot
	{
		uint64_t Key;
		uint32_t Value;
	};
	std::vector<Slot> m_Slots;
	size_t m_Count = 0;
};

// Covers a polygon that goes round to the left: three corners each. Points of it that lie on one line are kept; it may
// touch itself, going out to a point and back the same way. anyhow: also if it crosses itself, somehow.
bool Cover(std::span<const dvec2> round, std::vector<std::array<uint32_t, 3>>& out, bool anyhow = false);

struct Arc
{
	uint32_t From, To;
};
void Cancel(std::vector<Arc>& arcs); // What goes there and back is nothing.
// Covers what lies to the left of arcs that go round pieces and holes: out of each point go as many as come in.
// Whatever they look like, each arc then has a triangle, and all other sides have two: what was closed by them is
// closed.
void Fill(std::vector<Arc> arcs, const std::function<dvec2(uint32_t)>& place, double near,
	std::vector<std::array<uint32_t, 3>>& out);

// The changes of a mesh that leave it closed: a point goes, and what was round it is covered anew.
class Tidier
{
public:
	Tidier(EditMesh& mesh, double within);
	void Weld();                              // All points that are no farther apart.
	void Close();                             // Splits open edges where others end on them.
	void Clean(std::span<const uint32_t> at); // The edges and triangles at these points that are too short or too thin.
	// Drops those of these points that no face needs, then makes the triangles from there on less thin.
	void Cover(std::span<const uint32_t> at, size_t from);
	void Finish();                                      // Leaves out what is gone. After that it is of no more use.
	uint32_t Beyond(uint32_t triangle, int side) const; // The only one on the other side; End: none, or more than one.
	std::vector<uint32_t> All() const;

private:
	struct Wing
	{
		uint32_t Triangle, X, Y;
	}; // Of a triangle at a point: its two other corners.
	void Add(const EditTriangle& t);
	void Drop(uint32_t t);
	void Join(uint32_t from, uint32_t to);           // a point into another.
	void Split(uint32_t a, uint32_t b, uint32_t at); // Every triangle with this edge.
	bool Needless(uint32_t at);
	void TurnEdges(size_t from);
	bool TurnEdge(
		uint32_t t, size_t side, uint32_t other, double thin); // Not if one of the two would be no thicker than that.
	void Fatten(size_t from);
	double ThicknessOf(uint32_t a, uint32_t b, uint32_t c) const;
	double ThicknessOf(uint32_t t) const
	{
		return ThicknessOf(m_Mesh.Triangles[t].At[0], m_Mesh.Triangles[t].At[1], m_Mesh.Triangles[t].At[2]);
	}
	double Halves(uint32_t a, uint32_t b, uint32_t mid,
		uint32_t but) const; // How thin the triangles at an edge would be if that went by a point; but this one.
	bool Alike(uint32_t a, uint32_t b) const; // Parts of one flat face, with one mapping.
	std::vector<Wing> WingsOf(uint32_t at) const;

	EditMesh& m_Mesh;
	double m_Within;
	Lists m_Corners;
	std::vector<uint8_t> m_Gone;
};

Result<void> CheckBody(const EditMesh& m);        // Closed, and its points are there and are numbers.
bool Holds(const EditMesh& body, const dvec3& p); // Is it inside?
// Both together, only near where they meet: what is new in `out` stands behind what stayed of a.
struct Changed
{
	bool Any = false;
	size_t From = 0;              // The first new triangle.
	uint32_t Group = 0;           // The first group of b's.
	std::vector<uint32_t> Points; // Where something changed.
};
// What is no farther apart than `near` touches. False: it cannot be worked out.
bool Mix(const EditMesh& a, const EditMesh& b, Joining op, EditMesh& out, Changed& changed, double near = 1e-5);
// Corners do.
struct Block
{
	struct Side
	{
		std::vector<uint32_t> Round;
		uint32_t Group;
	};
	std::vector<dvec3> Points;
	std::vector<Side> Sides;
	uint16_t Material = 0;
};
// Unites the mesh with a block or takes the block out of it, and leaves it untidied. The sides' groups are counted from
// `group`. May be done several times for one change, then `changed` holds what all of them did.
bool Carve(EditMesh& mesh, const Block& block, Joining op, uint32_t group, Changed& changed);

} // namespace Engine::Editor::Modelling
