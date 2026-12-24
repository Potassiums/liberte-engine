#pragma once
// What the commands of MeshCommands.h take.
#include "Editor/Modelling/CubeGrid.h"
#include "Editor/Modelling/Forms.h"
#include "Engine/Core/Json.h"
#include "Engine/Core/Shared.h"
#include "Engine/Reflect/Type.h"

namespace Engine::Editor
{

namespace Modelling
{

void Describe(EnumBuilder<Form>& type);
void Describe(EnumBuilder<FaceKind>& type);
void Describe(EnumBuilder<PivotKind>& type);
void Describe(EnumBuilder<PathSide>& type);
void Describe(EnumBuilder<PathCorners>& type);
void Describe(EnumBuilder<FillKind>& type);
void Describe(EnumBuilder<Joining>& type);
void Describe(StructBuilder<PathOptions>& type);
void Describe(StructBuilder<RevolveOptions>& type);
void Describe(StructBuilder<FillOptions>& type);
void Describe(StructBuilder<LineOptions>& type);

} // namespace Modelling

namespace MeshCommands
{

using namespace Modelling;

struct Placing
{
	std::string Name;
	EntityId Parent;
	vec3 Position{0.0f};
	quat Rotation{1, 0, 0, 0};
	AssetId Material;
	FaceKind Faces = FaceKind::Sides;
	float UvMetres = 1;

	MakeOptions Options() const { return {.Faces = Faces, .UvMetres = UvMetres}; }
};

struct FormArguments : Placing
{
	Modelling::Form Form = Modelling::Form::Box;
	Json Measures = Json::MakeObject();
	PivotKind Pivot = PivotKind::Base;
};
void Describe(StructBuilder<FormArguments>& type);

struct ExtrudeArguments : Placing
{
	std::vector<dvec2> Points;
	std::vector<std::vector<dvec2>> Holes;
	float Height = 1;
	float RoundBelow = 0;
};
void Describe(StructBuilder<ExtrudeArguments>& type);

struct PathArguments : Placing
{
	std::vector<dvec2> Points;
	PathOptions Look;
};

void Describe(StructBuilder<PathArguments>& type);

struct RevolveArguments : Placing
{
	std::vector<dvec2> Points;
	EntityId Spline;
	bool IsClosed = false;
	RevolveOptions Turning;
};

void Describe(StructBuilder<RevolveArguments>& type);

struct FillArguments : Placing
{
	std::vector<EntityId> Splines;
	FillOptions Look;
};

void Describe(StructBuilder<FillArguments>& type);

struct Cell
{
	int X = 0, Y = 0, Z = 0;
};
void Describe(StructBuilder<Cell>& type);

enum class Towards : uint8_t
{
	PlusX,
	MinusX,
	PlusY,
	MinusY,
	PlusZ,
	MinusZ,
};
void Describe(EnumBuilder<Towards>& type);

struct Block
{
	Cell From, To{1, 1, 1};
	bool IsTaken = false;
	Towards Side = Towards::PlusY;
	std::vector<int> Corners;
};
void Describe(StructBuilder<Block>& type);

struct CubesArguments : Placing
{
	EntityId Entity;
	float CellSize = 1;
	std::vector<Block> Blocks;
};
void Describe(StructBuilder<CubesArguments>& type);

struct CombineArguments
{
	EntityId Entity;
	std::vector<EntityId> Others;
	Joining How = Joining::Unite;
	bool KeepOthers = false;
};
void Describe(StructBuilder<CombineArguments>& type);

struct FacesArguments
{
	EntityId Entity;
	std::vector<uint32_t> Faces;
};

struct UvArguments : FacesArguments
{
	float UvMetres = 1;
};
void Describe(StructBuilder<UvArguments>& type);

struct PaintArguments : FacesArguments
{
	AssetId Material;
};
void Describe(StructBuilder<PaintArguments>& type);

struct WriteArguments
{
	EntityId Entity;
	std::string Name = "Mesh";
	EntityId Parent;
	vec3 Position{0.0f};
	quat Rotation{1, 0, 0, 0};
	Shared<EditMesh> Mesh;
	std::vector<AssetId> Materials;
};
void Describe(StructBuilder<WriteArguments>& type);

struct ReadArguments
{
	EntityId Entity;
};
void Describe(StructBuilder<ReadArguments>& type);

struct DrawArguments
{
	std::string Name = "Spline";
	EntityId Parent;
	vec3 Position{0.0f};
	quat Rotation{1, 0, 0, 0};
	std::vector<dvec3> Points;
	bool IsClosed = false;
	bool IsRound = true;
	std::vector<Spline> Lines;
};
void Describe(StructBuilder<DrawArguments>& type);

struct LinesArguments : FacesArguments
{
	LineOptions Look;
};

void Describe(StructBuilder<LinesArguments>& type);

} // namespace MeshCommands

} // namespace Engine::Editor
