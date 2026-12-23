#pragma once
// Everything a test needs to look at a scene: a card, a folder of assets, a world and the renderer.
#include "Engine/Assets/Material.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Render/SceneRenderer.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"
#include "Render/ReferenceImage.h"
#include "TemporaryFolder.h"

namespace Tests
{

using namespace Engine;

class Stage
{
public:
	Stage(); // With an empty folder.
	// With these folders of tests/Assets.
	explicit Stage(std::initializer_list<const char*> folders, bool validation = true);

	Entity Put(
		const char* name, vec3 position, vec3 degrees = vec3(0), vec3 scale = vec3(1), Entity parent = Entity::None);
	// A thing of the engine's own shapes, with a material that is written to the folder.
	Entity Put(const char* name, const char* shape, const Material& material, vec3 position, vec3 degrees = vec3(0),
		vec3 scale = vec3(1));
	// All of a model from the folder; the camera in it, if there is one, becomes the eye.
	Entity PutModel(std::string_view path);
	Entity Find(std::string_view name) const;
	AssetId Add(const std::string& name, const Material& material);
	AssetId Id(std::string_view path, std::string_view kind = {}, std::string_view part = {}) const;
	void SetSky(const Sky& sky);
	void Look(vec3 from, vec3 at, float fieldOfView = 45);

	Image Picture(uvec2 size = {640, 360}, RenderShow show = RenderShow::Picture);
	// How far a picture with textures may be from its reference: every maker's cards blend them in their own way, and
	// the references were drawn by one of NVIDIA's.
	Tolerance WithTextures() const;
	uint32_t Errors() const { return Card->ErrorCount(); }

	TemporaryFolder Folder; // The tests write nothing into the repository's own.
	std::unique_ptr<GraphicsDevice> Card;
	AssetDatabase Assets;
	ComponentRegistry Components;
	std::unique_ptr<World> Scene;
	std::unique_ptr<SceneRenderer> Renderer;
	RenderCamera Eye;

private:
	void Open(bool validation);
};

} // namespace Tests
