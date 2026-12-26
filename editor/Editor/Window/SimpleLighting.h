#pragma once
// The light of a scene in the few settings that matter most. The panel Lighting has all of them as well.
#include "Editor/Window/SettingRows.h"
#include "Engine/World/World.h"

namespace Engine
{

struct Atmosphere;
struct DirectionalLight;

} // namespace Engine

namespace Engine::Editor::Ui
{

class SimpleLighting
{
public:
	void Draw(Workspace& workspace);
	void CarryOut(); // What was changed meanwhile. It may move the components, so not before all is drawn.

private:
	void DrawAtmosphere(const Atmosphere& sky);
	void DrawMoon(const Atmosphere& sky);
	void DrawSun(const DirectionalLight& light, Entity entity);
	void DrawPlainSky();
	void DrawPicture();
	Edit Moons(double& phase);

	void Number(const char* name, const char* field, double value, RowLook look);
	void Color(const char* name, const char* field, vec3 value);
	void Change(const Edit& edit, Json values, const char* component = nullptr);
	template <class T>
	const T* Find(const char* component); // The first in the scene, whose rows come next.

	struct Wish
	{
		Edit How;
		EntityId Of;
		std::string Component;
		Json Values;
	};

	Workspace* m_Workspace = nullptr;
	SettingRows m_Rows;
	EntityId m_Of;
	const char* m_Component = "";
	std::vector<Wish> m_Wishes;
	std::optional<ComponentData> m_Before; // Of what is being dragged,
	std::string m_BeforeOf;                // which is a value of this component.
};

} // namespace Engine::Editor::Ui
