#include "Editor/Modelling/CubeGrid.h"
#include "Editor/Modelling/Forms.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor::Modelling;
using namespace Tests;

namespace
{

EditMesh MakeHouse()
{
	EditMesh out;
	const Grid grid{.Base = 0.5, .Power = 0};
	const auto push = [&](const Patch& patch, const PushOptions& how) { REQUIRE(Push(out, grid, patch, how).IsOk()); };
	push({.Lo = {0, 0}, .Hi = {8, 10}}, {.Steps = 6});
	push({.Plane = 6, .Lo = {1, 1}, .Hi = {7, 9}}, {.Steps = -5});
	push({.Axis = 2, .Plane = 8, .Lo = {4, 1}, .Hi = {6, 5}}, {.Steps = -1});
	push({.Plane = 0, .Lo = {8, 4}, .Hi = {11, 6}}, {.ByCorners = true, .Corners = {1, 0, 0, 1}, .Material = 1});
	return out;
}

EditMesh MakeForm(Form form, std::initializer_list<std::pair<size_t, double>> changed = {})
{
	std::vector<double> values = StandardOf(form);
	for (const auto& [index, value] : changed)
		values[index] = value;
	return Make(form, values);
}

} // namespace

TEST_SUITE_BEGIN("Scenes");

TEST_CASE("What is made in the editor is drawn, flat and round, with lines that show how large it is")
{
	Stage stage;
	const auto put =
		[&](const char* name, EditMesh mesh, vec3 position, vec3 degrees = vec3(0), std::vector<AssetId> materials = {})
	{
		const Entity entity = stage.Put(name, position, degrees);
		stage.Scene->Add<MeshRenderer>(entity, {{}, std::move(materials), true});
		stage.Scene->Add<EditableMesh>(entity, {std::move(mesh)});
		return entity;
	};
	put("Floor", MakeForm(Form::Rectangle, {{0, 16}, {1, 12}}), vec3(0));
	const AssetId red = stage.Add("Red", {.Color = vec4(0.6f, 0.08f, 0.05f, 1), .Roughness = 0.6f});
	put("House", MakeHouse(), vec3(-5.5f, 0, -3), vec3(0), {AssetId{}, red});
	put("Stairs", MakeForm(Form::Stairs, {{0, 3}, {1, 14}, {7, 270}}), vec3(2.5f, 0, -2.2f));
	put("Ball", MakeForm(Form::Sphere, {{0, 0.7}}), vec3(1.2f, 0, 2.6f), vec3(0), {red});
	put("Ring", MakeForm(Form::Torus, {{2, 32}}), vec3(2.8f, 0, 2.6f));
	put("Arrow", MakeForm(Form::Arrow, {{1, 1}, {3, 0.7}}), vec3(4.4f, 0.6f, 2.6f), vec3(0, 0, 90));
	Result<Made> wall = ExtrudePath(std::vector<dvec2>{{0, 0}, {2, 0}, {2, 2}, {4, 2}},
		{.Width = 0.3, .Height = 1, .Corners = PathCorners::Round}, {});
	REQUIRE(wall.IsOk());
	put("Wall", std::move(wall->Mesh), vec3(-4, 0, 5));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-50, 35, 0)));
	stage.SetSky({.Color = vec3(0.25f, 0.28f, 0.33f)});
	stage.Look(vec3(1, 6.5f, 11), vec3(-0.5f, 0.6f, 0), 45);
	CHECK_EQ(CheckAgainstReference("Modelled", stage.Picture()), "");

	// Another mesh in its place is seen at once.
	const Image before = stage.Picture();
	stage.Scene->TryGet<EditableMesh>(stage.Find("House"))->Content = MakeForm(Form::Box);
	const Image after = stage.Picture();
	CHECK_GT(Compare(before, after, 10).Share, 0.05);
	stage.Scene->TryGet<EditableMesh>(stage.Find("House"))->Content = EditMesh();
	CHECK_GT(Compare(after, stage.Picture(), 10).Share, 0.001);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
