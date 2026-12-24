#pragma once
// The nodes there are: what goes in and out of each, and what can be set of it. The canvas, the commands and the writer
// all follow this table.
#include "Engine/ShaderGraph/ShaderGraph.h"

#include <optional>

namespace Engine
{

enum class ShaderSort : uint8_t // What runs along a wire. Each turns into the others where it has to.
{
	Value,
	Vector,
	Color,
};

enum class ShaderFamily : uint8_t
{
	Output,
	Input,
	Texture,
	Color,
	Vector,
	Math,
	Count
};
const char* TitleOf(ShaderFamily family);

struct ShaderSocket
{
	enum class FieldLook : uint8_t // How it is set where no wire comes in.
	{
		None, // It cannot be: it takes what Otherwise says.
		Number,
		Share, // A number along its range.
		Color,
		Vector,
	};
	enum class Source : uint8_t
	{
		Nothing,
		Uv,
		Surface, // The normal of the surface as it is.
	};
	std::string Title; // "Base Colour", for people,
	std::string Name;  // and "BaseColor", in files and commands.
	ShaderSort Sort = ShaderSort::Value;
	FieldLook Field = FieldLook::None;
	vec3 Standard{0.0f};
	double Min = 0, Max = 0; // The same: no limits.
	double Step = 0.01;      // Of a drag.
	const char* Unit = "";
	Source Otherwise = Source::Nothing;
	uint8_t Group = 0;  // 0: always there; else one of ShaderNodeInfo::Groups, counted from 1, which folds out.
	bool HasPin = true; // A wire can come in.
	const char* Note = "";
	bool HasLimits() const { return Min < Max; }
};

struct ShaderChoice
{
	std::string Title, Name;
	std::vector<std::string> Titles, Names; // Of what there is to choose from. The first one is the standard.
	uint8_t Group = 0;
};

struct ShaderSwitch
{
	std::string Title, Name;
	bool Standard = false;
};

struct ShaderNodeInfo
{
	ShaderNodeKind Kind = ShaderNodeKind::Output;
	std::string Title;
	ShaderFamily Family = ShaderFamily::Input;
	const char* Note = "";
	float Width = 176; // Points.
	std::vector<ShaderSocket> Inputs, Outputs;
	std::vector<ShaderChoice> Choices;
	std::vector<ShaderSwitch> Switches;
	std::vector<std::string> Groups;
	bool HasImage = false, HasStops = false, HasCode = false;

	std::optional<size_t> FindInput(std::string_view name) const;
	std::optional<size_t> FindOutput(std::string_view name) const;
};
const ShaderNodeInfo& InfoOf(ShaderNodeKind kind);
const char* NameOf(ShaderNodeKind kind); // As in files.
std::string_view TitleOf(const ShaderNode& node);

// Of a Value only X counts.
vec3 InputOf(const ShaderNode& node, size_t input);
const std::string& ChosenOf(const ShaderNode& node, size_t choice); // One of ShaderChoice::Names.
bool IsSwitchedOn(const ShaderNode& node, size_t which);
Json ValueToJson(const ShaderSocket& socket, vec3 value);
// Checks one of ShaderNode::Values.
Result<void> CheckShaderValue(const ShaderNode& node, const std::string& name, const Json& value);

// Whether an input counts, by what is chosen in the node: the square root needs no second number.
bool UsesInput(const ShaderNode& node, size_t input);
// The socket that fits what comes along the wire best. None: there is none with a pin.
std::optional<size_t> FittingSocket(std::span<const ShaderSocket> sockets, ShaderSort sort);
// Which input goes out again there when the node does nothing. None: nothing does.
std::optional<size_t> InputInstead(const ShaderGraph& graph, const ShaderNode& node, size_t output);

} // namespace Engine
