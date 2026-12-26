// The interface of the game: what lies where on the screen, and which button is chosen or was clicked.
#include "Engine/Interface/InterfacePlay.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Script/ScriptBind.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <format>

namespace Engine
{

namespace
{

// From the units of a Canvas or of a Box to pixels.
FlatPlace PlaceOf(ScriptCall& call, Entity entity)
{
	const World& world = call.Game().Content();
	const InterfaceLayout layout = call.Game().Interface().LayOutFor(call.Game().Interface().Pixels());
	for (const CanvasPlace& canvas : layout.Canvases)
		if (canvas.Source == entity)
			return canvas.Place;
	if (const BoxPlace* box = layout.Find(entity))
		return box->Place;
	if (const Canvas* canvas = world.TryGet<Canvas>(entity)) // It is not shown, but it is known where it would be.
	{
		const float unit = UnitOf(*canvas, layout.Pixels);
		return {vec2(unit, 0), vec2(0, unit), vec2(0)};
	}
	FailScript(std::format("'{}' {}", world.NameOf(entity),
		world.Has<Box>(entity) ? "lies nowhere: its Canvas is not shown" : "has neither a Canvas nor a Box"));
}

vec2 FromPixels(ScriptCall& call, Entity entity, vec2 pixels)
{
	const std::optional<FlatPlace> back = PlaceOf(call, entity).Inverse();
	return back ? (*back)(pixels) : vec2(0);
}

std::optional<Entity> Living(ScriptCall& call, Entity entity)
{
	return entity != Entity::None && call.Game().Content().IsAlive(entity) ? std::optional(entity) : std::nullopt;
}

Entity ButtonOf(ScriptCall& call, LuaPart* self)
{
	if (!call.Game().Content().Has<Button>(self->At))
		FailScript("works only with a Button");
	return self->At;
}

} // namespace

void AddInterfaceApi(ApiBuilder& api)
{
	api.Table("Interface",
		"What the player sees on the screen and points at. What it consists of are entities with a Canvas, a Box, a "
		"Picture, a Label or a Button, and those are changed like any others: self.Entity.Label.Text = \"3\"");
	api.Function("Pixels", {}, "How large the picture of the game is.",
		[](ScriptCall& call) { return call.Game().Interface().Pixels(); });
	api.Function("SizeOf", {"entity"},
		"How large a Box is now, in units of its Canvas, or how much room a Canvas has: its Size, or more to one side.",
		[](ScriptCall& call, LivingEntity entity)
		{
			ScriptGame& game = call.Game();
			const InterfaceLayout layout = game.Interface().LayOutFor(game.Interface().Pixels());
			if (const BoxPlace* box = layout.Find(entity.At))
				return box->Size;
			if (const Canvas* canvas = game.Content().TryGet<Canvas>(entity.At))
				return layout.Pixels / UnitOf(*canvas, layout.Pixels);
			(void)PlaceOf(call, entity.At); // Says what is wrong.
			return vec2(0);
		});
	api.Function("FromPixels", {"pixels", "entity"},
		"Where a place in the picture lies in a Canvas or a Box, in its units from its upper left corner: "
		"Interface.FromPixels(Input.Pointer(), self.Entity) for something that is dragged, or a slider.",
		[](ScriptCall& call, vec2 pixels, LivingEntity entity) { return FromPixels(call, entity.At, pixels); });
	api.Function("FromWorld", {"place", "entity"},
		"The same of a place in the world, or nil if it is behind the camera: for a name over somebody's head. A Box "
		"with the Anchor TopLeft gets it as its Position.",
		[](ScriptCall& call, const vec3& place, LivingEntity entity) -> std::optional<vec2>
		{
			const World& world = call.Game().Content();
			const vec2 pixels = call.Game().Interface().Pixels();
			const Entity camera = FindCamera(world);
			if (camera == Entity::None)
				return {};
			const Placement stand = FromMatrix(WorldMatrix(world, camera));
			const RenderCamera eye =
				AlignToPixels({stand.Position, stand.Rotation, *world.TryGet<Camera>(camera)}, uvec2(pixels));
			const vec4 seen = ProjectionMatrix(eye.Lens, pixels.x / pixels.y, 1000) * ViewMatrix(eye) * vec4(place, 1);
			if (seen.w <= 0)
				return {};
			const vec2 at = vec2(seen.x / seen.w * 0.5f + 0.5f, 0.5f - seen.y / seen.w * 0.5f) * pixels;
			return FromPixels(call, entity.At, at);
		});
	api.Function("At", {"pixels"},
		"The Box on top that is seen at a place in the picture, or nil: onto which something was let go.",
		[](ScriptCall& call, vec2 pixels)
		{
			const InterfacePlay& play = call.Game().Interface();
			const InterfaceLayout layout = play.LayOutFor(play.Pixels());
			const BoxPlace* box = layout.At(pixels, [](const BoxPlace&) { return true; });
			return Living(call, box ? box->Source : Entity::None);
		});
	api.Function("IsPointerOver", {},
		"Whether the mouse is over a button, over a Box that BlocksPointer, or a menu is shown: then clicks do not "
		"reach the game.",
		[](ScriptCall& call) { return call.Game().Interface().IsPointerOver(); });
	api.Function("Chosen", {}, "The entity with the button that the mouse is over or that keys have chosen, or nil.",
		[](ScriptCall& call) { return Living(call, call.Game().Interface().Chosen()); });
	api.Function("Choose", {"button"},
		"Chooses a button, as keys do; nil: none. False if it cannot be chosen, because it is not seen or not enabled.",
		[](ScriptCall& call, std::optional<LivingEntity> button)
		{ return call.Game().Interface().Choose(button ? button->At : Entity::None); });

	api.Component("Button");
	api.Function("WasClicked", {}, "Whether that happened since the last step, with the mouse, keys or a gamepad.",
		[](ScriptCall& call, LuaPart* self) { return call.Game().Interface().WasClicked(ButtonOf(call, self)); });
	api.Function("IsHeld", {}, "Whether it is held down.",
		[](ScriptCall& call, LuaPart* self) { return call.Game().Interface().Held() == ButtonOf(call, self); });
	api.Function("IsChosen", {}, "Whether the mouse is over it or keys have chosen it.",
		[](ScriptCall& call, LuaPart* self) { return call.Game().Interface().Chosen() == ButtonOf(call, self); });
}

} // namespace Engine
