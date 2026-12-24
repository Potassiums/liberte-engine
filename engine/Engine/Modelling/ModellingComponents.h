#pragma once
// What is made in the editor's Modelling Mode and kept in the scene itself, not in a file of its own.
#include "Engine/Core/Shared.h"
#include "Engine/Modelling/EditMesh.h"
#include "Engine/Reflect/Type.h"

namespace Engine
{

class ComponentRegistry;

void Describe(StructBuilder<dvec2>& type);
void Describe(StructBuilder<dvec3>& type);
void Describe(StructBuilder<EditTriangle>& type);
void Describe(StructBuilder<EditMesh>& type);
void Describe(StructBuilder<SplineKnot>& type);
void Describe(StructBuilder<Spline>& type);

// Is drawn by a MeshRenderer without a Mesh on the same entity.
struct EditableMesh
{
	Shared<EditMesh> Content;
};
void Describe(StructBuilder<EditableMesh>& type);

struct Splines
{
	std::vector<Spline> Lines;
};
void Describe(StructBuilder<Splines>& type);

void AddModellingComponents(ComponentRegistry& components);

} // namespace Engine
