#pragma once
// The nodes an Animation Graph is made of: what goes into each, and what can be set of it. The canvas, the commands and
// the player all follow this table.
#include "Engine/Animation/AnimationGraph.h"

#include <optional>

namespace Engine
{

enum class GraphSort : uint8_t // What runs along a wire.
{
	Pose,
	Number,
	Switch, // Fits a number as well, as 0 or 1. The other way round everything above 0.5 is on.
	Vec3,   // These two fit nothing else.
	Quat,
};
bool Fits(GraphSort gives, GraphSort takes); // A wire can lead from the one to the other.
GraphSort SortOf(ParameterKind kind);
bool IsThreeNumbers(GraphSort sort); // Is shown as three: a Vec3, and a Quat as degrees around X, Y and Z.

enum class GraphFamily : uint8_t
{
	Output,
	Pose,
	Blend,
	Value,
	Count
};
const char* TitleOf(GraphFamily family);

struct GraphSocket
{
	std::string Title; // "Fade In", for people,
	std::string Name;  // and "FadeIn", in files and commands.
	GraphSort Sort = GraphSort::Pose;
	float Standard = 0;
	double Min = 0, Max = 0; // The same: no limits.
	double Step = 0.01;      // Of a drag.
	const char* Unit = "";
	bool HasPin = true; // A wire can come in.
	const char* Note = "";
	bool HasLimits() const { return Min < Max; }
};

struct GraphChoice
{
	std::string Title, Name;
	std::vector<std::string> Titles, Names; // Of what there is to choose from. The first one is the standard.
	const char* Note = "";
};

struct GraphNodeInfo
{
	GraphNodeKind Kind = GraphNodeKind::Output;
	std::string Title;
	GraphFamily Family = GraphFamily::Pose;
	const char* Note = "";
	float Width = 190; // Points.
	std::vector<GraphSocket> Inputs;
	std::vector<GraphChoice> Choices;
	const char* JointTitle = ""; // Of GraphNode::Joint. Empty: it has none.
	const char* JointNote = "";
	bool HasPoints = false; // Its poses are numbered, and each has a place.
	bool HasCount = false;  // Its poses are numbered, and Count says how many there are.
	bool Gives = true;      // Something comes out of it.

	bool HasJoint() const { return *JointTitle != 0; }
	std::optional<size_t> FindInput(std::string_view name) const;
};
const GraphNodeInfo& InfoOf(GraphNodeKind kind);
const char* NameOf(GraphNodeKind kind); // As in files.
std::string TitleOf(const GraphNode& node);

// All of a node's inputs, the numbered ones first: those depend on the node.
std::vector<GraphSocket> InputsOf(const GraphNode& node);
size_t CountPoses(const GraphNode& node); // The numbered ones.
// Of what comes out. None: nothing does.
std::optional<GraphSort> SortOf(const AnimationGraph& graph, const GraphNode& node);
float NumberOf(const GraphNode& node, std::string_view input);
vec3 Vec3Of(const GraphNode& node, std::string_view input);
quat QuatOf(const GraphNode& node, std::string_view input);
const std::string& ChosenOf(const GraphNode& node, size_t choice); // One of GraphChoice::Names.
bool Chose(const GraphNode& node, std::string_view name);          // Whether that is one of what is chosen.
vec3 AxisNamed(std::string_view name);                             // "+X", "-Z": what a LookAt can choose.
// Checks one of GraphNode::Values.
Result<void> CheckGraphValue(const GraphNode& node, const std::string& name, const Json& value);

} // namespace Engine
