#include "Editor/Commands/MeshArguments.h"

#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Reflect/Value.h"

#include <format>

namespace Engine::Editor
{

namespace Modelling
{

void Describe(EnumBuilder<Form>& type)
{
	type.Name("Form").Value("Box", Form::Box).Value("Sphere", Form::Sphere).Value("Cylinder", Form::Cylinder);
	type.Value("Capsule", Form::Capsule).Value("Cone", Form::Cone).Value("Torus", Form::Torus);
	type.Value("Arrow", Form::Arrow).Value("Rectangle", Form::Rectangle).Value("Disc", Form::Disc);
	type.Value("Stairs", Form::Stairs);
}
void Describe(EnumBuilder<FaceKind>& type)
{
	type.Name("FaceKind").Value("Shape", FaceKind::Shape, "All of it is one");
	type.Value("Sides", FaceKind::Sides).Value("Quads", FaceKind::Quads);
}
void Describe(EnumBuilder<PivotKind>& type)
{
	type.Name("PivotKind").Value("Base", PivotKind::Base).Value("Middle", PivotKind::Middle);
	type.Value("Top", PivotKind::Top);
}
void Describe(EnumBuilder<PathSide>& type)
{
	type.Name("PathSide").Value("Middle", PathSide::Middle).Value("Left", PathSide::Left);
	type.Value("Right", PathSide::Right);
}
void Describe(EnumBuilder<PathCorners>& type)
{
	type.Name("PathCorners").Value("Sharp", PathCorners::Sharp).Value("Round", PathCorners::Round);
	type.Value("Cut", PathCorners::Cut);
}
void Describe(EnumBuilder<FillKind>& type)
{
	type.Name("FillKind").Value("Flat", FillKind::Flat, "The inside of closed ones");
	type.Value("Tube", FillKind::Tube, "Round each line").Value("Ribbon", FillKind::Ribbon, "A band along each line");
}
void Describe(EnumBuilder<Joining>& type)
{
	type.Name("Joining").Value("Unite", Joining::Unite);
	type.Value("Subtract", Joining::Subtract, "What of it lies in the others goes");
	type.Value("Intersect", Joining::Intersect, "Only what lies in all of them stays");
}

void Describe(StructBuilder<PathOptions>& type)
{
	type.Name("PathOptions");
	type.Field("Width", &PathOptions::Width, {.Unit = "m", .Min = 0.001, .Max = 1000});
	type.Field("Height", &PathOptions::Height, {.Note = "0: a flat ribbon", .Unit = "m", .Min = 0, .Max = 1000});
	type.Field("Side", &PathOptions::Side, {.Note = "Where the line is that was drawn, as one walks along it"});
	type.Field("Corners", &PathOptions::Corners);
	type.Field("Radius", &PathOptions::Radius, {.Note = "Of Round and Cut corners", .Unit = "m", .Min = 0});
	type.Field("IsClosed", &PathOptions::IsClosed);
	type.Field("Rise", &PathOptions::Rise,
		{.Note = "How much higher its end is than its beginning: a ramp. Not when it is closed", .Unit = "m"});
}

void Describe(StructBuilder<RevolveOptions>& type)
{
	type.Name("RevolveOptions");
	type.Field("Degrees", &RevolveOptions::Degrees, {.Unit = "degrees", .Min = -36000, .Max = 36000});
	type.Field("Start", &RevolveOptions::Start, {.Unit = "degrees"});
	type.Field("Steps", &RevolveOptions::Steps, {.Note = "Pieces it is made of", .Min = 1, .Max = 1000});
	type.Field("Rise", &RevolveOptions::Rise, {.Note = "Along the axis for each whole turn: a screw", .Unit = "m"});
	type.Field("Smooth", &RevolveOptions::Smooth, {.Note = "Round between the steps"});
	type.Field("Sharp", &RevolveOptions::Sharp,
		{.Note = "Corners of the outline that are sharper stay edges", .Unit = "degrees", .Min = 0, .Max = 180});
	type.Field("Caps", &RevolveOptions::Caps, {.Note = "Closes the ends where it does not go all the way round"});
	type.Field("IsOpen", &RevolveOptions::IsOpen,
		{.Note =
				"Leaves the ends of an outline that does not reach the axis open, instead of closing them towards it"});
}

void Describe(StructBuilder<FillOptions>& type)
{
	type.Name("FillOptions").Field("Kind", &FillOptions::Kind);
	type.Field("Thickness", &FillOptions::Thickness, {.Note = "Of a Flat one", .Unit = "m", .Min = 0});
	type.Field(
		"Radius", &FillOptions::Radius, {.Note = "Of a Tube; half the width of a Ribbon", .Unit = "m", .Min = 0.0001});
	type.Field("Sides", &FillOptions::Sides, {.Note = "Of a Tube", .Min = 3, .Max = 256});
	type.Field("Within", &FillOptions::Within, {.Note = "How near it stays to the line", .Unit = "m", .Min = 0.0001});
}

void Describe(StructBuilder<LineOptions>& type)
{
	type.Name("LineOptions");
	type.Field("Open", &LineOptions::Open, {.Note = "The edges with nothing beyond"});
	type.Field("Between", &LineOptions::Between, {.Note = "Those between two faces"});
	type.Field("Kink", &LineOptions::Kink, {.Note = "Above it there is a corner", .Unit = "degrees", .Min = 0});
	type.Field("IsRound", &LineOptions::IsRound, {.Note = "Runs roundly through the points, else straight"});
}

} // namespace Modelling

namespace MeshCommands
{

template <class T>

void DescribePlacing(StructBuilder<T>& type)
{
	type.Field("Name", static_cast<std::string T::*>(&Placing::Name), {.Note = "Empty: after what it is"});
	type.Field("Parent", static_cast<EntityId T::*>(&Placing::Parent), {.Note = "Null: at the top"});
	type.Field("Position", static_cast<vec3 T::*>(&Placing::Position), {.Note = "In its parent", .Unit = "m"});
	type.Field("Rotation", static_cast<quat T::*>(&Placing::Rotation));
	type.Field("Material", static_cast<AssetId T::*>(&Placing::Material),
		{.Note = "Null: grey, with lines that show how large it is", .AssetKind = "Material"});
	type.Field("Faces", static_cast<FaceKind T::*>(&Placing::Faces), {.Note = "What counts as one face"});
	type.Field("UvMetres", static_cast<float T::*>(&Placing::UvMetres),
		{.Note = "How large a texture lies on it", .Unit = "m", .Min = 0.001});
}

// "Box: Width 1, Depth 1 ...", for each form, so that nobody has to guess.
std::string DescribeMeasures()
{
	std::string out = "An object with those that should not be standard. Lengths are in metres, angles in degrees";
	const std::vector<EnumValue>& forms = TypeOf<Form>().Values;
	for (const EnumValue& form : forms)
	{
		out += std::format(". {}:", form.Name);
		std::string separator = " ";
		for (const Measure& measure : MeasuresOf(static_cast<Form>(form.Value)))
		{
			out += std::exchange(separator, ", ") + measure.Name;
			if (measure.Kind == MeasureKind::Choice)
				for (size_t i = 0; i < measure.Choices.size(); i++)
					out += std::format("{}\"{}\"", i == 0 ? " " : " or ", measure.Choices[i]);
			else if (measure.Kind == MeasureKind::Switch)
				out += measure.Standard != 0 ? " true" : " false";
			else
				out += std::format(" {}", measure.Standard);
		}
	}
	return out;
}

void Describe(StructBuilder<FormArguments>& type)
{
	static const std::string s_Measures = DescribeMeasures();
	type.Name("FormArguments");
	type.Field("Form", &FormArguments::Form, {.IsRequired = true});
	type.Field("Measures", &FormArguments::Measures, {.Note = s_Measures});
	type.Field("Pivot", &FormArguments::Pivot, {.Note = "Which point of it is at its Position"});
	DescribePlacing(type);
}

constexpr const char* s_OnPlane = "Seen from above, X to the right and Y ahead, which is -Z";

void Describe(StructBuilder<ExtrudeArguments>& type)
{
	type.Name("ExtrudeArguments");
	type.Field("Points", &ExtrudeArguments::Points,
		{.Note = "The corners of an outline whose lines do not cross. " + std::string(s_OnPlane), .IsRequired = true});
	type.Field("Holes", &ExtrudeArguments::Holes, {.Note = "Outlines inside it"});
	type.Field("Height", &ExtrudeArguments::Height,
		{.Note = "Below 0 it goes down. 0: only the surface", .Unit = "m", .Min = -1000, .Max = 1000});
	type.Field("RoundBelow", &ExtrudeArguments::RoundBelow,
		{.Note = "Corners that bend less than this are shaded as round", .Unit = "degrees", .Min = 0, .Max = 180});
	DescribePlacing(type);
}

void Describe(StructBuilder<PathArguments>& type)
{
	type.Name("PathArguments");
	type.Field("Points", &PathArguments::Points, {.Note = s_OnPlane, .IsRequired = true});
	type.Field("Look", &PathArguments::Look);
	DescribePlacing(type);
}

void Describe(StructBuilder<RevolveArguments>& type)
{
	type.Name("RevolveArguments");
	type.Field("Points", &RevolveArguments::Points,
		{.Note = "The outline: X is how far from the axis, Y how high. The axis is the entity's own Y axis"});
	type.Field("Spline", &RevolveArguments::Spline,
		{.Note = "In place of Points: an entity with Splines, whose first line is turned where it stands"});
	type.Field("IsClosed", &RevolveArguments::IsClosed, {.Note = "The last point is joined to the first one"});
	type.Field("Turning", &RevolveArguments::Turning);
	DescribePlacing(type);
}

void Describe(StructBuilder<FillArguments>& type)
{
	type.Name("FillArguments");
	type.Field("Splines", &FillArguments::Splines, {.Note = "Entities with Splines", .IsRequired = true});
	type.Field("Look", &FillArguments::Look);
	DescribePlacing(type);
}

constexpr double s_FarthestCell = 100'000;

void Describe(StructBuilder<Cell>& type)
{
	type.Name("Cell").Row();
	type.Field("X", &Cell::X, {.Min = -s_FarthestCell, .Max = s_FarthestCell, .IsRequired = true});
	type.Field("Y", &Cell::Y, {.Min = -s_FarthestCell, .Max = s_FarthestCell, .IsRequired = true});
	type.Field("Z", &Cell::Z, {.Min = -s_FarthestCell, .Max = s_FarthestCell, .IsRequired = true});
}

void Describe(EnumBuilder<Towards>& type)
{
	type.Name("Towards").Value("PlusX", Towards::PlusX).Value("MinusX", Towards::MinusX);
	type.Value("PlusY", Towards::PlusY).Value("MinusY", Towards::MinusY);
	type.Value("PlusZ", Towards::PlusZ).Value("MinusZ", Towards::MinusZ);
}

void Describe(StructBuilder<Block>& type)
{
	type.Name("Block");
	type.Field("From", &Block::From, {.Note = "The cell with its lowest corner", .IsRequired = true});
	type.Field("To", &Block::To,
		{.Note = "Its opposite corner, above From on each axis: [0, 0, 0] to [2, 1, 1] are two cells",
			.IsRequired = true});
	type.Field("IsTaken", &Block::IsTaken, {.Note = "It is taken out of the mesh instead of being added"});
	type.Field("Side", &Block::Side, {.Note = "Which side of it Corners are on"});
	type.Field("Corners", &Block::Corners,
		{.Note = "For ramps, wedges and roofs: how many cells each corner of that Side is away from the opposite side, "
				 "in place of all of them. In the order low low, high low, high high, low high of the two axes that "
				 "follow: Z and X for Y, X and Y for Z, Y and Z for X. So [0, 0, 2, 2] with PlusY rises towards +X",
			.Min = 0});
}

void Describe(StructBuilder<CubesArguments>& type)
{
	type.Name("CubesArguments");
	type.Field("Entity", &CubesArguments::Entity,
		{.Note = "One with an EditableMesh, which is changed. Null: a new one is made, and what follows places it"});
	type.Field("Blocks", &CubesArguments::Blocks,
		{.Note = "One after the other. Cells are counted from the entity's own place along its own axes",
			.IsRequired = true});
	type.Field("CellSize", &CubesArguments::CellSize, {.Unit = "m", .Min = 0.001, .Max = 1000});
	DescribePlacing(type);
}

void Describe(StructBuilder<CombineArguments>& type)
{
	type.Name("CombineArguments");
	type.Field("Entity", &CombineArguments::Entity, {.Note = "The one that is changed", .IsRequired = true});
	type.Field("Others", &CombineArguments::Others, {.IsRequired = true});
	type.Field("How", &CombineArguments::How);
	type.Field("KeepOthers", &CombineArguments::KeepOthers, {.Note = "Else they are deleted"});
}

template <class T>

void DescribeFaces(StructBuilder<T>& type)
{
	type.Field("Entity", static_cast<EntityId T::*>(&FacesArguments::Entity), {.IsRequired = true});
	type.Field("Faces", static_cast<std::vector<uint32_t> T::*>(&FacesArguments::Faces),
		{.Note = "Their Group numbers, as Mesh.Read tells them. Empty: all"});
}

void Describe(StructBuilder<UvArguments>& type)
{
	type.Name("UvArguments");
	DescribeFaces(type);
	type.Field("UvMetres", &UvArguments::UvMetres, {.Unit = "m", .Min = 0.001, .IsRequired = true});
}

void Describe(StructBuilder<PaintArguments>& type)
{
	type.Name("PaintFacesArguments");
	DescribeFaces(type);
	type.Field("Material", &PaintArguments::Material,
		{.Note = "Null: grey, with lines that show how large it is", .AssetKind = "Material"});
}

void Describe(StructBuilder<WriteArguments>& type)
{
	type.Name("WriteMeshArguments");
	type.Field("Entity", &WriteArguments::Entity,
		{.Note = "One with an EditableMesh, whose mesh and materials are replaced. Null: a new one is made"});
	type.Field("Name", &WriteArguments::Name, {.Note = "This and the next three are for a new one"});
	type.Field("Parent", &WriteArguments::Parent);
	type.Field("Position", &WriteArguments::Position, {.Unit = "m"});
	type.Field("Rotation", &WriteArguments::Rotation);
	type.Field("Mesh", &WriteArguments::Mesh, {.IsRequired = true});
	type.Field("Materials", &WriteArguments::Materials,
		{.Note = "What the numbers in the triangles mean. Null: grey, with lines that show how large it is",
			.AssetKind = "Material"});
}

void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadMeshArguments").Field("Entity", &ReadArguments::Entity, {.IsRequired = true});
}

void Describe(StructBuilder<DrawArguments>& type)
{
	type.Name("DrawSplineArguments");
	type.Field("Points", &DrawArguments::Points, {.Note = "Counted from Position"});
	type.Field("IsClosed", &DrawArguments::IsClosed);
	type.Field("IsRound", &DrawArguments::IsRound, {.Note = "It runs roundly through the points, else straight"});
	type.Field("Name", &DrawArguments::Name);
	type.Field("Parent", &DrawArguments::Parent);
	type.Field("Position", &DrawArguments::Position, {.Unit = "m"});
	type.Field("Rotation", &DrawArguments::Rotation);
	type.Field("Lines", &DrawArguments::Lines,
		{.Note = "In place of Points: whole lines, with how each runs through its points"});
}

void Describe(StructBuilder<LinesArguments>& type)
{
	type.Name("LinesOfMeshArguments");
	DescribeFaces(type);
	type.Field("Look", &LinesArguments::Look);
}

} // namespace MeshCommands

} // namespace Engine::Editor
