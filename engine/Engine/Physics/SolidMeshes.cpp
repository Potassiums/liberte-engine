#include "Engine/Physics/SolidMeshes.h"

#include "Engine/Assets/Mesh.h"
#include "Engine/Math/Outline.h"
#include "Engine/Physics/JoltTypes.h"
#include "Engine/Physics/SolidShape.h"

#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <limits>
#include <set>

namespace Engine
{

namespace
{

constexpr uint32_t s_NoIndex = ~0u;
constexpr size_t s_MostOutlineCorners = 32; // Of a hull in a flat scene.
constexpr float s_LeastScale = 1e-6f;       // What is scaled to less is scaled to nothing.
// How much of what nobody uses at the moment is kept: so many points and triangles, some 200 MB.
constexpr size_t s_MostUnused = 8'000'000;

struct PointHash
{
	size_t operator()(const vec3& point) const
	{
		uint64_t hash = 0xcbf29ce484222325ull;
		for (int i = 0; i < 3; i++)
			hash = (hash ^ std::bit_cast<uint32_t>(point[i])) * 0x9e3779b97f4a7c15ull;
		return static_cast<size_t>(hash ^ hash >> 32);
	}
};

// All that something is made of. Drawing needs a corner several times, for each normal it has. Here it is there once,
// so that Jolt sees which triangles are neighbours and lets things roll over the edges between them.
struct Soup
{
	std::vector<vec3> Points; // Only those that triangles have.
	std::vector<std::array<uint32_t, 3>> Triangles;
	size_t All = 0;                        // Triangles, with those that are no good.
	const MeshSource* WithBones = nullptr; // The first of those that are left out.

	void Add(size_t pointCount, const auto& pointAt, size_t triangleCount, const auto& cornersOf, const mat4& place)
	{
		std::vector<uint32_t> places(pointCount, s_NoIndex);
		const bool isMirrored = glm::determinant(mat3(place)) < 0;
		All += triangleCount;
		for (size_t i = 0; i < triangleCount; i++)
		{
			std::array<uint32_t, 3> corners = cornersOf(i);
			bool isGood = true;
			for (uint32_t& corner : corners)
			{
				if (corner >= pointCount)
				{
					isGood = false;
					break;
				}
				uint32_t& known = places[corner];
				if (known == s_NoIndex)
				{
					const vec3 point = vec3(place * vec4(pointAt(corner), 1)) + 0.0f; // There is no -0 then.
					if (!IsSound(point))
					{
						isGood = false;
						break;
					}
					const auto [found, isNew] = m_Known.try_emplace(point, static_cast<uint32_t>(Points.size()));
					if (isNew)
						Points.push_back(point);
					known = found->second;
				}
				corner = known;
			}
			if (!isGood)
				continue;
			if (isMirrored)
				std::swap(corners[1], corners[2]);
			Triangles.push_back(corners);
		}
	}

private:
	std::unordered_map<vec3, uint32_t, PointHash> m_Known;
};

struct Split
{
	Placement At;
	bool IsSkewed = false; // It cannot be told by a scale and a turn.
	bool IsEven = false;   // As large in each direction as in the others.
	bool IsNothing = false;
};
Split SplitPlace(const mat4& place)
{
	Split out{FromMatrix(place)};
	const vec3 scale = glm::abs(out.At.Scale);
	const float most = std::max({scale.x, scale.y, scale.z}), least = std::min({scale.x, scale.y, scale.z});
	const mat3 there(place), back = glm::mat3_cast(out.At.Rotation);
	for (int i = 0; i < 3; i++)
		out.IsSkewed |= glm::distance(there[i], back[i] * out.At.Scale[i]) > most * 1e-4f;
	out.IsEven = most - least <= most * 1e-3f;
	out.IsNothing = !(least >= s_LeastScale);
	return out;
}

// Without what only rounding has made different, so that those that are meant to be equal are.
mat4 Rounded(const mat4& place)
{
	const auto round = [](float value, float most, int bits)
	{
		const float step = std::ldexp(1.0f, std::ilogb(most) - bits);
		return std::round(value / step) * step + 0.0f;
	};
	float size = 1e-20f;
	for (int column = 0; column < 3; column++)
		for (int row = 0; row < 3; row++)
			size = std::max(size, std::abs(place[column][row]));
	const vec3 at = glm::abs(vec3(place[3]));
	const float far = std::max({size, at.x, at.y, at.z});
	mat4 out(1);
	for (int row = 0; row < 3; row++)
	{
		for (int column = 0; column < 3; column++)
			out[column][row] = round(place[column][row], size, 17);
		out[3][row] = round(place[3][row], far, 20);
	}
	return out;
}

std::shared_ptr<const JPH::Shape> Hold(const JPH::Shape& shape)
{
	shape.AddRef();
	return {&shape, [](const JPH::Shape* held) { held->Release(); }};
}

// Jolt's own limits are meant for things of some metres.
void ChooseUnit(SolidMesh& mesh)
{
	const vec3 half = mesh.Box.HalfSize(), middle = mesh.Box.Center();
	const float size = std::max({half.x, half.y, half.z});
	if (size > 0 && (size < 0.1f || size > 1000))
		mesh.Unit = std::ldexp(1.0f, std::ilogb(size));
	if (glm::length(middle) > size * 4)
		mesh.Origin = middle;
}

const char* const s_IsFlat =
	"its mesh is flat, and there is no hull around what has no thickness. Take a Mesh or a Box";

Result<JPH::RefConst<JPH::ConvexHullShape>> HullAround(const JPH::Array<JPH::Vec3>& points, float size, float rounding)
{
	JPH::ConvexHullShapeSettings settings(points, rounding);
	std::string problem;
	// What is no more than this out of the hull does not count. Some clouds of points need more of it.
	for (const float tolerance : {1.0f, 4.0f, 16.0f})
	{
		settings.mHullTolerance = std::min(1e-3f, size * 1e-3f) * tolerance;
		settings.ClearCachedResult();
		const JPH::Shape::ShapeResult made = settings.Create();
		if (made.IsValid())
			return JPH::RefConst<JPH::ConvexHullShape>(static_cast<const JPH::ConvexHullShape*>(made.Get().GetPtr()));
		problem = made.GetError();
	}
	return Error{problem};
}

Result<void> MakeHull(const Soup& soup, bool isLight, SolidMesh& out)
{
	ChooseUnit(out);
	const vec3 half = out.Box.HalfSize() / out.Unit;
	const float size = std::max({half.x, half.y, half.z});
	JPH::Array<JPH::Vec3> corners;
	corners.reserve(soup.Points.size());
	for (const vec3& point : soup.Points)
		corners.push_back(ToJolt((point - out.Origin) / out.Unit));
	if (corners.size() < 4)
		return Error{s_IsFlat};
	Result<JPH::RefConst<JPH::ConvexHullShape>> hull = HullAround(corners, size, 0);
	if (!hull)
		return Error{s_IsFlat}; // All of them on a line or in one place.

	const JPH::Vec3 middle = (*hull)->GetCenterOfMass();
	corners.clear();
	out.Points.clear();
	for (JPH::uint i = 0; i < (*hull)->GetNumPoints(); i++)
	{
		corners.push_back((*hull)->GetPoint(i) + middle);
		out.Points.push_back(FromJolt(corners.back()) * out.Unit + out.Origin);
	}
	for (const JPH::Plane& side : (*hull)->GetPlanes())
	{
		float farthest = 0;
		for (JPH::uint i = 0; i < (*hull)->GetNumPoints(); i++)
			farthest = std::max(farthest, -side.SignedDistance((*hull)->GetPoint(i)));
		out.Sides.emplace_back(FromJolt(side.GetNormal()), farthest * out.Unit);
	}
	std::vector<JPH::uint> face(256);
	for (JPH::uint i = 0; i < (*hull)->GetNumFaces(); i++)
	{
		const JPH::uint count = (*hull)->GetFaceVertices(i, static_cast<JPH::uint>(face.size()), face.data());
		for (JPH::uint j = 0; j < count; j++)
			if (const JPH::uint from = face[j], to = face[(j + 1) % count]; from < to) // The neighbour has it as well.
				out.Edges.push_back({from, to});
	}
	const float thickness = out.Thickness(vec3(1)) / out.Unit;
	if (!(thickness > size * 1e-4f))
		return Error{s_IsFlat};

	// Now it is known how much its corners can be rounded, and of what few points it is made.
	hull = HullAround(corners, size, std::min(JPH::cDefaultConvexRadius, thickness * 0.05f));
	if (!hull)
		return Error{"no hull can be made around its mesh: " + hull.GetError().Message};
	const_cast<JPH::ConvexHullShape*>(hull->GetPtr())->SetDensity(isLight ? 1e-3f : 1000.0f);
	out.Shape = Hold(**hull);
	return {};
}

// Of the first so many points. Returns how many of the triangles are good.
Result<size_t> MakeTriangles(std::vector<std::array<uint32_t, 3>> triangles, size_t points, SolidMesh& out)
{
	ChooseUnit(out);
	JPH::VertexList corners;
	corners.reserve(points);
	for (size_t i = 0; i < points; i++)
		ToJolt((out.Points[i] - out.Origin) / out.Unit).StoreFloat3(&corners.emplace_back());
	JPH::IndexedTriangleList list;
	list.reserve(triangles.size());
	for (const auto& [a, b, c] : triangles)
		list.emplace_back(a, b, c, 0);
	const JPH::MeshShapeSettings settings(std::move(corners), std::move(list)); // Leaves out what has no area.
	if (settings.mIndexedTriangles.empty())
		return Error{"none of the triangles of its mesh has an area"};
	const JPH::Shape::ShapeResult made = settings.Create();
	if (made.HasError())
		return Error{std::format("its mesh cannot be made solid: {}", std::string_view(made.GetError()))};
	out.Shape = Hold(*made.Get());
	triangles.clear();
	for (const JPH::IndexedTriangle& triangle : settings.mIndexedTriangles)
		triangles.push_back({triangle.mIdx[0], triangle.mIdx[1], triangle.mIdx[2]});
	out.Triangles = std::move(triangles);
	return out.Triangles.size();
}

// What one sees of the triangles from the front, as walls that stand on the plane of X and Y all along its border. A
// border between two pieces that lie side by side is none.
Result<void> MakeWalls(const Soup& soup, SolidMesh& out)
{
	constexpr float grid = 8192; // Points nearer to each other than an eighth of a millimetre are the same.
	std::vector<uint32_t> places;
	std::vector<glm::i64vec2> spots;
	std::unordered_map<vec3, uint32_t, PointHash> known;
	std::vector<vec2> corners;
	for (const vec3& point : soup.Points)
	{
		const vec2 spot = glm::round(vec2(point) * grid) + 0.0f;
		const auto [found, isNew] = known.try_emplace(vec3(spot, 0), static_cast<uint32_t>(corners.size()));
		if (isNew)
		{
			corners.emplace_back(point);
			spots.emplace_back(spot);
		}
		places.push_back(found->second);
	}
	std::vector<SolidMesh::Line> edges;
	// A sheet that shows its back is seen all the same.
	for (const int64_t facing : {1, -1})
	{
		for (std::array<uint32_t, 3> triangle : soup.Triangles)
		{
			for (uint32_t& corner : triangle)
				corner = places[corner];
			const glm::i64vec2 a = spots[triangle[1]] - spots[triangle[0]], b = spots[triangle[2]] - spots[triangle[0]];
			if ((a.x * b.y - a.y * b.x) * facing <= 0)
				continue;
			if (facing < 0)
				std::swap(triangle[1], triangle[2]);
			for (size_t i = 0; i < 3; i++)
				edges.push_back({triangle[i], triangle[(i + 1) % 3]});
		}
		if (!edges.empty())
			break;
	}
	if (edges.empty())
		return Error{
			"its mesh has no area when it is seen from the front, as everything in a flat scene is. Take a Box"};
	std::ranges::sort(edges);
	edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
	std::vector<SolidMesh::Line> border;
	for (const SolidMesh::Line& edge : edges)
		if (!std::ranges::binary_search(edges, SolidMesh::Line{edge[1], edge[0]}))
			border.push_back(edge);

	const vec3 half = out.Box.HalfSize();
	const float depth = std::max({half.x, half.y, s_SmallestSolid}); // As everything there: see SolidShape.cpp.
	const auto count = static_cast<uint32_t>(corners.size());
	out.Points.clear();
	for (const float z : {-depth, depth, 0.0f}) // The last ones are only for its lines.
		for (const vec2& corner : corners)
			out.Points.emplace_back(corner, z);
	std::vector<std::array<uint32_t, 3>> triangles;
	for (const auto& [from, to] : border)
	{
		triangles.push_back({from, to, to + count});
		triangles.push_back({from, to + count, from + count});
		out.Edges.push_back({from + 2 * count, to + 2 * count});
	}
	out.Box.Min.z = -depth;
	out.Box.Max.z = depth;
	const Result<size_t> made = MakeTriangles(std::move(triangles), 2 * size_t(count), out);
	return made ? Result<void>() : made.GetError();
}

std::string NameOf(const AssetView& assets, const MeshSource& source)
{
	const AssetEntry* entry = source.Asset ? assets.Find(source.Asset) : nullptr;
	return entry ? std::format("the mesh \"{}\"", entry->Name) : "its modelled mesh";
}

} // namespace

// --- which meshes ---

MeshFinder::MeshFinder(const World& world)
	: m_World(world),
	  m_Transforms(world),
	  m_Renderers(world),
	  m_Edited(world),
	  m_Colliders(world),
	  m_Bodies(world),
	  m_Characters(world)
{
}

void MeshFinder::Find(Entity entity, const Collider& collider, std::vector<MeshSource>& out) const
{
	out.clear();
	if (collider.Mesh)
		out.push_back({.Asset = collider.Mesh, .IsNamed = true});
	else
		Add(entity, mat4(1), out);
}

void MeshFinder::Add(Entity entity, const mat4& place, std::vector<MeshSource>& out) const
{
	if (const MeshRenderer* renderer = m_Renderers.TryGet(entity))
	{
		if (renderer->Mesh)
			out.push_back({.Asset = renderer->Mesh, .Place = place});
		else if (const EditableMesh* edited = m_Edited.TryGet(entity); edited && edited->Content.Pointer())
			out.push_back({.Edited = edited->Content.Pointer(), .Place = place});
	}
	// Only from one to the next, and not from where they are in the world, so that it comes out exactly the same for
	// all that were placed from one model.
	for (const Entity child : m_World.ChildrenOf(entity))
	{
		if (m_Colliders.TryGet(child) || m_Bodies.TryGet(child) || m_Characters.TryGet(child))
			continue;
		const Transform* transform = m_Transforms.TryGet(child);
		Add(child, transform ? MultiplyPlaces(place, LocalMatrix(*transform)) : place, out);
	}
}

// --- what they are ---

float SolidMesh::Thickness(const vec3& scale) const
{
	float least = std::numeric_limits<float>::max();
	for (const vec4& side : Sides)
		least = std::min(least, side.w / glm::length(vec3(side) / scale));
	return least;
}

namespace
{

// Round things have many long edges close beside each other, where they are hardly bent. A line for each would run
// together into one spot, so there are only as many as can be told apart.
class LineBundles
{
public:
	static constexpr float s_Bent = 0.94f; // The cosine of 20 degrees. What is bent more has all its lines.

	bool HasRoom(const vec3& from, const vec3& to)
	{
		const float length = glm::distance(from, to);
		if (!(length > 0))
			return false;
		const float cell = std::exp2(std::floor(std::log2(length))) / 4;
		const glm::i64vec3 at(glm::floor((from + to) * 0.5f / cell));
		return m_Taken.insert({at.x, at.y, at.z, std::ilogb(cell)}).second;
	}

private:
	std::set<std::array<int64_t, 4>> m_Taken;
};

} // namespace

std::vector<SolidMesh::Line> SolidMesh::LinesOfHull() const
{
	std::vector<float> ends; // How far each side is from the middle of all.
	for (const vec4& side : Sides)
	{
		float end = std::numeric_limits<float>::lowest();
		for (const vec3& point : Points)
			end = std::max(end, glm::dot(vec3(side), point));
		ends.push_back(end);
	}
	const float near = glm::length(Box.Max - Box.Min) * 1e-4f;
	LineBundles bundles;
	std::vector<Line> out;
	for (const Line& edge : Edges)
	{
		std::vector<vec3> beside; // The two sides that meet there.
		for (size_t i = 0; i < Sides.size(); i++)
			if (glm::dot(vec3(Sides[i]), Points[edge[0]]) > ends[i] - near &&
				glm::dot(vec3(Sides[i]), Points[edge[1]]) > ends[i] - near)
				beside.emplace_back(Sides[i]);
		const bool isBent = beside.size() != 2 || glm::dot(beside[0], beside[1]) < LineBundles::s_Bent;
		if (isBent || bundles.HasRoom(Points[edge[0]], Points[edge[1]]))
			out.push_back(edge);
	}
	return out;
}

const std::vector<SolidMesh::Line>& SolidMesh::Lines() const
{
	if (!m_Lines.empty())
		return m_Lines;
	if (Triangles.empty() && !Sides.empty())
		return m_Lines = LinesOfHull();
	if (Triangles.empty() || !Edges.empty())
		return Edges;
	struct Side
	{
		Line Between;
		uint32_t Triangle;
	};
	std::vector<Side> sides;
	std::vector<vec3> normals;
	std::vector<float> areas; // Twice that.
	for (const std::array<uint32_t, 3>& triangle : Triangles)
	{
		const vec3 normal =
			glm::cross(Points[triangle[1]] - Points[triangle[0]], Points[triangle[2]] - Points[triangle[0]]);
		for (size_t i = 0; i < 3; i++)
		{
			const uint32_t from = triangle[i], to = triangle[(i + 1) % 3];
			sides.push_back({{std::min(from, to), std::max(from, to)}, static_cast<uint32_t>(normals.size())});
		}
		areas.push_back(glm::length(normal));
		normals.push_back(normal / std::max(areas.back(), 1e-20f));
	}
	std::ranges::sort(sides, {}, [](const Side& side) { return std::pair(side.Between, side.Triangle); });
	struct Found
	{
		float Flatness; // 1: it is not bent at all there.
		bool IsNarrow;  // What lies beside it is much shorter across than along.
		Line Between;
	};
	std::vector<Found> lines;
	for (size_t i = 0; i < sides.size();)
	{
		size_t next = i + 1;
		while (next < sides.size() && sides[next].Between == sides[i].Between)
			next++;
		const float flatness =
			next - i == 2 ? glm::dot(normals[sides[i].Triangle], normals[sides[i + 1].Triangle]) : -2.0f;
		const vec3 way = Points[sides[i].Between[1]] - Points[sides[i].Between[0]];
		lines.push_back({flatness, areas[sides[i].Triangle] < glm::dot(way, way) / 4, sides[i].Between});
		i = next;
	}
	std::ranges::stable_sort(lines, {}, &Found::Flatness);
	LineBundles bundles;
	for (const auto& [flatness, isNarrow, line] : lines)
		if (flatness < LineBundles::s_Bent || !isNarrow || bundles.HasRoom(Points[line[0]], Points[line[1]]))
			m_Lines.push_back(line);
	return m_Lines;
}

// --- making and keeping them ---

SolidMeshes::SolidMeshes(AssetView& assets)
	: m_Assets(assets)
{
	PrepareJolt();
}

Result<std::shared_ptr<const SolidMesh>> SolidMeshes::Get(Form form, std::span<const Piece> pieces)
{
	std::string key(1, static_cast<char>(form));
	const auto add = [&](const auto& value) { key.append(reinterpret_cast<const char*>(&value), sizeof(value)); };
	for (const Piece& piece : pieces)
	{
		uint64_t edition = reinterpret_cast<uint64_t>(piece.Source->Edited.get());
		if (!piece.Source->Edited)
		{
			const AssetEntry* entry = m_Assets.Find(piece.Source->Asset);
			if (!entry)
				return Error{std::format("its mesh {} is not there any more", piece.Source->Asset.ToText())};
			edition = entry->Version;
		}
		add(piece.Source->Asset.Value);
		add(edition);
		add(piece.Source->IsNamed);
		add(piece.Place);
	}
	m_Uses++;
	if (const auto found = m_Kept.find(key); found != m_Kept.end())
	{
		// Another one may have come to lie where an old one was.
		if (std::ranges::none_of(found->second.Edited, [](const auto& edited) { return edited.expired(); }))
		{
			found->second.LastUse = m_Uses;
			if (!found->second.Solid)
				return Error{found->second.Problem};
			return found->second.Solid;
		}
		m_Kept.erase(found);
	}

	m_MadeCount++;
	Kept kept{.LastUse = m_Uses};
	Soup soup;
	for (const Piece& piece : pieces)
	{
		if (const std::shared_ptr<const EditMesh>& edited = piece.Source->Edited)
		{
			kept.Edited.push_back(edited);
			soup.Add(
				edited->Points.size(), [&](uint32_t at) { return vec3(edited->Points[at]); }, edited->Triangles.size(),
				[&](size_t at) { return edited->Triangles[at].At; }, piece.Place);
			continue;
		}
		const Result<std::shared_ptr<const Mesh>> loaded = m_Assets.Load<Mesh>(piece.Source->Asset);
		if (!loaded)
			return Error{"its mesh cannot be read: " + loaded.GetError().Describe()};
		const Mesh& mesh = **loaded;
		if (!mesh.Skin.empty() && !piece.Source->IsNamed)
		{
			if (!soup.WithBones)
				soup.WithBones = piece.Source;
			continue;
		}
		soup.Add(
			mesh.Positions.size(), [&](uint32_t at) { return mesh.Positions[at]; }, mesh.Indices.size() / 3,
			[&](size_t at)
			{ return std::array{mesh.Indices[at * 3], mesh.Indices[at * 3 + 1], mesh.Indices[at * 3 + 2]}; },
			piece.Place);
	}

	auto solid = std::make_shared<SolidMesh>();
	for (const vec3& point : soup.Points)
		solid->Box.Add(point);
	size_t good = soup.Triangles.size();
	const auto make = [&]() -> Result<void>
	{
		if (soup.All == 0 && soup.WithBones)
			return Error{"its mesh is moved by bones, and what is solid cannot follow them. Take a Capsule, or name "
						 "another Mesh"};
		if (soup.All == 0)
			return Error{"its mesh is empty"};
		if (soup.Triangles.empty())
			return Error{"its mesh has no triangle whose corners are anywhere"};
		if (form == Form::Hull || form == Form::LightHull)
			return MakeHull(soup, form == Form::LightHull, *solid);
		if (form == Form::Walls)
			return MakeWalls(soup, *solid);
		if (form == Form::Outline)
		{
			solid->Outline = OutlineAround({soup.Points.begin(), soup.Points.end()}, s_MostOutlineCorners);
			return solid->Outline.size() < 3 ? Result<void>(Error{s_IsFlat}) : Result<void>();
		}
		solid->Points = std::move(soup.Points);
		const Result<size_t> made = MakeTriangles(std::move(soup.Triangles), solid->Points.size(), *solid);
		if (!made)
			return made.GetError();
		good = *made;
		return {};
	};
	if (const Result<void> made = make(); !made)
		kept.Problem = made.GetError().Message;
	else
	{
		if (good < soup.All)
			solid->Remark =
				std::format("{} of the {} triangles of {} have no area, or are there twice, and are left out",
					soup.All - good, soup.All, NameOf(m_Assets, *pieces[0].Source));
		else if (soup.WithBones)
			solid->Remark = std::format("{} is moved by bones, which nothing solid can follow, and is left out",
				NameOf(m_Assets, *soup.WithBones));
		kept.Solid = std::move(solid);
	}
	DropOld();
	const Kept& now = m_Kept.insert_or_assign(std::move(key), std::move(kept)).first->second;
	if (!now.Solid)
		return Error{now.Problem};
	return now.Solid;
}

void SolidMeshes::DropOld()
{
	std::erase_if(m_Kept, [](const auto& entry)
		{ return std::ranges::any_of(entry.second.Edited, [](const auto& edited) { return edited.expired(); }); });
	const auto sizeOf = [](const Kept& kept)
	{ return kept.Solid ? 100 + kept.Solid->Points.size() + kept.Solid->Triangles.size() : 100; };
	std::vector<std::pair<uint64_t, const std::string*>> unused;
	size_t size = 0;
	for (const auto& [key, kept] : m_Kept)
		if (!kept.Solid || !kept.Solid->Shape || kept.Solid->Shape->GetRefCount() <= 1)
		{
			unused.emplace_back(kept.LastUse, &key);
			size += sizeOf(kept);
		}
	if (size <= s_MostUnused)
		return;
	std::ranges::sort(unused);
	for (const auto& [use, key] : unused)
	{
		const auto found = m_Kept.find(*key);
		size -= sizeOf(found->second);
		m_Kept.erase(found);
		if (size <= s_MostUnused / 2)
			break;
	}
}

Result<std::vector<PlacedMesh>> SolidMeshes::Make(const Order& order, std::span<const MeshSource> sources)
{
	if (sources.empty())
		return Error{
			"its Collider is made from a mesh, but it shows none. Name one in its Mesh, or take another Shape"};
	const Split whole = SplitPlace(order.Place);
	const Error nothing{"its Collider is scaled to nothing"};
	if (whole.IsNothing)
		return nothing;
	const bool isHull = order.Shape == ColliderShape::Convex;
	std::vector<PlacedMesh> out;
	std::vector<Piece> pieces;

	if (order.IsFlat)
	{
		// Everything is seen along the world's Z. What it is turned by around that does not change how it looks, so it
		// is left out here and done afterwards, and one that rolls about is made once.
		const quat rotation = glm::normalize(order.Stand * whole.At.Rotation);
		const quat around = glm::angleAxis(2 * std::atan2(rotation.z, rotation.w), vec3(0, 0, 1));
		const mat3 turned = glm::mat3_cast(glm::inverse(around) * order.Stand);
		for (const MeshSource& source : sources)
		{
			const mat4 place = MultiplyPlaces(order.Place, source.Place);
			mat4 seen(turned * mat3(place));
			seen[3] = vec4(turned * vec3(place[3] - order.Place[3]), 1);
			pieces.push_back({&source, Rounded(seen)});
		}
		Result<std::shared_ptr<const SolidMesh>> made = Get(isHull ? Form::Outline : Form::Walls, pieces);
		if (!made)
			return made.GetError();
		vec3 at = order.Stand * whole.At.Position;
		at.z = 0;
		const quat back = glm::inverse(order.Stand);
		out.push_back({made.Take(), back * at, glm::normalize(back * around)});
		return out;
	}

	if (isHull)
	{
		const Form form = order.IsLight ? Form::LightHull : Form::Hull;
		const Split only = SplitPlace(MultiplyPlaces(order.Place, sources[0].Place));
		PlacedMesh placed;
		if (sources.size() == 1 && !only.IsSkewed && !only.IsNothing)
		{
			pieces.push_back({&sources[0]});
			placed = {nullptr, only.At.Position, only.At.Rotation, only.At.Scale};
		}
		else
		{
			placed = {nullptr, whole.At.Position, whole.At.Rotation, whole.IsSkewed ? vec3(1) : whole.At.Scale};
			const mat4 toWhole =
				glm::inverse(ToMatrix({.Position = whole.At.Position, .Rotation = whole.At.Rotation})) * order.Place;
			for (const MeshSource& source : sources)
				pieces.push_back(
					{&source, Rounded(whole.IsSkewed ? MultiplyPlaces(toWhole, source.Place) : source.Place)});
		}
		Result<std::shared_ptr<const SolidMesh>> made = Get(form, pieces);
		if (!made)
			return made.GetError();
		placed.Solid = made.Take();
		out.push_back(std::move(placed));
		return out;
	}

	std::string problem;
	for (const MeshSource& source : sources)
	{
		const mat4 place = MultiplyPlaces(order.Place, source.Place);
		const Split split = SplitPlace(place);
		if (split.IsNothing)
			continue;
		Piece piece{&source};
		PlacedMesh placed{nullptr, split.At.Position, split.At.Rotation, split.At.Scale};
		// Which edges stand out so much that something can catch on them depends on how the mesh is stretched.
		if (split.IsSkewed || !split.IsEven)
		{
			piece.Place = Rounded(mat4(glm::transpose(glm::mat3_cast(split.At.Rotation)) * mat3(place)));
			placed.Scale = vec3(1);
		}
		Result<std::shared_ptr<const SolidMesh>> made = Get(Form::Triangles, std::span(&piece, 1));
		if (made)
		{
			placed.Solid = made.Take();
			out.push_back(std::move(placed));
		}
		else if (problem.empty())
			problem = made.GetError().Message;
	}
	if (out.empty())
		return problem.empty() ? nothing : Error{problem};
	return out;
}

} // namespace Engine
