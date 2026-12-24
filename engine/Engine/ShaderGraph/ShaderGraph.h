#pragma once
// How a material looks, as nodes and wires: what the Shader Editor shows and changes. Every node makes something of
// what comes into it, and what reaches the one Output is the surface. ShaderWriter.h makes HLSL of it, docs/SHADERS.md
// tells how the whole of it works.
#include "Engine/Assets/Asset.h"
#include "Engine/Core/Json.h"
#include "Engine/Reflect/Type.h"

#include <functional>
#include <span>

namespace Engine
{

enum class ShaderNodeKind : uint8_t
{
	Output,
	TextureCoordinate,
	VertexColor,
	Geometry,
	Fresnel,
	Time,
	CameraData,
	ObjectInfo,
	MaterialValues,
	Value,
	Color,
	Vector,
	ImageTexture,
	NoiseTexture,
	VoronoiTexture,
	CheckerTexture,
	GradientTexture,
	WaveTexture,
	Mix,
	HueSaturation,
	BrightnessContrast,
	Invert,
	Gamma,
	ColorRamp,
	ToGray,
	CombineColor,
	SeparateColor,
	NormalMap,
	Bump,
	Mapping,
	Scroll,
	VectorMath,
	CombineXyz,
	SeparateXyz,
	Math,
	MapRange,
	Clamp,
	Expression,
	Count
};
void Describe(EnumBuilder<ShaderNodeKind>& type);

struct ShaderStop // Of a colour ramp.
{
	float At = 0; // 0 to 1.
	vec4 Color{0.0f, 0.0f, 0.0f, 1.0f};
	bool operator==(const ShaderStop&) const = default;
};
void Describe(StructBuilder<ShaderStop>& type);

struct ShaderNode
{
	uint32_t Id = 0; // Once in a graph, never 0.
	ShaderNodeKind Kind = ShaderNodeKind::Output;
	std::string Label; // The user's name for it. Empty: that of its kind.
	vec2 Position{0.0f};
	// By name: what each input is as long as no wire comes in, what is chosen, and which switches are on. ShaderNodes.h
	// knows the names, and what counts for those that are missing.
	Json Values = Json::MakeObject();
	AssetId Image;
	std::vector<ShaderStop> Stops;
	std::string Code;
	std::vector<std::string> OpenGroups;
	bool IsFolded = false;
	bool IsMuted = false; // It does nothing: what comes in goes out again.
	bool HasPicture = false;
	bool operator==(const ShaderNode&) const = default;
};
void Describe(StructBuilder<ShaderNode>& type);

struct ShaderWire
{
	uint32_t From = 0;
	std::string Output;
	uint32_t To = 0;
	std::string Input;
	bool operator==(const ShaderWire&) const = default;
};
void Describe(StructBuilder<ShaderWire>& type);

struct ShaderGraph
{
	static constexpr const char* s_AssetKind = "Shader";
	static constexpr size_t s_MostStops = 12;

	std::vector<ShaderNode> Nodes; // The last one lies on top.
	std::vector<ShaderWire> Wires;

	ShaderGraph(); // With nothing but the Output.

	ShaderNode* Find(uint32_t id);
	const ShaderNode* Find(uint32_t id) const { return const_cast<ShaderGraph*>(this)->Find(id); }
	const ShaderNode& Output() const;
	uint32_t FreeId() const; // Higher than all there are.

	const ShaderWire* WireInto(uint32_t node, std::string_view input) const;
	bool Leads(uint32_t from, uint32_t to) const; // Along the wires, however far. Also from a node to itself.
	// In place of the wire that came in there. Says why if it cannot be: then nothing is changed.
	Result<void> Connect(const ShaderWire& wire);
	bool Disconnect(uint32_t to, std::string_view input);
	// The Output stays. With `mend` a wire that led on from one of them begins where one of its own came from.
	void Remove(std::span<const uint32_t> ids, bool mend = false);
	bool operator==(const ShaderGraph&) const = default;
};
void Describe(StructBuilder<ShaderGraph>& type);

// What makes no sense in it: values that do not fit, wires that lead nowhere or in a circle, more than one Output.
Result<void> CheckShaderGraph(const ShaderGraph& graph);

// A node with everything as it is from the start.
ShaderNode MakeShaderNode(ShaderNodeKind kind, vec2 position = vec2(0));

struct Material;
// Nodes that look like the material does without any: to go on from there.
ShaderGraph ShaderGraphOf(const Material& material);

AssetImporter MakeShaderGraphImporter(); // .shader

} // namespace Engine
