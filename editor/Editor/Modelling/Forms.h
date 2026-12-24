#pragma once
// Bodies made by their measures (box, sphere, stairs ...) and by what is drawn: polygons and paths that are pulled up,
// outlines that are turned round an axis, lines that are filled.
//
// What is drawn on a plane has x to the right and y ahead: y becomes -z.
#include "Editor/Modelling/MeshTools.h"

namespace Engine::Editor::Modelling
{

enum class Form : uint8_t
{
	Box,
	Sphere,
	Cylinder,
	Capsule,
	Cone,
	Torus,
	Arrow,
	Rectangle,
	Disc,
	Stairs,
	Count,
};

enum class MeasureKind : uint8_t
{
	Length, // Metres.
	Angle,  // Degrees.
	Number, // A whole one.
	Switch, // 0 or 1.
	Choice, // One of Choices, from 0.
};
// One of a form's measures: the panel shows those of every form with the same code.
struct Measure
{
	MeasureKind Kind = MeasureKind::Length;
	const char* Name = "";  // "Width"
	const char* Title = ""; // "Width Subdivisions"
	const char* Note = "";
	double Standard = 1, Min = 0, Max = 0, Step = 0;
	std::vector<const char*> Choices;
};
std::span<const Measure> MeasuresOf(Form form);
std::vector<double> StandardOf(Form form);
// Whether this one counts with the others as they are (a curve's angle only for curved stairs).
bool DoesCount(Form form, std::span<const double> values, size_t measure);
// What there is to know about these values, or "": how much room there is between two turns of a spiral.
std::string RemarkOf(Form form, std::span<const double> values);

enum class FaceKind : uint8_t // What is one face.
{
	Shape, // All of it.
	Sides,
	Quads,
};
enum class PivotKind : uint8_t // Where the point lies it is placed by: y 0 is there, x and z in its middle.
{
	Base,
	Middle,
	Top,
};
struct MakeOptions
{
	FaceKind Faces = FaceKind::Sides;
	PivotKind Pivot = PivotKind::Base;
	double UvMetres = 1; // To one picture.
	uint16_t Material = 0;
};
// Closed where the form has an inside (all but Rectangle and Disc, which look up). Values out of range are brought into
// it.
EditMesh Make(Form form, std::span<const double> values, const MakeOptions& how = {});

struct Made
{
	EditMesh Mesh;
	std::string Remark; // What one should know about it, or "".
};

// --- drawn on a plane ---
struct Outline // No line crosses another; which way round does not matter.
{
	std::vector<dvec2> Points;
	std::vector<std::vector<dvec2>> Holes;
	double Round = 0; // Degrees: corners that bend less than this are round, not edges.
};
std::string WhatIsWrong(const Outline& outline); // "": it can be used.
// Below 0 it goes down; with 0 it is only the surface.
Result<Made> Extrude(const Outline& outline, double height, const MakeOptions& how);

enum class PathSide : uint8_t // Of the line that was drawn, seen by who walks along it.
{
	Middle,
	Left,
	Right,
};
enum class PathCorners : uint8_t
{
	Sharp,
	Round,
	Cut,
};
struct PathOptions
{
	double Width = 0.2, Height = 3; // Height 0: a flat ribbon.
	PathSide Side = PathSide::Middle;
	PathCorners Corners = PathCorners::Sharp;
	double Radius = 0.5; // Of round and cut corners.
	bool IsClosed = false;
	double Rise = 0; // Metres higher at its end than at its beginning: a ramp. Not when it is closed.
	bool operator==(const PathOptions&) const = default;
};
Result<Made> ExtrudePath(std::span<const dvec2> path, const PathOptions& look, const MakeOptions& how);

// --- turned round an axis ---
struct RevolveOptions
{
	double Degrees = 360, Start = 0; // Counter-clockwise seen from where the axis points to.
	int Steps = 24;
	double Rise = 0;    // Metres along the axis for each whole turn: a screw.
	bool Smooth = true; // Round between the steps.
	double Sharp = 30;  // Degrees: corners of the outline that are sharper stay edges.
	bool Caps = true;   // Closes the ends, where it does not go all the way round.
	// Leaves the ends of an outline that does not reach the axis open, instead of closing them towards it.
	bool IsOpen = false;
	bool operator==(const RevolveOptions&) const = default;
};
Result<Made> Revolve(std::span<const dvec3> outline, bool isClosed, const dvec3& at, const dvec3& axis,
	const RevolveOptions& turning, const MakeOptions& how);

// --- of lines ---
enum class FillKind : uint8_t
{
	Flat,   // The inside of closed ones.
	Tube,   // Round each line.
	Ribbon, // A band along it.
};
struct FillOptions
{
	FillKind Kind = FillKind::Flat;
	double Thickness = 0; // Of a flat one; 0 is only the surface.
	double Radius = 0.1;  // Of a tube; half a ribbon's width.
	int Sides = 8;
	double Within = 0.01; // How near the pieces stay to the line.
	bool operator==(const FillOptions&) const = default;
};
Result<Made> Fill(std::span<const Spline> lines, const FillOptions& how, const MakeOptions& making);

struct LineOptions
{
	bool Open = true;     // The edges with nothing beyond.
	bool Between = true;  // Those between two faces.
	double Kink = 30;     // Degrees: above it a corner.
	bool IsRound = false; // Lines that run roundly through the points instead of straight ones.
	bool operator==(const LineOptions&) const = default;
};
// The borders between the faces of a mesh, joined where they go on without branching. With groups only those round
// them.
std::vector<Spline> LinesOf(const EditMesh& mesh, const LineOptions& how, std::span<const uint32_t> groups = {});

} // namespace Engine::Editor::Modelling
