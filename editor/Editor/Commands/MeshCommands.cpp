#include "Editor/Commands/MeshCommands.h"

#include "Editor/Commands/MeshArguments.h"
#include "Editor/Session.h"
#include "Engine/Assets/Material.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Render/Components.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <optional>

namespace Engine::Editor
{

namespace
{

using namespace MeshCommands;

// --- what several of them need ---

// To the world, in double: a wall that stands a kilometre away has to stay as straight as it is.
dmat4 ExactWorldMatrix(const World& world, Entity entity)
{
	dmat4 out(1.0);
	for (; entity != Entity::None; entity = world.ParentOf(entity))
		if (const Transform* place = world.TryGet<Transform>(entity))
		{
			const glm::dquat turn = glm::normalize(glm::dquat(place->Rotation));
			dmat4 local = glm::mat4_cast(turn);
			for (int i = 0; i < 3; i++)
				local[i] *= double(place->Scale[i]);
			local[3] = glm::dvec4(dvec3(place->Position), 1);
			out = local * out;
		}
	return out;
}

Result<const EditableMesh*> MeshOf(const World& world, Entity entity)
{
	if (const EditableMesh* mesh = world.TryGet<EditableMesh>(entity))
		return mesh;
	return Error{std::format(
		"\"{}\" has no EditableMesh. Mesh.MakeForm and the other Mesh commands make one", world.NameOf(entity))};
}

Result<Entity> FindMesh(const EditContext& edit, EntityId id)
{
	const Result<Entity> entity = edit.Find(id);
	if (!entity)
		return entity;
	if (const Result<const EditableMesh*> mesh = MeshOf(edit.Scene(), *entity); !mesh)
		return mesh.GetError();
	return entity;
}

Json AnswerOf(const World& world, Entity entity, std::string_view remark = {})
{
	const EditableMesh* mesh = world.TryGet<EditableMesh>(entity);
	return Json::MakeObject({{"Entity", world.IdOf(entity).ToText()}, {"Triangles", mesh->Content->Triangles.size()},
		{"Remark", remark.empty() ? Json() : Json(remark)}});
}

// Which number the material has for the triangles of an entity; a new one if nothing there has it yet.
Result<uint16_t> MaterialNumber(std::vector<AssetId>& materials, const EditMesh& mesh, AssetId material)
{
	size_t used = 0;
	for (const EditTriangle& triangle : mesh.Triangles)
		used = std::max<size_t>(used, triangle.Material + size_t(1));
	for (size_t i = 0; i < std::max(used, materials.size()); i++)
		if ((i < materials.size() ? materials[i] : AssetId()) == material)
			return static_cast<uint16_t>(i);
	const size_t number = std::max(used, materials.size());
	if (number >= EditMesh::MostMaterials)
		return Error{std::format("a mesh can have {} materials at most", EditMesh::MostMaterials)};
	materials.resize(number + 1);
	materials[number] = material;
	return static_cast<uint16_t>(number);
}

Result<void> CheckMaterials(const EditContext& edit, std::span<const AssetId> materials)
{
	for (const AssetId id : materials)
		if (id)
			if (const Result<std::shared_ptr<const Material>> good = edit.Assets().Load<Material>(id); !good)
				return good.GetError();
	return {};
}

Result<Entity> MakeEntity(EditContext& edit, const Placing& placing, const char* name)
{
	Entity parent = Entity::None;
	if (placing.Parent)
	{
		const Result<Entity> found = edit.Find(placing.Parent);
		if (!found)
			return found;
		parent = *found;
	}
	const Result<Entity> entity = edit.Create(placing.Name.empty() ? name : placing.Name, parent);
	if (entity)
		edit.SetComponent(*entity, Transform{placing.Position, placing.Rotation, vec3(1)});
	return entity;
}

Result<Entity> MakeWithMesh(
	EditContext& edit, const Placing& placing, const char* name, EditMesh mesh, std::vector<AssetId> materials)
{
	if (const Result<void> good = CheckMaterials(edit, materials); !good)
		return good.GetError();
	const Result<Entity> entity = MakeEntity(edit, placing, name);
	if (!entity)
		return entity;
	while (!materials.empty() && !materials.back())
		materials.pop_back();
	edit.SetComponent(*entity, MeshRenderer{.Mesh = {}, .Materials = std::move(materials)});
	edit.SetMesh(*entity, std::move(mesh));
	return entity;
}

Result<Json> Put(EditContext& edit, const Placing& placing, const char* name, Result<Made> made)
{
	if (!made)
		return made.GetError();
	const Result<Entity> entity = MakeWithMesh(edit, placing, name, std::move(made->Mesh), {placing.Material});
	if (!entity)
		return entity.GetError();
	return AnswerOf(edit.Scene(), *entity, made->Remark);
}

// --- the commands ---

Result<std::vector<double>> ReadMeasures(Form form, const Json& json)
{
	std::vector<double> values = StandardOf(form);
	const std::span<const Measure> measures = MeasuresOf(form);
	if (!json.IsObject())
		return json.ErrorHere(std::format("Measures has to be an object, not {}", json.DescribeValue()));
	for (const Json::Member& member : json.AsObject())
	{
		const auto found = std::ranges::find(measures, member.Name, [](const Measure& each) { return each.Name; });
		std::string names;
		if (found == measures.end())
		{
			for (const Measure& measure : measures)
				names += std::string(names.empty() ? "" : ", ") + measure.Name;
			return member.Value.ErrorHere(
				std::format("a {} has no measure '{}'. It has {}", ToJson(form).AsString(), member.Name, names));
		}
		double& value = values[static_cast<size_t>(found - measures.begin())];
		const auto wrong = [&](std::string_view valid)
		{
			return member.Value.ErrorHere(
				std::format("{} has to be {}, not {}", member.Name, valid, member.Value.DescribeValue()));
		};
		if (found->Kind == MeasureKind::Switch)
		{
			if (!member.Value.IsBool())
				return wrong("true or false");
			value = member.Value.AsBool() ? 1 : 0;
		}
		else if (found->Kind == MeasureKind::Choice)
		{
			for (const char* choice : found->Choices)
				names += std::format("{}\"{}\"", names.empty() ? "" : " or ", choice);
			const auto choice =
				std::ranges::find(found->Choices, member.Value.IsString() ? member.Value.AsString() : std::string(),
					[](const char* each) { return std::string(each); });
			if (choice == found->Choices.end())
				return wrong(names);
			value = static_cast<double>(choice - found->Choices.begin());
		}
		else
		{
			const double number = member.Value.IsNumber() ? member.Value.AsReal() : std::nan("");
			const bool isWhole = found->Kind == MeasureKind::Number;
			if (!(number >= found->Min && number <= found->Max) || (isWhole && number != std::floor(number)))
				return wrong(
					std::format("a {} from {} to {}", isWhole ? "whole number" : "number", found->Min, found->Max));
			value = number;
		}
	}
	return values;
}

Result<Json> MakeForm(EditContext& edit, const FormArguments& arguments)
{
	const Result<std::vector<double>> values = ReadMeasures(arguments.Form, arguments.Measures);
	if (!values)
		return values.GetError();
	MakeOptions how = arguments.Options();
	how.Pivot = arguments.Pivot;
	return Put(edit, arguments, ToJson(arguments.Form).AsString().c_str(),
		Made{Make(arguments.Form, *values, how), RemarkOf(arguments.Form, *values)});
}

// The lines of an entity as they lie in the space that `toSpace` leads to from the world.
Result<std::vector<Spline>> LinesIn(const EditContext& edit, EntityId id, const dmat4& toSpace)
{
	const Result<Entity> entity = edit.Find(id);
	if (!entity)
		return entity.GetError();
	const Splines* splines = edit.Scene().TryGet<Splines>(*entity);
	if (!splines || splines->Lines.empty())
		return Error{std::format(
			"\"{}\" has no line in Splines. Spline.Draw and Spline.FromMesh make some", edit.Scene().NameOf(*entity))};
	const dmat4 way = toSpace * ExactWorldMatrix(edit.Scene(), *entity);
	std::vector<Spline> lines = splines->Lines;
	for (Spline& line : lines)
		for (SplineKnot& knot : line.Knots)
		{
			knot.At = dvec3(way * glm::dvec4(knot.At, 1));
			knot.In = glm::dmat3(way) * knot.In;
			knot.Out = glm::dmat3(way) * knot.Out;
		}
	return lines;
}

// From the world to where a new entity will be.
Result<dmat4> ToPlace(const EditContext& edit, const Placing& placing)
{
	dmat4 parent(1.0);
	if (placing.Parent)
	{
		const Result<Entity> entity = edit.Find(placing.Parent);
		if (!entity)
			return entity.GetError();
		parent = ExactWorldMatrix(edit.Scene(), *entity);
	}
	dmat4 local = glm::mat4_cast(glm::normalize(glm::dquat(placing.Rotation)));
	local[3] = glm::dvec4(dvec3(placing.Position), 1);
	return glm::inverse(parent * local);
}

Result<Json> TurnOutline(EditContext& edit, const RevolveArguments& arguments)
{
	std::vector<dvec3> outline;
	bool isClosed = arguments.IsClosed;
	if (arguments.Spline)
	{
		if (!arguments.Points.empty())
			return Error{"Points and Spline cannot both be given: one of them is the outline"};
		const Result<dmat4> toSpace = ToPlace(edit, arguments);
		if (!toSpace)
			return toSpace.GetError();
		const Result<std::vector<Spline>> lines = LinesIn(edit, arguments.Spline, *toSpace);
		if (!lines)
			return lines.GetError();
		outline = LineOf(lines->front(), 0.01);
		isClosed = lines->front().IsClosed;
	}
	else
		for (const dvec2& point : arguments.Points)
			outline.push_back({point.x, point.y, 0});
	return Put(edit, arguments, "Revolved",
		Revolve(outline, isClosed, dvec3(0.0), dvec3(0, 1, 0), arguments.Turning, arguments.Options()));
}

Result<Json> FillLines(EditContext& edit, const FillArguments& arguments)
{
	const Result<dmat4> toSpace = ToPlace(edit, arguments);
	if (!toSpace)
		return toSpace.GetError();
	std::vector<Spline> lines;
	for (const EntityId id : arguments.Splines)
	{
		const Result<std::vector<Spline>> more = LinesIn(edit, id, *toSpace);
		if (!more)
			return more.GetError();
		lines.insert(lines.end(), more->begin(), more->end());
	}
	return Put(edit, arguments, ToJson(arguments.Look.Kind).AsString().c_str(),
		Fill(lines, arguments.Look, arguments.Options()));
}

// The block as a patch of cells and how far it is pushed.
Result<void> Push(EditMesh& mesh, const Block& block, const std::string& name, float cellSize, PushOptions how)
{
	const std::array from{block.From.X, block.From.Y, block.From.Z}, to{block.To.X, block.To.Y, block.To.Z};
	const auto axis = static_cast<size_t>(block.Side) / 2;
	const bool isPositive = static_cast<size_t>(block.Side) % 2 == 0;
	for (size_t i = 0; i < 3; i++)
		if (to[i] <= from[i])
			return Error{std::format("{}.To has to be above From on each axis, and is not on {}", name, "XYZ"[i])};
	if (!block.Corners.empty() && block.Corners.size() != 4)
		return Error{
			std::format("{}.Corners needs four numbers, one for each corner, not {}", name, block.Corners.size())};
	if (!block.Corners.empty() && std::ranges::all_of(block.Corners, [](int corner) { return corner == 0; }))
		return Error{std::format("{}.Corners are all 0, so there is nothing between them and the other side", name)};

	Patch patch{.Axis = static_cast<int>(axis), .Positive = isPositive};
	for (size_t i = 0; i < 2; i++)
	{
		patch.Lo[i] = from[(axis + 1 + i) % 3];
		patch.Hi[i] = to[(axis + 1 + i) % 3];
	}
	// What is added is pulled out of the side opposite; what is taken is pushed in from the Side itself.
	const int base = isPositive ? from[axis] : to[axis], top = isPositive ? to[axis] : from[axis];
	const int depth = to[axis] - from[axis];
	if (block.Corners.empty())
	{
		patch.Plane = block.IsTaken ? top : base;
		how.Steps = block.IsTaken ? -depth : depth;
	}
	else
	{
		patch.Plane = base;
		how.ByCorners = true;
		for (size_t i = 0; i < 4; i++)
			how.Corners[i] = block.Corners[i];
	}
	const Grid grid{.Base = cellSize, .Power = 0};
	if (block.IsTaken && how.ByCorners)
	{
		Result<EditMesh> left = Combine(mesh, Cubes(grid, patch, how), Joining::Subtract);
		if (!left)
			return Error{std::format("{}: {}", name, left.GetError().Message)};
		mesh = left.Take();
		return {};
	}
	if (const Result<bool> good = Modelling::Push(mesh, grid, patch, how); !good)
		return Error{std::format("{}: {}", name, good.GetError().Message)};
	return {};
}

Result<Json> PutCubes(EditContext& edit, const CubesArguments& arguments)
{
	EditMesh mesh;
	std::vector<AssetId> materials;
	Entity entity = Entity::None;
	if (arguments.Entity)
	{
		const Result<Entity> found = FindMesh(edit, arguments.Entity);
		if (!found)
			return found.GetError();
		entity = *found;
		mesh = *edit.Scene().TryGet<EditableMesh>(entity)->Content;
		if (const MeshRenderer* renderer = edit.Scene().TryGet<MeshRenderer>(entity))
			materials = renderer->Materials;
	}
	const Result<uint16_t> material = MaterialNumber(materials, mesh, arguments.Material);
	if (!material)
		return material.GetError();
	if (const Result<void> good = CheckMaterials(edit, {&arguments.Material, 1}); !good)
		return good.GetError();
	for (size_t i = 0; i < arguments.Blocks.size(); i++)
		if (const Result<void> good = Push(mesh, arguments.Blocks[i], std::format("Blocks[{}]", i), arguments.CellSize,
				{.UvMetres = arguments.UvMetres, .Material = *material});
			!good)
			return good.GetError();
	if (entity == Entity::None)
	{
		if (mesh.IsEmpty())
			return Error{"nothing is left of it. Blocks that are not IsTaken add something"};
		const Result<Entity> made = MakeWithMesh(edit, arguments, "Cubes", std::move(mesh), std::move(materials));
		if (!made)
			return made.GetError();
		return AnswerOf(edit.Scene(), *made);
	}
	edit.SetMesh(entity, std::move(mesh));
	if (const MeshRenderer* renderer = edit.Scene().TryGet<MeshRenderer>(entity);
		renderer && materials != renderer->Materials)
	{
		MeshRenderer changed = *renderer;
		changed.Materials = std::move(materials);
		edit.SetComponent(entity, changed);
	}
	return AnswerOf(edit.Scene(), entity);
}

Result<Json> CombineAll(EditContext& edit, const CombineArguments& arguments)
{
	const Result<Entity> entity = FindMesh(edit, arguments.Entity);
	if (!entity)
		return entity.GetError();
	const World& world = edit.Scene();
	EditMesh mesh = *world.TryGet<EditableMesh>(*entity)->Content;
	const MeshRenderer* renderer = world.TryGet<MeshRenderer>(*entity);
	std::vector<AssetId> materials = renderer ? renderer->Materials : std::vector<AssetId>();
	const dmat4 toSpace = glm::inverse(ExactWorldMatrix(world, *entity));
	std::vector<Entity> others;
	for (const EntityId id : arguments.Others)
	{
		const Result<Entity> other = FindMesh(edit, id);
		if (!other)
			return other.GetError();
		if (*other == *entity || std::ranges::find(others, *other) != others.end())
			return Error{std::format("\"{}\" is named twice", world.NameOf(*other))};
		others.push_back(*other);
		EditMesh added = *world.TryGet<EditableMesh>(*other)->Content;
		Move(added, toSpace * ExactWorldMatrix(world, *other));
		const MeshRenderer* look = world.TryGet<MeshRenderer>(*other);
		std::vector<std::optional<uint16_t>> numbers;
		for (EditTriangle& triangle : added.Triangles)
		{
			const size_t was = triangle.Material;
			numbers.resize(std::max(numbers.size(), was + 1));
			if (!numbers[was])
			{
				const Result<uint16_t> number = MaterialNumber(
					materials, mesh, look && was < look->Materials.size() ? look->Materials[was] : AssetId());
				if (!number)
					return number.GetError();
				numbers[was] = *number;
			}
			triangle.Material = *numbers[was];
		}
		Result<EditMesh> both = Combine(mesh, added, arguments.How);
		if (!both)
			return Error{std::format(
				"\"{}\" and \"{}\": {}", world.NameOf(*entity), world.NameOf(*other), both.GetError().Message)};
		mesh = both.Take();
	}
	edit.SetMesh(*entity, std::move(mesh));
	if (renderer && materials != renderer->Materials)
	{
		MeshRenderer changed = *renderer;
		changed.Materials = std::move(materials);
		edit.SetComponent(*entity, changed);
	}
	if (!arguments.KeepOthers)
		for (const Entity other : others)
		{
			if (world.IsInside(*entity, other))
				return Error{std::format("\"{}\" is inside \"{}\", which would be deleted. KeepOthers keeps it",
					world.NameOf(*entity), world.NameOf(other))};
			if (world.IsAlive(other)) // Not if one that is above it went before.
				edit.Delete(other);
		}
	return AnswerOf(world, *entity);
}

// Those that are named, or all, by their numbers. An error if one of them is not there.
Result<std::vector<uint32_t>> FacesOf(const World& world, Entity entity, std::span<const uint32_t> wanted)
{
	std::vector<uint32_t> all;
	for (const EditTriangle& triangle : world.TryGet<EditableMesh>(entity)->Content->Triangles)
		all.push_back(triangle.Group);
	std::ranges::sort(all);
	all.erase(std::unique(all.begin(), all.end()), all.end());
	if (wanted.empty())
		return all;
	for (const uint32_t face : wanted)
		if (!std::ranges::binary_search(all, face))
			return Error{
				std::format("\"{}\" has no face {}. Mesh.Read tells which there are", world.NameOf(entity), face)};
	std::vector<uint32_t> sorted(wanted.begin(), wanted.end());
	std::ranges::sort(sorted);
	return sorted;
}

Result<Json> LayUv(EditContext& edit, const UvArguments& arguments)
{
	const Result<Entity> entity = FindMesh(edit, arguments.Entity);
	if (!entity)
		return entity.GetError();
	const Result<std::vector<uint32_t>> faces = FacesOf(edit.Scene(), *entity, arguments.Faces);
	if (!faces)
		return faces.GetError();
	EditMesh mesh = *edit.Scene().TryGet<EditableMesh>(*entity)->Content;
	MapUv(mesh, arguments.UvMetres, *faces);
	edit.SetMesh(*entity, std::move(mesh));
	return AnswerOf(edit.Scene(), *entity);
}

Result<Json> PaintFaces(EditContext& edit, const PaintArguments& arguments)
{
	const Result<Entity> entity = FindMesh(edit, arguments.Entity);
	if (!entity)
		return entity.GetError();
	const World& world = edit.Scene();
	const Result<std::vector<uint32_t>> faces = FacesOf(world, *entity, arguments.Faces);
	if (!faces)
		return faces.GetError();
	if (const Result<void> good = CheckMaterials(edit, {&arguments.Material, 1}); !good)
		return good.GetError();
	EditMesh mesh = *world.TryGet<EditableMesh>(*entity)->Content;
	const MeshRenderer* before = world.TryGet<MeshRenderer>(*entity);
	MeshRenderer renderer = before ? *before : MeshRenderer();
	const Result<uint16_t> number = MaterialNumber(renderer.Materials, mesh, arguments.Material);
	if (!number)
		return number.GetError();
	for (EditTriangle& triangle : mesh.Triangles)
		if (std::ranges::binary_search(*faces, triangle.Group))
			triangle.Material = *number;
	edit.SetMesh(*entity, std::move(mesh));
	edit.SetComponent(*entity, renderer);
	return AnswerOf(world, *entity);
}

Result<Json> Write(EditContext& edit, const WriteArguments& arguments)
{
	if (const std::string wrong = WhatIsWrong(*arguments.Mesh); !wrong.empty())
		return Error{std::format("the mesh cannot be used: {}", wrong)};
	if (!arguments.Entity)
	{
		Placing placing;
		placing.Name = arguments.Name;
		placing.Parent = arguments.Parent;
		placing.Position = arguments.Position;
		placing.Rotation = arguments.Rotation;
		const Result<Entity> made = MakeWithMesh(edit, placing, "Mesh", *arguments.Mesh, arguments.Materials);
		if (!made)
			return made.GetError();
		return AnswerOf(edit.Scene(), *made);
	}
	const Result<Entity> entity = FindMesh(edit, arguments.Entity);
	if (!entity)
		return entity.GetError();
	if (const Result<void> good = CheckMaterials(edit, arguments.Materials); !good)
		return good.GetError();
	edit.SetMesh(*entity, *arguments.Mesh);
	const MeshRenderer* before = edit.Scene().TryGet<MeshRenderer>(*entity);
	MeshRenderer renderer = before ? *before : MeshRenderer();
	renderer.Materials = arguments.Materials;
	edit.SetComponent(*entity, renderer);
	return AnswerOf(edit.Scene(), *entity);
}

constexpr size_t s_MostFaces = 200;

Result<Json> ReadMesh(const Session& session, const ReadArguments& arguments)
{
	const World& world = session.Scene();
	const Entity entity = world.Find(arguments.Entity);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", arguments.Entity.ToText())};
	const Result<const EditableMesh*> found = MeshOf(world, entity);
	if (!found)
		return found.GetError();
	const EditMesh& mesh = *(*found)->Content;
	const auto point = [](const dvec3& at) { return Json::MakeArray({at.x, at.y, at.z}); };
	const Extent box = BoxOf(mesh);
	const bool isClosed = IsClosed(mesh);

	struct Face
	{
		size_t Triangles = 0;
		double Area = 0;
		dvec3 Center{0.0}, Normal{0.0};
		uint16_t Material = 0;
	};
	std::map<uint32_t, Face> faces;
	for (const EditTriangle& triangle : mesh.Triangles)
	{
		const dvec3 a = mesh.Points[triangle.At[0]], b = mesh.Points[triangle.At[1]], c = mesh.Points[triangle.At[2]];
		const dvec3 across = glm::cross(b - a, c - a) / 2.0;
		const double area = glm::length(across);
		Face& face = faces[triangle.Group];
		face.Triangles++;
		face.Area += area;
		face.Center += (a + b + c) / 3.0 * area;
		face.Normal += across;
		face.Material = triangle.Material;
	}
	Json list = Json::MakeArray();
	for (const auto& [group, face] : faces)
	{
		if (list.AsArray().size() == s_MostFaces)
			break;
		list.Append(Json::MakeObject({{"Group", group}, {"Triangles", face.Triangles}, {"Area", face.Area},
			{"Center", point(face.Area > 0 ? face.Center / face.Area : face.Center)},
			{"Normal", point(Direction(face.Normal))}, {"Material", face.Material}}));
	}
	const std::string wrong = WhatIsWrong(mesh);
	return Json::MakeObject({{"Points", mesh.Points.size()}, {"Triangles", mesh.Triangles.size()},
		{"IsClosed", isClosed}, {"Volume", isClosed ? Json(VolumeOf(mesh)) : Json()}, {"Area", AreaOf(mesh)},
		{"Min", box.IsEmpty() ? Json() : point(box.Min)}, {"Max", box.IsEmpty() ? Json() : point(box.Max)},
		{"Problem", wrong.empty() ? Json() : Json(wrong)}, {"FaceCount", faces.size()}, {"Faces", std::move(list)}});
}

Result<Json> PutLines(EditContext& edit, const Placing& placing, const char* name, std::vector<Spline> lines)
{
	const Result<Entity> entity = MakeEntity(edit, placing, name);
	if (!entity)
		return entity.GetError();
	const size_t count = lines.size();
	edit.SetComponent(*entity, Splines{std::move(lines)});
	return Json::MakeObject({{"Entity", edit.Scene().IdOf(*entity).ToText()}, {"Lines", count}});
}

Result<Json> Draw(EditContext& edit, const DrawArguments& arguments)
{
	std::vector<Spline> lines = arguments.Lines;
	if (!lines.empty() && !arguments.Points.empty())
		return Error{"a line is either drawn through Points or given in Lines, not both at once"};
	if (lines.empty())
	{
		Spline line{.IsClosed = arguments.IsClosed};
		for (const dvec3& point : arguments.Points)
			line.Knots.push_back({.At = point, .Corner = !arguments.IsRound});
		if (arguments.IsRound)
			Smooth(line);
		lines.push_back(std::move(line));
	}
	for (const Spline& line : lines)
		if (line.Knots.size() < 2)
			return Error{std::format("a line needs two points at least, not {}", line.Knots.size())};
	Placing placing;
	placing.Name = arguments.Name;
	placing.Parent = arguments.Parent;
	placing.Position = arguments.Position;
	placing.Rotation = arguments.Rotation;
	return PutLines(edit, placing, "Spline", std::move(lines));
}

Result<Json> TakeLines(EditContext& edit, const LinesArguments& arguments)
{
	const Result<Entity> entity = FindMesh(edit, arguments.Entity);
	if (!entity)
		return entity.GetError();
	const World& world = edit.Scene();
	const Result<std::vector<uint32_t>> faces = FacesOf(world, *entity, arguments.Faces);
	if (!faces)
		return faces.GetError();
	std::vector<Spline> lines = LinesOf(*world.TryGet<EditableMesh>(*entity)->Content, arguments.Look,
		arguments.Faces.empty() ? std::span<const uint32_t>() : *faces);
	if (lines.empty())
		return Error{std::format("\"{}\" has no such lines there", world.NameOf(*entity))};
	// Beside the mesh and just where it is.
	Placing placing;
	placing.Name = world.NameOf(*entity) + " lines";
	if (const Entity parent = world.ParentOf(*entity); parent != Entity::None)
		placing.Parent = world.IdOf(parent);
	const Transform* place = world.TryGet<Transform>(*entity);
	Result<Json> made = PutLines(edit, placing, "Splines", std::move(lines));
	if (made && place)
		edit.SetComponent(world.Find(*EntityId::Parse(made->Find("Entity")->AsString())), Transform(*place));
	return made;
}

} // namespace

void AddMeshCommands(CommandRegistry& commands, Session& session)
{
	commands.AddEdit<FormArguments>(
		{"Mesh.MakeForm", "Make form",
			"Makes a body by its measures: a box, stairs, an arrow ... The new Entity has an EditableMesh, which the "
			"other Mesh commands can change, combine and cut. A Remark says what one should know about it."},
		MakeForm);
	commands.AddEdit<ExtrudeArguments>({"Mesh.Extrude", "Extrude outline",
										   "Pulls an outline on the ground up into a body: a plate, a house, a floor."},
		[](EditContext& edit, const ExtrudeArguments& arguments)
		{
			return Put(edit, arguments, "Extruded",
				Extrude(
					{arguments.Points, arguments.Holes, arguments.RoundBelow}, arguments.Height, arguments.Options()));
		});
	commands.AddEdit<PathArguments>(
		{"Mesh.ExtrudePath", "Extrude path", "Makes a wall, a road or a ramp along a path on the ground."},
		[](EditContext& edit, const PathArguments& arguments)
		{ return Put(edit, arguments, "Path", ExtrudePath(arguments.Points, arguments.Look, arguments.Options())); });
	commands.AddEdit<RevolveArguments>(
		{"Mesh.Revolve", "Revolve outline",
			"Turns an outline round an axis: a vase, a column, a dome, with Rise a screw or a winding ramp."},
		TurnOutline);
	commands.AddEdit<FillArguments>(
		{"Mesh.FromSplines", "Mesh splines", "Makes a plate, tubes or ribbons of lines: pipes, cables, rails."},
		FillLines);
	commands.AddEdit<CubesArguments>(
		{"Mesh.PutCubes", "Put cubes",
			"Builds with blocks on a grid, as the CubeGrid tool does: adds them to a mesh or takes them out of it. The "
			"quickest way to rooms, doorways, ramps and whole levels. Where walls go on in one plane they become one "
			"face."},
		PutCubes);
	commands.AddEdit<CombineArguments>(
		{"Mesh.Combine", "Combine meshes",
			"Unites closed bodies with one, cuts them out of it, or leaves only what they have in common."},
		CombineAll);
	commands.AddEdit<UvArguments>({"Mesh.MapUv", "Map texture",
									  "Lays the texture anew onto faces, from the side each of them looks to, "
									  "UvMetres to one picture."},
		LayUv);
	commands.AddEdit<PaintArguments>(
		{"Mesh.Paint", "Paint faces", "Gives faces another material, which is added to the MeshRenderer's Materials."},
		PaintFaces);
	commands.AddEdit<WriteArguments>(
		{"Mesh.Write", "Write mesh",
			"Puts a whole mesh into an entity, corner by corner. For shapes that no other command makes."},
		Write);
	commands.AddQuery<ReadArguments>(
		{"Mesh.Read", "Read mesh",
			"What an EditableMesh is like, in its own space: how large, whether it is closed, and its Faces with the "
			"Group numbers other commands ask for, 200 at most. Entity.Read tells every triangle."},
		[&](const ReadArguments& arguments) { return ReadMesh(session, arguments); });
	commands.AddEdit<DrawArguments>(
		{"Spline.Draw", "Draw spline", "Makes an entity with a line through points, for Mesh.FromSplines and others."},
		Draw);
	commands.AddEdit<LinesArguments>(
		{"Spline.FromMesh", "Extract splines",
			"Makes lines of the borders between the faces of a mesh, joined where they go on without branching."},
		TakeLines);
}

} // namespace Engine::Editor
