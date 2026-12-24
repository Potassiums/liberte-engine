#include "Editor/Modelling/Plate.h"

#include <algorithm>
#include <memory>
#include <numeric>

// How it goes: where a corner, an edge or a face of the one body meets one of the other is decided once for each pair
// of them, from the smallest to the largest (corner on corner, corner on edge, edge across edge, corner on face, edge
// through face), with one tolerance; from then on only that is asked and nothing is measured again. So a face lying in
// another one, or an edge along another, is no special case and leaves neither slivers nor cracks. The triangles that
// have such points are cut along the lines between them, each part is inside, outside or on the other body, and that
// says what stays.
namespace Engine::Editor::Modelling
{
namespace
{

dvec3 Least(const dvec3& a, const dvec3& b)
{
	return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}
dvec3 Most(const dvec3& a, const dvec3& b)
{
	return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}
bool Meet(const Extent& a, const Extent& b)
{
	return a.Min.x <= b.Max.x && b.Min.x <= a.Max.x && a.Min.y <= b.Max.y && b.Min.y <= a.Max.y && a.Min.z <= b.Max.z &&
		   b.Min.z <= a.Max.z;
}
Extent Around(const dvec3& a, const dvec3& b, double more)
{
	return {Least(a, b) - dvec3{more, more, more}, Most(a, b) + dvec3{more, more, more}};
}

// A tree of boxes, for two bodies of many triangles.
class Boxes
{
public:
	explicit Boxes(std::span<const Extent> boxes)
		: m_Boxes(boxes),
		  m_Order(boxes.size())
	{
		std::iota(m_Order.begin(), m_Order.end(), 0u);
		if (!m_Order.empty())
			Split(0, uint32_t(m_Order.size()));
	}
	template <class F>
	void Each(const Extent& near, F&& found, uint32_t at = 0) const
	{
		if (m_Nodes.empty() || !Meet(m_Nodes[at].Box, near))
			return;
		const Node& n = m_Nodes[at];
		for (uint32_t i = 0; i < n.Count; i++)
			if (Meet(m_Boxes[m_Order[n.First + i]], near))
				found(m_Order[n.First + i]);
		if (!n.Count)
		{
			Each(near, found, at + 1);
			Each(near, found, n.Right);
		}
	}

private:
	struct Node
	{
		Extent Box;
		uint32_t First = 0, Count = 0, Right = 0;
	};
	void Split(uint32_t from, uint32_t to)
	{
		const size_t at = m_Nodes.size();
		m_Nodes.emplace_back();
		Extent box, middles;
		for (uint32_t i = from; i < to; i++)
		{
			box.Add(m_Boxes[m_Order[i]].Min);
			box.Add(m_Boxes[m_Order[i]].Max);
			middles.Add(m_Boxes[m_Order[i]].Middle());
		}
		m_Nodes[at].Box = box;
		const dvec3 size = middles.Size();
		const int axis = Steepest(size);
		if (to - from <= 6 || !(size[axis] > 0))
		{
			m_Nodes[at].First = from;
			m_Nodes[at].Count = to - from;
			return;
		}
		const uint32_t half = from + (to - from) / 2;
		std::nth_element(m_Order.begin() + from, m_Order.begin() + half, m_Order.begin() + to,
			[&](uint32_t a, uint32_t b) { return m_Boxes[a].Middle()[axis] < m_Boxes[b].Middle()[axis]; });
		Split(from, half);
		m_Nodes[at].Right = uint32_t(m_Nodes.size());
		Split(half, to);
	}
	std::span<const Extent> m_Boxes;
	std::vector<uint32_t> m_Order;
	std::vector<Node> m_Nodes;
};

// Whether points are inside a body: how often a line from there leaves it and comes into it. Asked only within one box.
class Inside
{
public:
	Inside(const EditMesh& body, const Extent& where)
		: m_Body(body),
		  m_Where(where)
	{
	}
	bool operator()(const dvec3& p)
	{
		int found = 0;
		for (size_t i = 0; i < m_Ways.size(); i++)
			if (Count(m_Ways[i], i, p, found))
				break; // Else it grazed an edge: another way.
		return found > 0;
	}

private:
	struct Way
	{
		bool Made = false;
		std::array<dvec3, 3> Axes;
		std::vector<uint32_t> List;
	};
	void Make(Way& w, size_t number)
	{
		w.Made = true;
		const double a = 0.7312 + double(number) * 2.3999,
					 h = 0.283 + 0.0917 * double(number); // Directions that no level has.
		w.Axes[2] = Direction({std::cos(a) * std::sqrt(1 - h * h), h, std::sin(a) * std::sqrt(1 - h * h)});
		w.Axes[0] = Direction(glm::cross(w.Axes[2], {0.1234, 0.87, -0.31}));
		w.Axes[1] = glm::cross(w.Axes[2], w.Axes[0]);
		double lo[3] = {1e300, 1e300, 1e300}, hi[2] = {-1e300, -1e300};
		for (int i = 0; i < 8; i++)
		{
			const dvec3 c{i & 1 ? m_Where.Max.x : m_Where.Min.x, i & 2 ? m_Where.Max.y : m_Where.Min.y,
				i & 4 ? m_Where.Max.z : m_Where.Min.z};
			for (int k = 0; k < 3; k++)
				lo[k] = std::min(lo[k], glm::dot(c, w.Axes[size_t(k)]));
			for (int k = 0; k < 2; k++)
				hi[k] = std::max(hi[k], glm::dot(c, w.Axes[size_t(k)]));
		}
		for (uint32_t i = 0; i < m_Body.Triangles.size(); i++)
		{
			const auto& at = m_Body.Triangles[i].At;
			const auto beside = [&](int k)
			{
				const double a0 = glm::dot(m_Body.Points[at[0]], w.Axes[size_t(k)]),
							 a1 = glm::dot(m_Body.Points[at[1]], w.Axes[size_t(k)]),
							 a2 = glm::dot(m_Body.Points[at[2]], w.Axes[size_t(k)]);
				return std::max({a0, a1, a2}) < lo[k] || (k < 2 && std::min({a0, a1, a2}) > hi[k]);
			};
			if (!beside(0) && !beside(1) && !beside(2))
				w.List.push_back(i);
		}
	}
	bool Count(Way& w, size_t number, const dvec3& p, int& found)
	{
		if (!w.Made)
			Make(w, number);
		found = 0;
		bool sure = true;
		for (const uint32_t i : w.List)
		{
			const auto& at = m_Body.Triangles[i].At;
			const dvec3 c[3] = {m_Body.Points[at[0]] - p, m_Body.Points[at[1]] - p, m_Body.Points[at[2]] - p};
			double x[3], y[3], e[3];
			for (int k = 0; k < 3; k++)
			{
				x[k] = glm::dot(c[k], w.Axes[0]);
				y[k] = glm::dot(c[k], w.Axes[1]);
			}
			bool plus = true, minus = true, near = false;
			for (int k = 0; k < 3; k++)
			{
				const int j = (k + 1) % 3;
				e[k] = x[k] * y[j] - x[j] * y[k];
				const double tiny =
					1e-10 * (std::abs(x[j] - x[k]) + std::abs(y[j] - y[k])); // Within so many metres of the edge.
				near = near || std::abs(e[k]) < tiny;
				plus = plus && e[k] > -tiny;
				minus = minus && e[k] < tiny;
			}
			if (!plus && !minus)
				continue;
			if (near)
			{
				sure = false;
				continue;
			}
			const double far = (e[1] * glm::dot(c[0], w.Axes[2]) + e[2] * glm::dot(c[1], w.Axes[2]) +
								   e[0] * glm::dot(c[2], w.Axes[2])) /
							   (e[0] + e[1] + e[2]);
			if (std::abs(far) < 1e-10)
				sure = false;
			if (far > 0)
				found += plus ? 1 : -1;
		}
		return sure;
	}
	const EditMesh& m_Body;
	Extent m_Where;
	std::array<Way, 12> m_Ways;
};

enum Is : uint8_t
{
	Nowhere,
	Corner,
	Edge,
	Face
}; // Where on a body a point lies.
struct Place
{
	Is Is = Nowhere;
	uint32_t Id = 0;
};

// What of one body is near the other one.
struct Part
{
	struct Near
	{
		uint32_t Triangle;
		std::array<uint32_t, 3> At, Side;
		dvec3 Normal{0.0};
	};
	struct Side
	{
		uint32_t A, B;
		std::vector<std::pair<double, uint32_t>> On;
	};
	const EditMesh* Mesh;
	uint32_t Base; // Its first point in the table of both.
	std::vector<Near> Faces;
	std::vector<Extent> Boxes;
	std::vector<Side> Sides;
	std::vector<uint8_t> Near;                // For each triangle of the mesh.
	std::vector<std::vector<uint32_t>> Inner; // Points in a face.
	Lists AtCorner{0, 0}, AtSide{0, 0};       // Face * 3 + k.

	Part(const EditMesh& m, uint32_t from, const Extent& other, double eps)
		: Mesh(&m),
		  Base(from),
		  Near(m.Triangles.size())
	{
		const dvec3 e{eps, eps, eps};
		for (uint32_t i = 0; i < m.Triangles.size(); i++)
		{
			const auto& at = m.Triangles[i].At;
			const dvec3 &p = m.Points[at[0]], &q = m.Points[at[1]], &r = m.Points[at[2]];
			const Extent box{Least(Least(p, q), r) - e, Most(Most(p, q), r) + e};
			if (!Meet(box, other))
				continue;
			Near[i] = 1;
			Faces.push_back({i, at, {}, Direction(CrossOf(m, m.Triangles[i]))});
			Boxes.push_back(box);
		}
		Inner.resize(Faces.size());
		AtCorner = Lists(m.Points.size(), Faces.size() * 3);
		AtSide = Lists(Faces.size() * 3, Faces.size() * 3);
		Pairs known(Faces.size() * 2);
		for (uint32_t f = 0; f < Faces.size(); f++)
			for (uint32_t k = 0; k < 3; k++)
			{
				const uint32_t a = std::min(Faces[f].At[k], Faces[f].At[(k + 1) % 3]),
							   b = std::max(Faces[f].At[k], Faces[f].At[(k + 1) % 3]),
							   s = known.Put(a, b, uint32_t(Sides.size()));
				if (s == Sides.size())
					Sides.push_back({a, b, {}});
				Faces[f].Side[k] = s;
				AtCorner.Put(Faces[f].At[k], f * 3 + k);
				AtSide.Put(s, f * 3 + k);
			}
	}
	const dvec3& Point(uint32_t own) const { return Mesh->Points[own]; }
	double Above(uint32_t f, const dvec3& p) const { return glm::dot(Faces[f].Normal, p - Point(Faces[f].At[0])); }
	bool Holds(uint32_t f, const dvec3& p) const
	{ // Seen along its normal.
		for (size_t k = 0; k < 3; k++)
		{
			const dvec3& a = Point(Faces[f].At[k]);
			if (!(glm::dot(Faces[f].Normal, glm::cross(Point(Faces[f].At[(k + 1) % 3]) - a, p - a)) > 0))
				return false;
		}
		return true;
	}
	bool On(uint32_t f, const Place& p) const
	{
		const auto &at = Faces[f].At, &side = Faces[f].Side;
		return p.Is == Corner ? at[0] == p.Id || at[1] == p.Id || at[2] == p.Id
			   : p.Is == Edge ? side[0] == p.Id || side[1] == p.Id || side[2] == p.Id
							  : p.Is == Face && p.Id == f;
	}
	// On one edge of the face, both?
	int Common(uint32_t f, const Place& p, const Place& q) const
	{
		for (int k = 0; k < 3; k++)
		{
			const auto along = [&](const Place& l)
			{
				return l.Is == Corner ? l.Id == Faces[f].At[size_t(k)] || l.Id == Faces[f].At[size_t(k + 1) % 3]
									  : l.Is == Edge && l.Id == Faces[f].Side[size_t(k)];
			};
			if (along(p) && along(q))
				return k;
		}
		return -1;
	}
	template <class F>
	void FacesOf(const Place& p, F&& f) const
	{
		if (p.Is == Face)
			return f(p.Id);
		if (p.Is == Nowhere)
			return;
		const Lists& l = p.Is == Corner ? AtCorner : AtSide;
		for (uint32_t c = l.First[p.Id]; c != ListEnd; c = l.Next[c])
			f(c / 3);
	}
};

class Mixer
{
public:
	Mixer(const EditMesh& a, const EditMesh& b, const Extent& ofA, const Extent& ofB, double eps)
		: m_Eps(eps),
		  m_Parts{Part(a, 0, ofB, eps), Part(b, uint32_t(a.Points.size()), ofA, eps)},
		  m_Points(a.Points),
		  m_Where{Most(ofA.Min, ofB.Min) - dvec3(eps * 4), Least(ofA.Max, ofB.Max) + dvec3(eps * 4)}
	{
		m_Points.insert(m_Points.end(), b.Points.begin(), b.Points.end());
		m_Same.resize(b.Points.size());
		std::iota(m_Same.begin(), m_Same.end(), m_Parts[1].Base);
		for (auto& p : m_On)
			p.resize(m_Points.size());
	}
	bool Run(Joining op, EditMesh& out, Changed& changed)
	{
		return Meetings() && Seams() && Cut(0) && Cut(1) && (Sort(0), Sort(1), Build(op, out, changed), true);
	}

private:
	enum class Lies : uint8_t
	{
		Unknown,
		Out,
		In,
		Along,
		Against
	}; // a part of the one body to the other: along: in a face of it that looks the same way.
	struct Piece
	{
		uint32_t Face;
		std::array<uint32_t, 3> At;
		Lies Lies = Lies::Unknown;
	};

	uint32_t Id(int body, uint32_t own) const { return body ? m_Same[own] : own; }
	uint32_t Fresh(const dvec3& p)
	{
		m_Points.push_back(p);
		for (auto& o : m_On)
			o.emplace_back();
		return uint32_t(m_Points.size() - 1);
	}
	double AlongSide(int body, uint32_t side, const dvec3& p, double& off) const
	{ // 0..1, and how far beside it.
		const dvec3 a = m_Parts[body].Point(m_Parts[body].Sides[side].A),
					way = m_Parts[body].Point(m_Parts[body].Sides[side].B) - a;
		const double f = glm::dot(p - a, way) / glm::dot(way, way);
		off = glm::length(a + way * f - p);
		return f;
	}

	bool Meetings()
	{
		std::vector<std::array<uint32_t, 2>> pairs;
		Part &A = m_Parts[0], &B = m_Parts[1];
		const auto beside = [&](const Part& p, uint32_t f, const Part& q, uint32_t g) { // All of g on one side of f's plane.
            const auto& at = q.Faces[g].At;
            const double x = p.Above(f, q.Point(at[0])), y = p.Above(f, q.Point(at[1])), z = p.Above(f, q.Point(at[2]));
            return std::min({x, y, z}) > m_Eps || std::max({x, y, z}) < -m_Eps;
        };
		const auto look = [&](uint32_t i, uint32_t j)
		{
			if (!beside(A, i, B, j) && !beside(B, j, A, i))
				pairs.push_back({i, j});
		};
		if (A.Faces.size() * B.Faces.size() < 100000)
		{
			for (uint32_t i = 0; i < A.Faces.size(); i++)
				for (uint32_t j = 0; j < B.Faces.size(); j++)
					if (Meet(A.Boxes[i], B.Boxes[j]))
						look(i, j);
		}
		else
		{
			const Boxes tree(B.Boxes);
			for (uint32_t i = 0; i < A.Faces.size(); i++)
				tree.Each(A.Boxes[i], [&](uint32_t j) { look(i, j); });
		}
		// Every pair of parts once. [0]: the first is a's, [1]: the first is b's.
		using List = std::vector<std::array<uint32_t, 2>>;
		List corners, sides, cornerSide[2], cornerFace[2], sideFace[2];
		const auto boxOfSide = [&](const Part& p, uint32_t f, size_t k)
		{ return Around(p.Point(p.Faces[f].At[k]), p.Point(p.Faces[f].At[(k + 1) % 3]), m_Eps); };
		for (const auto& pair : pairs)
		{
			Extent edges[2][3];
			for (int s = 0; s < 2; s++)
				for (size_t k = 0; k < 3; k++)
					edges[s][k] = boxOfSide(m_Parts[s], pair[size_t(s)], k);
			for (int s = 0; s < 2; s++)
			{
				const auto &f = m_Parts[s].Faces[pair[size_t(s)]], &g = m_Parts[!s].Faces[pair[size_t(!s)]];
				const Extent& other = m_Parts[!s].Boxes[pair[size_t(!s)]];
				for (size_t k = 0; k < 3; k++)
				{
					if (Meet(edges[s][k], other))
						sideFace[s].push_back({f.Side[k], pair[size_t(!s)]});
					const dvec3& p = m_Parts[s].Point(f.At[k]);
					if (!Meet({p, p}, other))
						continue;
					cornerFace[s].push_back({f.At[k], pair[size_t(!s)]});
					for (size_t j = 0; j < 3; j++)
					{
						if (Meet({p, p}, edges[!s][j]))
							cornerSide[s].push_back({f.At[k], g.Side[j]});
						if (s && glm::length(p - m_Parts[0].Point(g.At[j])) < m_Eps)
							corners.push_back({g.At[j], f.At[k]});
					}
				}
			}
			for (size_t k = 0; k < 3; k++)
				for (size_t j = 0; j < 3; j++)
					if (Meet(edges[0][k], edges[1][j]))
						sides.push_back({A.Faces[pair[0]].Side[k], B.Faces[pair[1]].Side[j]});
		}
		for (List* l : {&corners, &sides, &cornerSide[0], &cornerSide[1], &cornerFace[0], &cornerFace[1], &sideFace[0],
				 &sideFace[1]})
		{
			std::sort(l->begin(), l->end());
			l->erase(std::unique(l->begin(), l->end()), l->end());
		}

		for (int s = 0; s < 2; s++)
			for (const auto& f : m_Parts[s].Faces)
				for (const uint32_t p : f.At)
					m_On[s][m_Parts[s].Base + p] = {Corner, p};
		for (const auto& [a, b] : corners)
		{ // Corner on corner.
			if (m_On[1][a].Is || m_Same[b] != B.Base + b)
				return false; // One on two of them: too fine for this tolerance.
			m_Same[b] = a;
			m_On[1][a] = {Corner, b};
			m_Joint.push_back(a);
		}
		const auto nearest = [&](const List& list, int s, auto&& test) { // Of all that a corner lies on.
            for (size_t i = 0, j = 0; i < list.size(); i = j) {
                const uint32_t own = list[i][0], p = Id(s, own);
                double best = m_Eps, at = 0;
                uint32_t found = ListEnd;
                for (; j < list.size() && list[j][0] == own; j++) {
                    double f = 0;
                    if (const double d = m_On[!s][p].Is ? m_Eps : test(list[j][1], m_Points[p], f); d < best) { best = d; at = f; found = list[j][1]; }
                }
                if (found == ListEnd) continue;
                m_Joint.push_back(p);
                if (&list == &cornerSide[s]) { m_On[!s][p] = {Edge, found}; m_Parts[!s].Sides[found].On.push_back({at, p}); }
                else { m_On[!s][p] = {Face, found}; m_Parts[!s].Inner[found].push_back(p); }
            }
        };
		for (int s = 0; s < 2; s++)
			nearest(cornerSide[s], s,
				[&](uint32_t side, const dvec3& p, double& f)
				{
					double off = 0;
					f = AlongSide(!s, side, p, off);
					return f > 0 && f < 1 ? off : m_Eps;
				});
		for (const auto& [a, b] : sides)
		{ // Edge across edge.
			const auto &s = A.Sides[a], &t = B.Sides[b];
			const auto touches = [&](const Part::Side& e, int body, const Part::Side& other, uint32_t otherId)
			{
				for (const uint32_t own : {e.A, e.B})
					if (const Place& p = m_On[!body][Id(body, own)];
						(p.Is == Edge && p.Id == otherId) || (p.Is == Corner && (p.Id == other.A || p.Id == other.B)))
						return true;
				return false;
			};
			if (touches(s, 0, t, b) || touches(t, 1, s, a))
				continue;
			const dvec3 p = A.Point(s.A), u = A.Point(s.B) - p, q = B.Point(t.A), v = B.Point(t.B) - q, w = p - q;
			const double uu = glm::dot(u, u), uv = glm::dot(u, v), vv = glm::dot(v, v), uw = glm::dot(u, w),
						 vw = glm::dot(v, w), d = uu * vv - uv * uv;
			if (!(d > 1e-18 * uu * vv))
				continue; // Side by side.
			const double f = (uv * vw - vv * uw) / d, g = (uu * vw - uv * uw) / d;
			if (!(f > 0 && f < 1 && g > 0 && g < 1) || !(glm::length(p + u * f - q - v * g) < m_Eps))
				continue;
			const uint32_t x = Fresh(p + u * f);
			m_On[0][x] = {Edge, a};
			m_On[1][x] = {Edge, b};
			m_Joint.push_back(x);
			A.Sides[a].On.push_back({f, x});
			B.Sides[b].On.push_back({g, x});
		}
		for (int s = 0; s < 2; s++)
			nearest(cornerFace[s], s, [&](uint32_t f, const dvec3& p, double&)
				{ return m_Parts[!s].Holds(f, p) ? std::abs(m_Parts[!s].Above(f, p)) : m_Eps; });
		for (int s = 0; s < 2; s++)
			for (const auto& [e, f] : sideFace[s])
			{ // Edge through face.
				auto& side = m_Parts[s].Sides[e];
				Part& other = m_Parts[!s];
				const uint32_t a = Id(s, side.A), b = Id(s, side.B);
				if (other.On(f, m_On[!s][a]) || other.On(f, m_On[!s][b]) ||
					std::any_of(
						side.On.begin(), side.On.end(), [&](const auto& p) { return other.On(f, m_On[!s][p.second]); }))
					continue;
				const dvec3 p = m_Parts[s].Point(side.A), q = m_Parts[s].Point(side.B);
				const double da = other.Above(f, p), db = other.Above(f, q);
				if (!(da * db < 0))
					continue;
				const double at = da / (da - db);
				const dvec3 x = p + (q - p) * at;
				if (!other.Holds(f, x))
					continue;
				const uint32_t n = Fresh(x);
				m_On[s][n] = {Edge, e};
				m_On[!s][n] = {Face, f};
				m_Joint.push_back(n);
				side.On.push_back({at, n});
				other.Inner[f].push_back(n);
			}
		return true;
	}

	// The points two triangles have in common say what they share: a line, or a piece of both.
	bool Seams()
	{
		struct Both
		{
			uint32_t A, B, P;
		};
		std::vector<Both> all;
		for (const uint32_t p : m_Joint)
			m_Parts[0].FacesOf(m_On[0][p],
				[&](uint32_t f) { m_Parts[1].FacesOf(m_On[1][p], [&](uint32_t g) { all.push_back({f, g, p}); }); });
		std::sort(all.begin(), all.end(),
			[](const Both& x, const Both& y) { return x.A != y.A   ? x.A < y.A
													  : x.B != y.B ? x.B < y.B
																   : x.P < y.P; });
		for (int s = 0; s < 2; s++)
		{
			m_Lines[s].resize(m_Parts[s].Faces.size());
			m_Lying[s].resize(m_Parts[s].Faces.size());
		}
		m_Shared = Pairs(all.size());
		for (size_t i = 0, j = 0; i < all.size(); i = j)
		{
			const uint32_t faces[2] = {all[i].A, all[i].B};
			std::vector<uint32_t> points;
			for (; j < all.size() && all[j].A == faces[0] && all[j].B == faces[1]; j++)
				points.push_back(all[j].P);
			if (points.size() < 2)
				continue;
			bool line = points.size() == 2;
			for (int s = 0; s < 2 && !line; s++)
				for (int k = 0; k < 3 && !line; k++)
					line = std::all_of(
						points.begin(), points.end(), [&](uint32_t p) { return EdgeOf(s, faces[s], k, p); });
			const dvec3 n = m_Parts[0].Faces[faces[0]].Normal;
			const int axis = Steepest(n);
			dvec2 middle{0.0};
			for (const uint32_t p : points)
			{
				middle.x += Onto(m_Points[p], axis, true).x / double(points.size());
				middle.y += Onto(m_Points[p], axis, true).y / double(points.size());
			}
			if (line)
			{
				uint32_t far = points[0];
				for (const uint32_t p : points)
					if (glm::length(m_Points[p] - m_Points[points[0]]) >
						glm::length(m_Points[far] - m_Points[points[0]]))
						far = p;
				const dvec3 from = m_Points[far], way = m_Points[points[0]] - from;
				std::sort(points.begin(), points.end(), [&](uint32_t p, uint32_t q)
					{ return glm::dot(m_Points[p] - from, way) < glm::dot(m_Points[q] - from, way); });
			}
			else
			{
				std::sort(points.begin(), points.end(),
					[&](uint32_t p, uint32_t q)
					{
						const dvec2 a = Onto(m_Points[p], axis, true), b = Onto(m_Points[q], axis, true);
						return std::atan2(a.y - middle.y, a.x - middle.x) < std::atan2(b.y - middle.y, b.x - middle.x);
					});
				const uint32_t number = uint32_t(m_Areas.size());
				std::vector<uint32_t> sorted = points;
				std::sort(sorted.begin(), sorted.end());
				m_Areas.push_back({std::move(sorted), glm::dot(n, m_Parts[1].Faces[faces[1]].Normal) > 0});
				m_Lying[0][faces[0]].push_back(number);
				m_Lying[1][faces[1]].push_back(number);
			}
			for (size_t k = line ? 1 : 0; k < points.size(); k++)
			{
				const uint32_t p = points[k], q = points[(k + points.size() - 1) % points.size()];
				m_Shared.Put(std::min(p, q), std::max(p, q), 1);
				for (int s = 0; s < 2; s++)
					if (m_Parts[s].Common(faces[s], m_On[s][p], m_On[s][q]) < 0)
						m_Lines[s][faces[s]].push_back({std::min(p, q), std::max(p, q)});
			}
		}
		return true;
	}
	bool EdgeOf(int s, uint32_t f, int k, uint32_t p) const
	{
		const Place& l = m_On[s][p];
		const auto& face = m_Parts[s].Faces[f];
		return l.Is == Corner ? l.Id == face.At[size_t(k)] || l.Id == face.At[size_t(k + 1) % 3]
							  : l.Is == Edge && l.Id == face.Side[size_t(k)];
	}

	Lies Lying(int s, uint32_t f, const std::array<uint32_t, 3>& corners) const
	{ // a part of a face that lies in one of the other body has all its corners there.
		for (const uint32_t n : m_Lying[s][f])
			if (std::all_of(corners.begin(), corners.end(), [&](uint32_t p)
					{ return std::binary_search(m_Areas[n].Points.begin(), m_Areas[n].Points.end(), p); }))
				return m_Areas[n].Along ? Lies::Along : Lies::Against;
		return Lies::Unknown;
	}
	bool Cut(int s)
	{
		Part& part = m_Parts[s];
		for (auto& side : part.Sides)
			std::sort(side.On.begin(), side.On.end());
		for (uint32_t f = 0; f < part.Faces.size(); f++)
		{
			const auto& face = part.Faces[f];
			const std::array<uint32_t, 3> at{Id(s, face.At[0]), Id(s, face.At[1]), Id(s, face.At[2])};
			if (part.Inner[f].empty() &&
				std::all_of(face.Side.begin(), face.Side.end(), [&](uint32_t e) { return part.Sides[e].On.empty(); }))
			{
				m_Pieces[s].push_back({f, at, Lying(s, f, at)});
				continue;
			}
			Plate plate;
			const int axis = Steepest(face.Normal);
			const dvec3 from = m_Points[at[0]];
			const auto add = [&](uint32_t p) { plate.Add(p, Onto(m_Points[p] - from, axis, face.Normal[axis] > 0)); };
			for (const uint32_t p : at)
				add(p);
			plate.Begin();
			for (uint32_t k = 0; k < 3; k++)
			{
				const auto& on = part.Sides[face.Side[k]].On;
				const uint32_t first = uint32_t(plate.Ids.size());
				if (part.Sides[face.Side[k]].A == face.At[k])
					for (auto i = on.begin(); i != on.end(); i++)
						add(i->second);
				else
					for (auto i = on.rbegin(); i != on.rend(); i++)
						add(i->second);
				plate.Edge(k, (k + 1) % 3, first, uint32_t(plate.Ids.size()));
			}
			for (const uint32_t p : part.Inner[f])
				if (add(p); !plate.Inner(uint32_t(plate.Ids.size() - 1)))
					return false;
			auto& lines = m_Lines[s][f];
			std::sort(lines.begin(), lines.end());
			lines.erase(std::unique(lines.begin(), lines.end()), lines.end());
			const auto local = [&](uint32_t p)
			{ return uint32_t(std::find(plate.Ids.begin(), plate.Ids.end(), p) - plate.Ids.begin()); };
			for (const auto& l : lines)
				if (!plate.Line(local(l[0]), local(l[1])))
					return false;
			for (const auto& t : plate.Parts)
			{
				const std::array<uint32_t, 3> corners{plate.Ids[t[0]], plate.Ids[t[1]], plate.Ids[t[2]]};
				m_Pieces[s].push_back({f, corners, Lying(s, f, corners)});
			}
		}
		return true;
	}

	// Pieces that hang together without the other body between them are all inside it or all outside.
	void Sort(int s)
	{
		auto& pieces = m_Pieces[s];
		Pairs edges(pieces.size() * 2);
		std::vector<std::array<uint32_t, 3>> at; // Two pieces, and how many there are.
		std::vector<std::array<uint32_t, 3>> edgeOf(pieces.size());
		for (uint32_t i = 0; i < pieces.size(); i++)
			for (size_t k = 0; k < 3; k++)
			{
				const uint32_t p = std::min(pieces[i].At[k], pieces[i].At[(k + 1) % 3]),
							   q = std::max(pieces[i].At[k], pieces[i].At[(k + 1) % 3]),
							   e = edges.Put(p, q, uint32_t(at.size()));
				if (e == at.size())
					at.push_back({ListEnd, ListEnd, m_Shared.Find(p, q) ? 9u : 0u});
				if (at[e][2] < 2)
					at[e][at[e][2]] = i;
				++at[e][2];
				edgeOf[i][k] = e;
			}
		Inside inside(*m_Parts[!s].Mesh, m_Where);
		std::vector<uint32_t> list;
		for (uint32_t i = 0; i < pieces.size(); i++)
		{
			if (pieces[i].Lies != Lies::Unknown)
				continue;
			list.assign(1, i);
			pieces[i].Lies = Lies::Out;
			bool apart = false; // It reaches beyond the other's box.
			for (size_t n = 0; n < list.size(); n++)
				for (const uint32_t e : edgeOf[list[n]])
				{
					apart = apart || at[e][2] == 1;
					if (at[e][2] != 2)
						continue;
					const uint32_t other = at[e][0] == list[n] ? at[e][1] : at[e][0];
					if (pieces[other].Lies == Lies::Unknown)
					{
						pieces[other].Lies = Lies::Out;
						list.push_back(other);
					}
				}
			if (apart)
				continue;
			dvec3 from{0.0}; // a corner that is not on the other body, else the middle of the largest.
			double largest = -1;
			for (const uint32_t n : list)
			{
				const auto& p = pieces[n].At;
				for (const uint32_t c : p)
					if (!m_On[!s][c].Is && largest < 1e300)
					{
						from = m_Points[c];
						largest = 1e300;
					}
				if (const double area =
						glm::length(glm::cross(m_Points[p[1]] - m_Points[p[0]], m_Points[p[2]] - m_Points[p[0]]));
					area > largest)
				{
					largest = area;
					from = (m_Points[p[0]] + m_Points[p[1]] + m_Points[p[2]]) * (1 / 3.);
				}
			}
			if (from.x < m_Where.Min.x || from.y < m_Where.Min.y || from.z < m_Where.Min.z || from.x > m_Where.Max.x ||
				from.y > m_Where.Max.y || from.z > m_Where.Max.z || !inside(from))
				continue;
			for (const uint32_t n : list)
				pieces[n].Lies = Lies::In;
		}
	}

	void Build(Joining op, EditMesh& out, Changed& changed)
	{
		const EditMesh &a = *m_Parts[0].Mesh, &b = *m_Parts[1].Mesh;
		const auto stays = [&](int s, Lies l)
		{
			if (l == Lies::Along)
				return s == 0 && op != Joining::Subtract;
			if (l == Lies::Against)
				return s == 0 && op == Joining::Subtract;
			return (l == Lies::In) == (op == Joining::Intersect || (op == Joining::Subtract && s == 1));
		};
		changed = {};
		changed.Group = a.FreeGroup();
		const uint32_t smooth = a.FreeSmooth() - 1;
		out.Triangles.clear();
		out.Triangles.reserve(a.Triangles.size() + m_Pieces[0].size() + m_Pieces[1].size());
		out.Points.assign(m_Points.begin(), m_Points.end());
		const bool far[2] = {stays(0, Lies::Out), stays(1, Lies::Out)};
		if (far[0])
			for (size_t i = 0; i < a.Triangles.size(); i++)
				if (!m_Parts[0].Near[i])
					out.Triangles.push_back(a.Triangles[i]);
		changed.Any = !far[0] && out.Triangles.size() != a.Triangles.size();
		std::vector<EditTriangle> made;
		const auto put = [&](int s, const Piece& p)
		{
			const auto& face = m_Parts[s].Faces[p.Face];
			const EditTriangle& from = m_Parts[s].Mesh->Triangles[face.Triangle];
			EditTriangle t = from;
			t.At = p.At;
			const int axis = Steepest(face.Normal);
			const dvec2 c[3] = {Onto(m_Parts[s].Point(face.At[0]), axis, true),
				Onto(m_Parts[s].Point(face.At[1]), axis, true), Onto(m_Parts[s].Point(face.At[2]), axis, true)};
			const double whole = Turn(c[0], c[1], c[2]);
			for (size_t k = 0; k < 3; k++)
			{
				if (const Place& l = m_On[s][p.At[k]]; l.Is == Corner)
				{
					t.Uv[k] = from.Uv[size_t(std::find(face.At.begin(), face.At.end(), l.Id) - face.At.begin())];
					continue;
				}
				const dvec2 q = Onto(m_Points[p.At[k]], axis, true);
				const double x = Turn(c[1], c[2], q) / whole, y = Turn(c[2], c[0], q) / whole, z = 1 - x - y;
				t.Uv[k] = {float(x * from.Uv[0].x + y * from.Uv[1].x + z * from.Uv[2].x),
					float(x * from.Uv[0].y + y * from.Uv[1].y + z * from.Uv[2].y)};
			}
			if (s)
			{
				t.Group += changed.Group;
				t.Smooth += t.Smooth ? smooth : 0;
				if (op == Joining::Subtract)
				{
					std::swap(t.At[1], t.At[2]);
					std::swap(t.Uv[1], t.Uv[2]);
				}
			}
			made.push_back(t);
		};
		for (size_t i = 0, j = 0; i < m_Pieces[0].size(); i = j)
		{
			while (j < m_Pieces[0].size() && m_Pieces[0][j].Face == m_Pieces[0][i].Face)
				++j;
			if (j - i == 1 && stays(0, m_Pieces[0][i].Lies))
			{
				out.Triangles.push_back(a.Triangles[m_Parts[0].Faces[m_Pieces[0][i].Face].Triangle]);
				continue;
			}
			for (const uint32_t p : a.Triangles[m_Parts[0].Faces[m_Pieces[0][i].Face].Triangle].At)
				changed.Points.push_back(p);
			for (size_t k = i; k < j; k++)
				stays(0, m_Pieces[0][k].Lies) ? put(0, m_Pieces[0][k]) : void(changed.Any = true);
		}
		const size_t own = made.size();
		for (const Piece& p : m_Pieces[1])
			if (stays(1, p.Lies))
				put(1, p);
		if (far[1])
			for (size_t i = 0; i < b.Triangles.size(); i++)
			{
				if (m_Parts[1].Near[i])
					continue;
				EditTriangle t = b.Triangles[i];
				for (uint32_t& p : t.At)
					p = m_Same[p];
				t.Group += changed.Group;
				t.Smooth += t.Smooth ? smooth : 0;
				made.push_back(t);
			}
		changed.Any = changed.Any || made.size() > own;
		changed.From = out.Triangles.size();
		out.Triangles.insert(out.Triangles.end(), made.begin(), made.end());
		for (const EditTriangle& t : made)
			changed.Points.insert(changed.Points.end(), t.At.begin(), t.At.end());
		std::sort(changed.Points.begin(), changed.Points.end());
		changed.Points.erase(std::unique(changed.Points.begin(), changed.Points.end()), changed.Points.end());
	}

	struct Area
	{
		std::vector<uint32_t> Points;
		bool Along;
	};
	double m_Eps;
	Part m_Parts[2];
	std::vector<dvec3> m_Points;                                  // a's, b's, and those that were found.
	std::vector<uint32_t> m_Same;                                 // For b's: a's point it is.
	std::vector<Place> m_On[2];                                   // Where on each body a point lies.
	std::vector<uint32_t> m_Joint;                                // The points of both.
	std::vector<std::vector<std::array<uint32_t, 2>>> m_Lines[2]; // Where a face has to be cut.
	std::vector<std::vector<uint32_t>> m_Lying[2];                // Which areas it shares.
	std::vector<Area> m_Areas;
	Pairs m_Shared; // Edges that lie on both.
	std::vector<Piece> m_Pieces[2];
	Extent m_Where; // Where both are.
};

constexpr const char* NotWorkedOut = "the two bodies meet in a way that cannot be worked out";

} // namespace

bool Holds(const EditMesh& body, const dvec3& p)
{
	return Inside(body, {p, p})(p);
}

Result<void> CheckBody(const EditMesh& m)
{
	for (const EditTriangle& t : m.Triangles)
		for (const uint32_t p : t.At)
			if (p >= m.Points.size())
				return Error{"a triangle has a point that is not there"};
	for (const dvec3& p : m.Points)
		if (!std::isfinite(glm::dot(p, p)))
			return Error{"a point is not a number"};
	if (!IsClosed(m))
		return Error{"only closed bodies can be combined, and one of them is open"};
	return {};
}

bool Mix(const EditMesh& a, const EditMesh& b, Joining op, EditMesh& out, Changed& changed, double near)
{
	Extent boxes[2];
	for (int s = 0; s < 2; s++)
		for (const EditTriangle& t : (s ? b : a).Triangles)
			for (const uint32_t p : t.At)
				boxes[s].Add((s ? b : a).Points[p]);
	for (const double part : {1., 0.2, 4., 0.04, 0.6, 0.008})
	{ // What is just as fine as one tolerance is not so for another.
		EditMesh made;
		if (Mixer(a, b, boxes[0], boxes[1], near * part).Run(op, made, changed) && IsClosed(made))
		{
			out = std::move(made);
			return true;
		}
	}
	return false;
}

namespace
{
// Several pieces in one mesh that lie in one another or side by side (they were put together, not united) become one
// body. Not where one is a hollow: there it is not said what is meant.
bool UnitePieces(EditMesh& m, double near)
{
	std::vector<uint32_t> of(m.Points.size());
	std::iota(of.begin(), of.end(), 0);
	const auto root = [&](uint32_t p)
	{
		while (of[p] != p)
			p = of[p] = of[of[p]];
		return p;
	};
	for (const EditTriangle& t : m.Triangles)
	{
		of[root(t.At[1])] = root(t.At[0]);
		of[root(t.At[2])] = root(t.At[0]);
	}
	std::vector<EditMesh> pieces;
	std::vector<size_t> piece(m.Points.size(), SIZE_MAX);
	for (const EditTriangle& t : m.Triangles)
	{
		size_t& i = piece[root(t.At[0])];
		if (i == SIZE_MAX)
		{
			i = pieces.size();
			pieces.push_back({m.Points, {}});
		}
		pieces[i].Triangles.push_back(t);
	}
	if (pieces.size() < 2 ||
		std::any_of(pieces.begin(), pieces.end(), [](const EditMesh& p) { return VolumeOf(p) <= 0; }))
		return false;
	EditMesh all = pieces[0];
	for (size_t i = 1; i < pieces.size(); i++)
	{
		Changed changed;
		const uint32_t above = all.FreeSmooth() - 1;
		if (!Mix(all, pieces[i], Joining::Unite, all, changed, near))
			return false;
		for (EditTriangle& t : all.Triangles)
		{ // They keep the numbers they had.
			if (t.Group >= changed.Group)
				t.Group -= changed.Group;
			if (t.Smooth > above)
				t.Smooth -= above;
		}
	}
	m = std::move(all);
	return true;
}
} // namespace

Result<EditMesh> Combine(const EditMesh& a, const EditMesh& b, Joining op)
{
	double far = 0;
	for (const EditMesh* m : {&a, &b})
	{
		if (const Result<void> good = CheckBody(*m); !good)
			return good.GetError();
		for (const dvec3& p : m->Points)
			far = std::max({far, std::abs(p.x), std::abs(p.y), std::abs(p.z)});
	}
	// Bodies far out in the level touch only as exactly as the floats of their places let them.
	const double near = std::max(1e-5, far * 1.5e-7);
	EditMesh made;
	Changed changed;
	if (!Mix(a, b, op, made, changed, near))
	{
		EditMesh one = a, two = b;
		const bool first = UnitePieces(one, near), second = UnitePieces(two, near);
		if ((!first && !second) || !Mix(one, two, op, made, changed, near))
			return Error{NotWorkedOut};
	}
	Tidy(made, near);
	if (!IsClosed(made))
		return Error{NotWorkedOut};
	return made;
}

} // namespace Engine::Editor::Modelling
