#include "Editor/Window/CreateMenu.h"

#include "Editor/Window/Modelling/Modeller.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Script/Script.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

struct Creation
{
	const char* Name;
	Icon Look;
	const char* Group;
	const char* Note;
	const char* OtherWords; // By which it is found as well.
	float Height;           // Of its middle over the surface it is put on.
	bool HasPlace;
	Json (*Components)(); // Besides Transform. Null: it lies on the screen, and Interface.Create makes it.
	vec3 Degrees{0.0f};   // Lamps shine along -Z, which would be along the ground.
};

Json MeshOf(const char* shape)
{
	return Json::MakeObject({{"MeshRenderer", Json::MakeObject({{"Mesh", BuiltInMesh(shape).ToText()}})}});
}

Json Only(const char* component)
{
	return Json::MakeObject({{component, Json::MakeObject()}});
}

Json MusicOf(AssetId sound)
{
	return Json::MakeObject(
		{{"Sound", ToJson(sound)}, {"Loops", true}, {"Group", "Music"}, {"IsInSpace", false}, {"Priority", 100}});
}

const Creation s_Creations[] = {
	{"Directional Light", Icon::DirectionalLight, "Lights",
		"Light from far away that falls the same way everywhere, like the sun's", "sun parallel", 3, true,
		[] { return Only("DirectionalLight"); }, vec3(-50, 30, 0)},
	{"Point Light", Icon::PointLight, "Lights", "Shines to all sides, like a bulb", "bulb lamp omni", 2, true,
		[] { return Only("PointLight"); }},
	{"Spot Light", Icon::SpotLight, "Lights", "Shines in a cone, like a torch", "torch lamp", 3, true,
		[] { return Only("SpotLight"); }, vec3(-90, 0, 0)},
	{"Atmosphere", Icon::Cloud, "Lights", "A sky with sun, moon and clouds by the time of day, and its light",
		"sky sun weather day night", 0, false, [] { return Only("Atmosphere"); }},
	{"Plain Sky", Icon::Sky, "Lights", "One colour or a picture all around, and its light", "background ambient hdri",
		0, false, [] { return Only("Sky"); }},
	{"Camera", Icon::Camera, "Cameras", "What a game sees", "view", 1.6f, true, [] { return Only("Camera"); }},
	{"Post Effects", Icon::Contrast, "Cameras", "Exposure, glow, shading in corners and the picture's colours",
		"bloom exposure tone", 0, false, [] { return Only("PostEffects"); }},
	{"Cube", Icon::Cube, "Shapes", "One metre each way", "box block primitive", 0.5f, true,
		[] { return MeshOf("Cube"); }},
	{"Sphere", Icon::SolidSphere, "Shapes", "A ball, one metre across", "ball primitive", 0.5f, true,
		[] { return MeshOf("Sphere"); }},
	{"Cylinder", Icon::SolidCylinder, "Shapes", "One metre high and one across", "pillar tube primitive", 0.5f, true,
		[] { return MeshOf("Cylinder"); }},
	{"Cone", Icon::SolidCone, "Shapes", "One metre high and one across", "spike primitive", 0.5f, true,
		[] { return MeshOf("Cone"); }},
	{"Plane", Icon::SolidPlane, "Shapes", "Flat, one metre each way", "floor ground square primitive", 0, true,
		[] { return MeshOf("Plane"); }},
	{"Sprite", Icon::Picture, "2D", "A flat picture", "image", 0, true, [] { return Only("SpriteRenderer"); }},
	{"Tile Map", Icon::Tiles, "2D", "A plane of cells that are filled with tiles", "grid level", 0, true,
		[] { return Only("TileMap"); }},
	{"Sound", Icon::Sound, "Sounds", "Comes from its place, and gets weaker with its distance", "audio noise source", 1,
		true, [] { return Only("SoundSource"); }},
	{"Music", Icon::Sound, "Sounds", "The same everywhere, and again and again", "audio track background", 0, false,
		[] { return Json::MakeObject({{"SoundSource", MusicOf({})}}); }},
	{"Listener", Icon::Sound, "Sounds", "The game is heard from here, and not from its camera", "audio ears", 1.6f,
		true, [] { return Only("SoundListener"); }},
	{"Particles", Icon::Effect, "Other", "Fire, smoke, sparks: plays an effect made of particles",
		"effect emitter vfx fire smoke sparks", 0.5f, true, [] { return Only("ParticleSource"); }},
	{"Screen", Icon::Screen, "Interface", "A menu, or what is seen while one plays: everything else lies on one",
		"canvas hud ui menu", 0, false, nullptr},
	{"Panel", Icon::Panel, "Interface", "An area with round corners on the screen", "ui box window", 0, false, nullptr},
	{"Picture", Icon::Picture, "Interface", "Shows a texture on the screen", "ui image icon", 0, false, nullptr},
	{"Text", Icon::Letters, "Interface", "Words on the screen", "ui label font title", 0, false, nullptr},
	{"Button", Icon::PushButton, "Interface", "Can be clicked, and chosen with the keys or a gamepad", "ui menu press",
		0, false, nullptr},
	{"Bar", Icon::Bar, "Interface", "For health or loading. Scripts set how much of it is filled", "ui progress health",
		0, false, nullptr},
	{"Row", Icon::Row, "Interface", "Puts what is in it side by side", "ui stack layout", 0, false, nullptr},
	{"Column", Icon::Column, "Interface", "Puts what is in it one below the other", "ui stack layout list", 0, false,
		nullptr},
	{"Empty", Icon::Axes, "Other", "Only a place: to hold others, or for a script to find", "group folder parent", 0,
		true, [] { return Json::MakeObject(); }},
};

struct Group
{
	const char* Name;
	Icon Look;
};
constexpr Group s_Groups[] = {{"Lights", Icon::PointLight}, {"Cameras", Icon::Camera}, {"Shapes", Icon::Cube},
	{"2D", Icon::Picture}, {"Interface", Icon::Screen}, {"Sounds", Icon::Sound}, {"Other", Icon::Axes}};

std::function<ScenePlace(std::optional<ImVec2>)> s_PlaceOf;

struct Menu
{
	bool IsAsked = false;
	std::optional<ImVec2> At;
	std::optional<ImVec2> Pointer; // Where things come.
	std::string Search;
	int Row = 0; // Lit, while something is searched for.
	std::vector<const Creation*> Recent;
};
Menu s_Menu;

ScenePlace PlaceFor(const std::optional<ImVec2>& pointer)
{
	return s_PlaceOf ? s_PlaceOf(pointer) : ScenePlace();
}

void SelectMade(Workspace& workspace, const Json& answer)
{
	const Json* entity = answer.Find("Entity");
	const std::optional<EntityId> id =
		entity && entity->IsString() ? EntityId::Parse(entity->AsString()) : std::nullopt;
	if (!id)
		return;
	workspace.Select({*id});
	// What was in hand would do nothing with it.
	if (workspace.Settings().Tool == GizmoTool::Select)
		workspace.Settings().Tool = GizmoTool::Move;
	workspace.Show(PanelId::Viewport);
}

void MakeEntity(Workspace& workspace, const std::string& name, Json components, const std::optional<Transform>& place)
{
	const Workspace::NewPlace at = workspace.PlaceOfNew(place.value_or(Transform()));
	if (place)
		components.Set("Transform", ToJson(at.At));
	const std::optional<Json> made =
		workspace.Run("Entity.Create", Json::MakeObject({{"Name", FreeName(workspace.Edited.Scene(), name)},
										   {"Parent", ToJson(at.Parent)}, {"Components", std::move(components)}}));
	if (made)
		SelectMade(workspace, *made);
}

// Into what is selected if that lies on a Screen, and beside it if that is a text.
void MakeOnScreen(Workspace& workspace, const char* kind)
{
	const World& world = workspace.Edited.Scene();
	Json arguments = Json::MakeObject({{"Kind", kind}});
	if (const std::vector<EntityId> selected = workspace.Selected(); !selected.empty())
	{
		Entity at = world.Find(selected.back());
		if (at != Entity::None && world.Has<Label>(at))
			at = world.ParentOf(at);
		if (at != Entity::None && (world.Has<Box>(at) || world.Has<Screen>(at)) && std::string_view(kind) != "Screen")
			arguments.Set("Parent", world.IdOf(at).ToText());
	}
	const std::optional<Json> made = workspace.Run("Interface.Create", std::move(arguments));
	const std::optional<EntityId> id = made ? EntityId::Parse(made->Find("Entity")->AsString()) : std::nullopt;
	if (!id)
		return;
	workspace.Select({*id});
	workspace.Show(PanelId::GameInterface);
}

void Make(Workspace& workspace, const Creation& what)
{
	workspace.ModelTools().Begin(ToolId::None); // One selects what is new now.
	if (!what.Components)
		MakeOnScreen(workspace, what.Name);
	else
	{
		const ScenePlace place = PlaceFor(s_Menu.Pointer);
		std::optional<Transform> at;
		if (what.HasPlace)
			at = Transform{
				.Position = place.Position + place.Normal * what.Height, .Rotation = FromEulerDegrees(what.Degrees)};
		MakeEntity(workspace, what.Name, what.Components(), at);
	}
	std::erase(s_Menu.Recent, &what);
	s_Menu.Recent.insert(s_Menu.Recent.begin(), &what);
	if (s_Menu.Recent.size() > 5)
		s_Menu.Recent.pop_back();
}

// First those with a word in their name that begins so, then those that are found by another word.
std::vector<const Creation*> FoundBy(const std::string& words)
{
	const auto begins = [&](std::string_view text)
	{
		for (size_t at = 0; at != std::string_view::npos; at = text.find(' ', at + 1))
			if (HasWords(text.substr(at + (at > 0 ? 1 : 0)).substr(0, words.size()), words))
				return true;
		return false;
	};
	const auto rankOf = [&](const Creation& creation)
	{
		const std::string more = std::format("{} {}", creation.Group, creation.OtherWords);
		return begins(creation.Name)                                                            ? 0
			   : begins(more)                                                                   ? 1
			   : words.size() > 2 && HasWords(std::format("{} {}", creation.Name, more), words) ? 2
																								: 3;
	};
	std::vector<const Creation*> found;
	for (int rank = 0; rank < 3; rank++)
		for (const Creation& creation : s_Creations)
			if (rankOf(creation) == rank)
				found.push_back(&creation);
	return found;
}

} // namespace

void OpenCreateMenu(std::optional<ImVec2> at)
{
	s_Menu.IsAsked = true;
	s_Menu.At = at;
	s_Menu.Pointer = at ? std::nullopt : std::optional(ImGui::GetIO().MousePos);
}

void SetCreationPlace(std::function<ScenePlace(std::optional<ImVec2>)> placeOf)
{
	s_PlaceOf = std::move(placeOf);
}

void CreateItems(Workspace& workspace)
{
	for (const Group& group : s_Groups)
	{
		if (!BeginMenu(group.Name, group.Look))
			continue;
		for (const Creation& creation : s_Creations)
		{
			if (std::string_view(creation.Group) != group.Name)
				continue;
			if (MenuItem(creation.Name, creation.Look))
			{
				s_Menu.Pointer.reset();
				Make(workspace, creation);
			}
			Hint(creation.Note);
		}
		EndMenu();
	}
}

void DrawCreateMenu(Workspace& workspace)
{
	ImGui::PushID("create menu");
	if (std::exchange(s_Menu.IsAsked, false))
	{
		if (!s_Menu.At)
			s_Menu.At = ImGui::IsMousePosValid() ? ImGui::GetIO().MousePos : ImGui::GetMainViewport()->GetCenter();
		s_Menu.Search.clear();
		s_Menu.Row = 0;
		ImGui::OpenPopup("create");
	}
	if (!BeginPopupMenu("create", s_Menu.At.value_or(ImVec2(0, 0))))
	{
		ImGui::PopID();
		return;
	}
	const float width = Pixels(214);
	// The search has the keyboard all the time.
	if (ImGui::IsWindowAppearing() || (!ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(0)))
		ImGui::SetKeyboardFocusHere();
	if (SearchField("create search", "Search...", s_Menu.Search, width))
		s_Menu.Row = 0;
	const Creation* chosen = nullptr;
	const bool isSearching = s_Menu.Search.find_first_not_of(' ') != std::string::npos;
	if (isSearching)
	{
		const std::vector<const Creation*> found = FoundBy(s_Menu.Search);
		const int count = static_cast<int>(found.size());
		if (count > 0)
		{
			const int by = int(ImGui::IsKeyPressed(ImGuiKey_DownArrow)) - int(ImGui::IsKeyPressed(ImGuiKey_UpArrow));
			s_Menu.Row = (std::min(s_Menu.Row, count - 1) + by + count) % count;
			if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
				chosen = found[static_cast<size_t>(s_Menu.Row)];
		}
		for (int i = 0; i < count; i++)
			if (ChoiceRow(found[static_cast<size_t>(i)]->Name, found[static_cast<size_t>(i)]->Look, i == s_Menu.Row,
					found[static_cast<size_t>(i)]->Note, width))
				chosen = found[static_cast<size_t>(i)];
		if (count == 0)
			ImGui::TextDisabled("Nothing is called that");
	}
	else
	{
		MenuHeading("Put into the Scene");
		for (const Group& group : s_Groups)
		{
			if (!BeginMenu(group.Name, group.Look))
				continue;
			for (const Creation& creation : s_Creations)
			{
				if (std::string_view(creation.Group) != group.Name)
					continue;
				if (MenuItem(creation.Name, creation.Look))
					chosen = &creation;
				Hint(creation.Note);
			}
			EndMenu();
		}
		if (!s_Menu.Recent.empty())
			MenuHeading("Used Last");
		for (const Creation* creation : s_Menu.Recent)
			if (ChoiceRow(
					std::format("{}##last", creation->Name).c_str(), creation->Look, false, creation->Note, width))
				chosen = creation;
	}
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		ImGui::CloseCurrentPopup();
	if (chosen)
	{
		ImGui::CloseCurrentPopup();
		Make(workspace, *chosen);
	}
	EndPopupMenu();
	ImGui::PopID();
}

// --- assets ---

bool CanPlaceAsset(const Workspace& workspace, AssetId asset)
{
	const AssetEntry* entry = workspace.Edited.Assets().Find(asset);
	if (!entry || !workspace.IsEditing())
		return false;
	for (const std::string_view kind :
		{"Prefab", "Model", "Mesh", "Texture", "Material", "Sound", "Script", "ParticleEffect"})
		if (entry->Kind == kind)
			return true;
	return false;
}

void PlacePrefab(Workspace& workspace, AssetId prefab, EntityId parent, const Transform& at)
{
	const AssetEntry* const entry = workspace.Edited.Assets().Find(prefab);
	if (!entry)
		return;
	const std::optional<Json> made = workspace.Run("Prefab.Place",
		Json::MakeObject({{"Prefab", prefab.ToText()}, {"Name", FreeName(workspace.Edited.Scene(), entry->Name)},
			{"Parent", ToJson(parent)}, {"Position", ToJson(at.Position)}, {"Rotation", ToJson(at.Rotation)}}));
	if (!made)
		return;
	SelectMade(workspace, *made);
	if (const size_t problems = made->Find("Problems")->AsArray().size())
		workspace.Say(std::format("{} in the prefab could not be read. The Output Log says more",
						  problems == 1 ? "Something" : std::format("{} things", problems)),
			LogLevel::Warning);
}

void GiveScript(Workspace& workspace, const std::vector<EntityId>& entities, AssetId script)
{
	const World& world = workspace.Edited.Scene();
	std::vector<EntityId> to;
	for (const EntityId id : entities)
	{
		const Scripts* own = world.TryGet<Scripts>(world.Find(id));
		if (!own || std::ranges::find(own->List, script, &ScriptUse::Script) == own->List.end())
			to.push_back(id);
	}
	if (to.empty())
	{
		workspace.Say("That script is there already");
		return;
	}
	workspace.NoteUse(script);
	workspace.Run("Script.Attach", Json::MakeObject({{"Entities", ToJson(to)}, {"Script", script.ToText()}}));
}

void PlaceAsset(Workspace& workspace, AssetId asset, const ScenePlace& place, Entity thing)
{
	const AssetEntry* found = workspace.Edited.Assets().Find(asset);
	if (!found)
		return;
	const AssetEntry entry = *found; // Commands may change the list.
	workspace.ModelTools().Begin(ToolId::None);
	const World& world = workspace.Edited.Scene();
	workspace.NoteUse(asset);
	if (entry.Kind == "Prefab")
	{
		const Workspace::NewPlace at = workspace.PlaceOfNew({.Position = place.Position});
		PlacePrefab(workspace, asset, at.Parent, at.At);
	}
	else if (entry.Kind == "Model")
	{
		const Workspace::NewPlace at = workspace.PlaceOfNew({.Position = place.Position});
		const std::optional<Json> made = workspace.Run(
			"Model.Place", Json::MakeObject({{"Model", asset.ToText()}, {"Name", FreeName(world, entry.Name)},
							   {"Parent", ToJson(at.Parent)}, {"Position", ToJson(at.At.Position)}}));
		if (made)
			SelectMade(workspace, *made);
	}
	else if (entry.Kind == "Mesh")
		MakeEntity(workspace, entry.Name,
			Json::MakeObject({{"MeshRenderer", Json::MakeObject({{"Mesh", asset.ToText()}})}}),
			Transform{.Position = place.Position});
	else if (entry.Kind == "Texture")
		MakeEntity(workspace, entry.Name,
			Json::MakeObject({{"SpriteRenderer", Json::MakeObject({{"Texture", asset.ToText()}})}}),
			Transform{.Position = place.Position});
	else if (entry.Kind == "Sound")
	{
		// What is streamed is long, and mostly music. Anything else is heard from where it was put.
		const Result<std::shared_ptr<const Sound>> sound = workspace.Edited.Assets().Load<Sound>(asset);
		const bool isMusic = sound && (*sound)->IsStreamed();
		MakeEntity(workspace, entry.Name,
			Json::MakeObject(
				{{"SoundSource", isMusic ? MusicOf(asset) : Json::MakeObject({{"Sound", asset.ToText()}})}}),
			isMusic ? std::nullopt : std::optional(Transform{.Position = place.Position}));
	}
	else if (entry.Kind == "ParticleEffect")
		MakeEntity(workspace, entry.Name,
			Json::MakeObject({{"ParticleSource", Json::MakeObject({{"Effect", asset.ToText()}})}}),
			Transform{.Position = place.Position});
	else if (entry.Kind == "Script")
	{
		if (thing == Entity::None)
		{
			workspace.Say(std::format("\"{}\" goes onto something that it is to move", entry.Name), LogLevel::Warning);
			return;
		}
		const EntityId id = world.IdOf(thing);
		GiveScript(workspace, {id}, asset);
		workspace.Select({id});
	}
	else if (entry.Kind == "Material")
	{
		if (thing == Entity::None || !world.Has<MeshRenderer>(thing))
		{
			workspace.Say(std::format("\"{}\" goes onto something that has a mesh", entry.Name), LogLevel::Warning);
			return;
		}
		// Onto all of its parts: which one is meant cannot be told from a place.
		const AssetId meshId = world.TryGet<MeshRenderer>(thing)->Mesh;
		size_t parts = 1;
		if (const Result<std::shared_ptr<const Mesh>> mesh =
				meshId ? workspace.Edited.Assets().Load<Mesh>(meshId) : Error{})
			parts = std::max(parts, (*mesh)->Parts.size());
		else if (const EditableMesh* edited = world.TryGet<EditableMesh>(thing))
			for (const EditTriangle& triangle : edited->Content->Triangles)
				parts = std::max<size_t>(parts, triangle.Material + size_t(1));
		Json materials = Json::MakeArray();
		for (size_t i = 0; i < parts; i++)
			materials.Append(asset.ToText());
		const EntityId id = world.IdOf(thing);
		workspace.Run("Component.Set",
			Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", "MeshRenderer"},
				{"Values", Json::MakeObject({{"Materials", std::move(materials)}})}}));
		workspace.Select({id});
	}
}

} // namespace Engine::Editor::Ui
