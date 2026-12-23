#include "Render/Stage.h"

#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"
#include "Engine/Render/PlaceModel.h"

#include <doctest/doctest.h>

namespace Tests
{

Stage::Stage()
{
	Open(true);
}

Stage::Stage(std::initializer_list<const char*> folders, bool validation)
{
	for (const char* folder : folders)
		std::filesystem::copy(
			PathFromUtf8(TESTS_FOLDER) / "Assets" / folder, Folder / folder, std::filesystem::copy_options::recursive);
	Open(validation);
}

void Stage::Open(bool validation)
{
	Result<std::unique_ptr<GraphicsDevice>> device =
		GraphicsDevice::Create({.Adapter = "", .Validation = validation, .SurfaceExtensions = {}});
	REQUIRE_MESSAGE(device.IsOk(), device.GetError().Describe());
	Card = device.Take();
	for (const Error& problem : Assets.Open(Folder.Path()))
		FAIL_CHECK(problem.Describe());
	AddEngineComponents(Components);
	Scene = std::make_unique<World>(Components);
	Result<std::unique_ptr<SceneRenderer>> renderer = SceneRenderer::Create(*Card, Assets);
	REQUIRE_MESSAGE(renderer.IsOk(), renderer.GetError().Describe());
	Renderer = renderer.Take();
}

Tolerance Stage::WithTextures() const
{
	return (Card->Adapter().Name.find("NVIDIA") != std::string::npos) ? Tolerance()
																	  : Tolerance{.Channel = 6, .Share = 0.05};
}

Entity Stage::Put(const char* name, vec3 position, vec3 degrees, vec3 scale, Entity parent)
{
	const Entity entity = Scene->Create(name, parent);
	Scene->Add<Transform>(entity, {position, FromEulerDegrees(degrees), scale});
	return entity;
}

Entity Stage::Put(
	const char* name, const char* shape, const Material& material, vec3 position, vec3 degrees, vec3 scale)
{
	const Entity entity = Put(name, position, degrees, scale);
	Scene->Add<MeshRenderer>(entity, {BuiltInMesh(shape), {Add(name, material)}, true});
	return entity;
}

Entity Stage::PutModel(std::string_view path)
{
	const Result<std::shared_ptr<const Model>> model = Assets.Load<Model>(Id(path));
	REQUIRE_MESSAGE(model.IsOk(), model.GetError().Describe());
	const Entity whole = PlaceModel(*Scene, **model, std::string(path));
	if (const Entity camera = FindCamera(*Scene); camera != Entity::None)
		Eye = CameraOf(*Scene, camera, Renderer->Animations());
	return whole;
}

Entity Stage::Find(std::string_view name) const
{
	for (const Entity entity : Scene->InOrder())
		if (Scene->NameOf(entity) == name)
			return entity;
	FAIL("no entity is called " << std::string(name));
	return Entity::None;
}

AssetId Stage::Add(const std::string& name, const Material& material)
{
	const std::string file = name + ".material";
	const Result<void> saved = SaveMaterialFile(Assets.Folder() / file, material);
	REQUIRE_MESSAGE(saved.IsOk(), saved.GetError().Describe());
	Assets.Refresh();
	return Id(file);
}

AssetId Stage::Id(std::string_view path, std::string_view kind, std::string_view part) const
{
	const AssetEntry* file = Assets.FindFile(path);
	REQUIRE_MESSAGE(file, std::string(path));
	return part.empty() ? file->Id : PartId(file->Id, kind, part);
}

void Stage::SetSky(const Sky& sky)
{
	Sky* found = nullptr;
	Scene->Each<Sky>([&](Entity, Sky& one) { found = &one; });
	(found ? *found : Scene->Add<Sky>(Scene->Create("Sky"))) = sky;
}

void Stage::Look(vec3 from, vec3 at, float fieldOfView)
{
	Eye.Position = from;
	Eye.Rotation = LookRotation(at - from);
	Eye.Lens.FieldOfView = fieldOfView;
}

Image Stage::Picture(uvec2 size, RenderShow show)
{
	Result<Image> image = Renderer->Picture(GatherScene(*Scene, Renderer->Animations()), Eye, size, show);
	REQUIRE_MESSAGE(image.IsOk(), image.GetError().Describe());
	return image.Take();
}

} // namespace Tests
