#include "Editor/Commands/ViewCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Editor/View/SplineLines.h"
#include "Editor/View/SunHandle.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

enum class SelectionChange : uint8_t
{
	Replace,
	Add,
	Remove,
	Toggle,
};
void Describe(EnumBuilder<SelectionChange>& type)
{
	type.Name("SelectionChange")
		.Value("Replace", SelectionChange::Replace)
		.Value("Add", SelectionChange::Add)
		.Value("Remove", SelectionChange::Remove)
		.Value("Toggle", SelectionChange::Toggle);
}

struct SelectArguments
{
	std::vector<EntityId> Entities;
	SelectionChange Change = SelectionChange::Replace;
};
void Describe(StructBuilder<SelectArguments>& type)
{
	type.Name("SelectArguments");
	type.Field("Entities", &SelectArguments::Entities,
		{.Note = "The last one becomes the main one, whose components are shown", .IsRequired = true});
	type.Field("Change", &SelectArguments::Change, {.Note = "Replace: only these are selected then"});
}

struct ViewArguments
{
	vec3 From{0.0f};
	vec3 At{0.0f};
	float FieldOfView = 60;
	bool IsOrthographic = false;
};
void Describe(StructBuilder<ViewArguments>& type)
{
	type.Name("ViewArguments");
	type.Field("From", &ViewArguments::From, {.Unit = "m", .IsRequired = true});
	type.Field("At", &ViewArguments::At,
		{.Note = "In the middle of the picture, and what the view is turned around", .Unit = "m", .IsRequired = true});
	type.Field("FieldOfView", &ViewArguments::FieldOfView,
		{.Note = "From the lower to the upper edge", .Unit = "degrees", .Min = 1, .Max = 170});
	type.Field("IsOrthographic", &ViewArguments::IsOrthographic,
		{.Note = "True: without perspective. What is at At is as large as it would be with it"});
}

struct FrameArguments
{
	std::vector<EntityId> Entities;
	float Aspect = 16.0f / 9;
};
void Describe(StructBuilder<FrameArguments>& type)
{
	type.Name("FrameArguments");
	type.Field("Entities", &FrameArguments::Entities, {.Note = "With what is below them. Empty: everything"});
	type.Field("Aspect", &FrameArguments::Aspect, {.Note = "The width of the picture by its height", .Min = 0.01});
}

struct HideArguments
{
	std::vector<EntityId> Entities;
	bool IsHidden = true;
};
void Describe(StructBuilder<HideArguments>& type)
{
	type.Name("HideArguments");
	type.Field("Entities", &HideArguments::Entities, {.IsRequired = true});
	type.Field("IsHidden", &HideArguments::IsHidden, {.Note = "False: they are shown again"});
}

struct PickArguments
{
	vec2 At{0.0f};
	int Width = 1280;
	int Height = 720;
};
void Describe(StructBuilder<PickArguments>& type)
{
	type.Name("PickArguments");
	type.Field("At", &PickArguments::At,
		{.Note = "To the right and down from the upper left corner", .Unit = "pixels", .IsRequired = true});
	type.Field("Width", &PickArguments::Width, {.Note = "Of the whole picture", .Unit = "pixels", .Min = 1});
	type.Field("Height", &PickArguments::Height, {.Unit = "pixels", .Min = 1});
}

Result<std::vector<Entity>> FindAll(const World& world, const std::vector<EntityId>& ids)
{
	std::vector<Entity> entities;
	for (const EntityId id : ids)
	{
		entities.push_back(world.Find(id));
		if (entities.back() == Entity::None)
			return Error{std::format("there is no entity with the id {}", id.ToText())};
	}
	return entities;
}

Json ReadSelection(const Session& session)
{
	const World& world = session.Shown();
	Json entities = Json::MakeArray();
	for (const EntityId id : session.Selected())
		entities.Append(Json::MakeObject({{"Entity", id.ToText()}, {"Name", world.NameOf(world.Find(id))}}));
	return Json::MakeObject({{"Entities", std::move(entities)}});
}

Result<Json> ChangeSelection(Session& session, const SelectArguments& arguments)
{
	if (const Result<std::vector<Entity>> all = FindAll(session.Shown(), arguments.Entities); !all)
		return all.GetError();
	std::vector<EntityId> selected =
		arguments.Change == SelectionChange::Replace ? std::vector<EntityId>() : session.Selected();
	for (const EntityId id : arguments.Entities)
	{
		const bool wasSelected = std::erase(selected, id) > 0;
		if (arguments.Change != SelectionChange::Remove &&
			!(arguments.Change == SelectionChange::Toggle && wasSelected))
			selected.push_back(id);
	}
	session.Select(std::move(selected));
	return ReadSelection(session);
}

Json ReadView(const Session& session)
{
	const ViewCamera& view = session.View();
	Json hidden = Json::MakeArray();
	for (const World::OutlineEntry& entry : session.Shown().Outline()) // In an order that does not depend on chance.
		if (const EntityId id = session.Shown().IdOf(entry.At); session.Hidden().contains(id))
			hidden.Append(id.ToText());
	return Json::MakeObject({{"From", ToJson(view.Position)}, {"At", ToJson(view.Center())},
		{"Degrees", ToJson(vec3(view.Pitch, view.Yaw, 0))}, {"FieldOfView", view.FieldOfView},
		{"IsOrthographic", view.IsOrthographic}, {"Hidden", std::move(hidden)}});
}

Result<Json> HideEntities(Session& session, const HideArguments& arguments)
{
	if (const Result<std::vector<Entity>> all = FindAll(session.Shown(), arguments.Entities); !all)
		return all.GetError();
	for (const EntityId id : arguments.Entities)
		session.Hide(id, arguments.IsHidden);
	return ReadView(session);
}

Result<Json> SetView(Session& session, const ViewArguments& arguments)
{
	ViewCamera& view = session.View();
	if (arguments.From == arguments.At)
		return Error{"From and At are the same place, so there is no direction to look along"};
	view.LookAt(arguments.From, arguments.At);
	view.FieldOfView = arguments.FieldOfView;
	view.IsOrthographic = arguments.IsOrthographic;
	return ReadView(session);
}

Result<Json> FrameEntities(Session& session, const FrameArguments& arguments)
{
	const World& world = session.Shown();
	const Result<std::vector<Entity>> entities = FindAll(world, arguments.Entities);
	if (!entities)
		return entities.GetError();
	RenderScene scene;
	session.GatherShown(scene);
	Bounds bounds;
	if (entities->empty())
		bounds = session.Shapes().BoundsOf(scene);
	std::unordered_set<Entity> wanted;
	for (const Entity entity : *entities)
	{
		const std::vector<Entity> below = world.InOrder(entity);
		wanted.insert(below.begin(), below.end());
	}
	for (const RenderThing& thing : scene.Things)
		if (wanted.contains(thing.Source))
			if (const Bounds box = session.Shapes().BoundsOf(scene, thing); !box.IsEmpty())
				bounds.Add(box);
	for (const RenderFlat& flat : scene.Flats)
		if (wanted.contains(flat.Source))
			if (const Bounds box = session.Shapes().BoundsOf(flat); !box.IsEmpty())
				bounds.Add(box);
	for (const Entity entity : wanted)
		if (const Bounds box = BoundsOfSplines(world, entity); !box.IsEmpty())
			bounds.Add(box);
	if (bounds.IsEmpty()) // Lamps, cameras and what only holds others together: as if they were a metre large.
		for (const Entity entity : *entities)
		{
			const vec3 place = PlaceInView(world, entity, session.Animations()).Position;
			bounds.Add(Bounds{place - 0.5f, place + 0.5f});
		}
	session.Assets().CloseFiles();
	session.View().Frame(bounds, arguments.Aspect);
	return ReadView(session);
}

Json Pick(Session& session, const PickArguments& arguments)
{
	const World& world = session.Shown();
	RenderScene scene;
	session.GatherShown(scene);
	const vec2 size(static_cast<float>(arguments.Width), static_cast<float>(arguments.Height));
	const RenderCamera eye = session.View().Eye(session.Shapes().BoundsOf(scene));
	const std::optional<SurfaceHit> hit =
		session.Shapes().Hit(scene, RayThrough(eye, size.x / size.y, arguments.At / size), eye.Rotation);
	session.Assets().CloseFiles();
	if (!hit)
		return Json::MakeObject({{"Entity", Json()}});
	return Json::MakeObject({{"Entity", world.IdOf(hit->Thing).ToText()}, {"Name", world.NameOf(hit->Thing)},
		{"Position", ToJson(hit->Position)}, {"Normal", ToJson(hit->Normal)}, {"Distance", hit->Distance}});
}

} // namespace

void AddViewCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<NoArguments>(
		{"Selection.Read", "Selection", "What is selected in the editor, the main one last."},
		[&](const NoArguments&) -> Result<Json> { return ReadSelection(session); });
	commands.AddAction<SelectArguments>(
		{"Selection.Set", "Select",
			"Selects entities, as a click on them does, and returns what is selected then. The user sees it; commands "
			"never need it, because they are told which entities they are for."},
		[&](const SelectArguments& arguments) { return ChangeSelection(session, arguments); });
	commands.AddQuery<NoArguments>(
		{"View.Read", "View",
			"Where the user looks at the scene from. Render.Screenshot with OfView draws what they see. Degrees: "
			"pitch, yaw and roll. Hidden: entities that are left out, with everything below them."},
		[&](const NoArguments&) -> Result<Json> { return ReadView(session); });
	commands.AddAction<ViewArguments>({"View.Set", "Look from", "Moves the view, and returns it as View.Read does."},
		[&](const ViewArguments& arguments) { return SetView(session, arguments); });
	commands.AddAction<HideArguments>(
		{"View.Hide", "Hide or show",
			"Leaves entities out of the user's view, with everything below them, or shows them again. That is neither "
			"in the scene's file nor in the game. Returns the view as View.Read does."},
		[&](const HideArguments& arguments) { return HideEntities(session, arguments); });
	commands.AddAction<FrameArguments>(
		{"View.Frame", "Show all of it",
			"Moves the view, without turning it, so that all of the entities is in the picture. Returns it as "
			"View.Read does."},
		[&](const FrameArguments& arguments) { return FrameEntities(session, arguments); });
	commands.AddQuery<PickArguments>(
		{"View.Pick", "What is there",
			"Which entity's surface is at a place of the picture that Render.Screenshot with OfView draws, and where "
			"that is in the world. Entity is null where nothing is."},
		[&](const PickArguments& arguments) -> Result<Json> { return Pick(session, arguments); });
}

} // namespace Engine::Editor
