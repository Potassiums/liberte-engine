// What components have beside the fields that their descriptions name: what they are told, and how they stand while the
// game is played.
#include "Engine/Animation/Animation.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Animation/SpriteAnimator.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Text.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Render/SpriteShape.h"
#include "Engine/Script/ScriptBind.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <format>
#include <span>

namespace Engine
{

namespace
{

ScriptGame::Place ListAt(ScriptCall& call, const LuaPart& part)
{
	const ScriptGame::Place place = call.Game().Locate(part);
	if (place.ValueType->Kind != TypeKind::List)
		FailScript("works only with a list");
	return place;
}

void ReadElement(ScriptCall& call, const ScriptGame::Place& list, void* at, LuaAnything value)
{
	ReadValue(call.L, value.Index, *list.ValueType->Element, at, list.Limits, {"value"});
}

ivec2 CellOf(int x, int y)
{
	if (std::max(std::abs(int64_t(x)), std::abs(int64_t(y))) >= Tile::FarthestCell)
		FailScript(
			std::format("{}, {} is too far away: a map reaches {} cells to each side", x, y, Tile::FarthestCell));
	return {x, y};
}

std::shared_ptr<const AnimationGraph> GraphOf(ScriptCall& call, const Animator& animator)
{
	Result<std::shared_ptr<const AnimationGraph>> graph = call.Game().Assets().Load<AnimationGraph>(animator.Graph);
	if (!graph)
		FailScript("it has no Animation Graph that can be read");
	return graph.Take();
}

// Whether the graph wants three numbers, a rotation or one number can only be said where the graph is known. `given`:
// Vec3, Quat, or Number for all that is one.
void CheckKind(ScriptCall& call, const Animator& animator, const std::string& name, ParameterKind given)
{
	const auto graph = animator.Graph ? call.Game().Assets().Load<AnimationGraph>(animator.Graph)
									  : Result<std::shared_ptr<const AnimationGraph>>(nullptr);
	const GraphParameter* parameter = graph && *graph ? (*graph)->FindParameter(name) : nullptr;
	if (!parameter)
		return;
	const bool isVec3 = parameter->Kind == ParameterKind::Vec3, isQuat = parameter->Kind == ParameterKind::Quat;
	if (isVec3 && given != ParameterKind::Vec3)
		FailScript(std::format("{} is a Vec3 in its Animation Graph, as in Vec3(0, 1.6, 2)", parameter->Name));
	if (isQuat && given != ParameterKind::Quat)
		FailScript(std::format(
			"{} is a Quat in its Animation Graph: a Rotation, as in Rotation.Degrees(0, 90, 0)", parameter->Name));
	if (!isVec3 && !isQuat && given != ParameterKind::Number)
		FailScript(std::format("{} is no {} in its Animation Graph, but a number or a switch", parameter->Name,
			given == ParameterKind::Vec3 ? "Vec3" : "Quat"));
}

template <class T>
T ReadOfKind(ScriptCall& call, LuaAnything value, const std::string& parameter, std::string_view kind)
{
	if (!Detail::LuaType<T>::Is(call.L, value.Index))
		FailScript(std::format("{} is {}, not {}", parameter, kind, DescribeAt(call.L, value.Index)));
	return Detail::LuaType<T>::Get(call.L, value.Index, {"value"});
}

vec4 ReadParticleValue(ScriptCall& call, const ParticleSource& source, const std::string& name, LuaAnything value)
{
	const auto effect = source.Effect ? call.Game().Assets().Load<ParticleEffect>(source.Effect)
									  : Result<std::shared_ptr<const ParticleEffect>>(nullptr);
	if (!effect || !*effect)
		FailScript("it has no Effect that can be read");
	const ParticleParameter* parameter = (*effect)->FindParameter(name);
	if (!parameter)
	{
		std::vector<std::string> known;
		for (const ParticleParameter& each : (*effect)->Parameters)
			known.push_back(each.Name);
		FailScript(std::format("its effect has no parameter \"{}\".{}{}", name, Suggest(name, known),
			known.empty() ? "" : " There are " + JoinWords(known)));
	}
	switch (parameter->Kind)
	{
	case ParticleParameterKind::Vector:
		return vec4(ReadOfKind<vec3>(call, value, parameter->Name, "a Vec3"), 0);
	case ParticleParameterKind::Color:
		if (Detail::LuaType<vec3>::Is(call.L, value.Index)) // Color(1, 0, 0), all of it there.
			return vec4(Detail::LuaType<vec3>::Get(call.L, value.Index, {"value"}), 1);
		return ReadOfKind<vec4>(call, value, parameter->Name, "a Color");
	case ParticleParameterKind::Number:
		break;
	}
	return vec4(ReadOfKind<float>(call, value, parameter->Name, "a number"));
}

// Of the newest stay in a state of this name: how far its heaviest clip has come. One without a clip stays at 0.
std::optional<float> ProgressInGraph(ScriptCall& call, const Animator& animator, const std::string& stateName)
{
	const std::shared_ptr<const AnimationGraph> graph = GraphOf(call, animator);
	for (const GraphMachinePlay& machine : animator.InGraph.Machines)
		for (auto stay = machine.Stays.rbegin(); stay != machine.Stays.rend(); ++stay)
		{
			const GraphState* state = graph->FindState(stay->State);
			if (!state || state->Name != stateName)
				continue;
			GraphClipPlay heaviest;
			for (const GraphClipPlay& clip :
				std::span(animator.InGraph.Clips).subspan(stay->FirstClip, stay->ClipCount))
				if (clip.Weight > heaviest.Weight)
					heaviest = clip;
			const auto clip = call.Game().Assets().Load<Animation>(heaviest.Clip);
			return clip && (*clip)->Seconds > 0 ? std::min(heaviest.Seconds / (*clip)->Seconds, 1.0f) : 0;
		}
	return std::nullopt;
}

} // namespace

void AddComponentApi(ApiBuilder& api)
{
	api.Object("Component", "A component of an entity, or a part of one. Its fields are there by their names. It is "
							"the thing itself and no "
							"copy, so body.Mass = 5 changes the body. pairs() goes through the fields");
	api.Function("Change", {"values"},
		"Sets several fields at once, all or none: joint:Change{ Least = 10, Most = 20 }. Parts are named by their "
		"path: "
		"[\"Position.y\"] = 2.",
		[](ScriptCall& call, LuaPart* self, LuaTable values)
		{
			ScriptGame& game = call.Game();
			const ScriptGame::Place place = game.Locate(*self);
			if (place.ValueType->Kind != TypeKind::Struct)
				FailScript("works only with something that has fields");
			const Json json = ToJson(call.L, values.Index, place.ValueType, nullptr, {self->Component->Name});
			if (const Result<void> good = SetFields(*place.ValueType, place.Value, json, self->Component->Name); !good)
				FailScript(good.GetError().Message);
			game.Changed(*self);
		});
	api.Function("ToTable", {}, "A copy of everything in it as a plain table.",
		   [](ScriptCall& call, LuaPart* self)
		   {
			   const ScriptGame::Place place = call.Game().Locate(*self);
			   PushValue(call.L, *place.ValueType, place.Value);
			   return Results{1};
		   })
		.Returns = "table";

	api.Object("List",
		"A list in a component, from 1 to #list. list[i] is the element itself and no copy; list[#list + 1] = value "
		"adds one");
	api.Function("Add", {"value"}, "Adds an element at the end.",
		[](ScriptCall& call, LuaPart* self, LuaAnything value)
		{
			const ScriptGame::Place list = ListAt(call, *self);
			AnyValue made(*list.ValueType->Element);
			ReadElement(call, list, made.Data(), value);
			const size_t count = list.ValueType->ListCount(list.Value);
			list.ValueType->ListResize(list.Value, count + 1);
			list.ValueType->Element->MoveAssign(list.ValueType->ListAt(list.Value, count), made.Data());
			call.Game().Changed(*self);
		});
	api.Function("Insert", {"index", "value"}, "Puts an element there, and moves on those that follow.",
		[](ScriptCall& call, LuaPart* self, size_t index, LuaAnything value)
		{
			const ScriptGame::Place list = ListAt(call, *self);
			const size_t count = list.ValueType->ListCount(list.Value);
			if (index < 1 || index > count + 1)
				FailScript(std::format("index has to be from 1 to {}, not {}", count + 1, index));
			AnyValue made(*list.ValueType->Element);
			ReadElement(call, list, made.Data(), value);
			list.ValueType->ListResize(list.Value, count + 1);
			for (size_t i = count; i >= index; i--)
				list.ValueType->Element->MoveAssign(
					list.ValueType->ListAt(list.Value, i), list.ValueType->ListAt(list.Value, i - 1));
			list.ValueType->Element->MoveAssign(list.ValueType->ListAt(list.Value, index - 1), made.Data());
			call.Game().Changed(*self);
		});
	api.Function("Remove", {"index"}, "Takes an element out; those that follow move up. Without an index the last one.",
		[](ScriptCall& call, LuaPart* self, std::optional<size_t> index)
		{
			const ScriptGame::Place list = ListAt(call, *self);
			const size_t count = list.ValueType->ListCount(list.Value);
			const size_t at = index.value_or(count);
			if (at < 1 || at > count)
				FailScript(
					count ? std::format("index has to be from 1 to {}, not {}", count, at) : "the list is empty");
			for (size_t i = at; i < count; i++)
				list.ValueType->Element->MoveAssign(
					list.ValueType->ListAt(list.Value, i - 1), list.ValueType->ListAt(list.Value, i));
			list.ValueType->ListResize(list.Value, count - 1);
			call.Game().Changed(*self);
		});
	api.Function("Clear", {}, "Takes all of them out.",
		[](ScriptCall& call, LuaPart* self)
		{
			const ScriptGame::Place list = ListAt(call, *self);
			list.ValueType->ListResize(list.Value, 0);
			call.Game().Changed(*self);
		});
	api.Function("ToTable", {}, "A copy of everything in it as a plain table.",
		   [](ScriptCall& call, LuaPart* self)
		   {
			   const ScriptGame::Place list = ListAt(call, *self);
			   PushValue(call.L, *list.ValueType, list.Value);
			   return Results{1};
		   })
		.Returns = "table";

	api.Component("Body");
	api.Function("Push", {"impulse"},
		"A kick: changes its velocity at once, by impulse / Mass. In kg m/s, with the next step of the physics.",
		[](PartOf<Body> self, const vec3& impulse) { self->Push(impulse); });
	api.Function("PushAt", {"impulse", "place"}, "The same at a place in the world, so that it also turns.",
		[](PartOf<Body> self, const vec3& impulse, const vec3& place) { self->PushAt(impulse, place); });
	api.Function("Force", {"force"}, "In newtons, for one step: an engine calls it in every FixedUpdate.",
		[](PartOf<Body> self, const vec3& force) { self->Force(force); });
	api.Function("ForceAt", {"force", "place"}, "The same at a place in the world.",
		[](PartOf<Body> self, const vec3& force, const vec3& place) { self->ForceAt(force, place); });
	api.Function("Turn", {"impulse"}, "A kick around an axis: its length says how much, in kg m²/s.",
		[](PartOf<Body> self, const vec3& impulse) { self->Turn(impulse); });
	api.Field("IsAsleep", "It has come to rest, and costs nothing until something touches it.",
		[](PartOf<Body> self) { return self->IsAsleep; });

	api.Component("Character");
	api.Field(
		"FallsThrough", "While it is true it lets go of colliders that are IsOneWay.", [](PartOf<Character> self)
		{ return self->FallsThrough; }, [](PartOf<Character> self, bool falls) { self->FallsThrough = falls; });
	api.Field("IsOnGround", "It stands on something it can stand on.",
		[](PartOf<Character> self) { return self->IsOnGround; });
	api.Field("IsAtWall", "Something stops it at a side.", [](PartOf<Character> self) { return self->IsAtWall; });
	api.Field("IsAtCeiling", "Something above stops it.", [](PartOf<Character> self) { return self->IsAtCeiling; });
	api.Field("GroundNormal", "Of what is under it, even if that is too steep to stand on. All 0 in the air.",
		[](PartOf<Character> self) { return self->GroundNormal; });
	api.Field("GroundVelocity", "What it stands on carries it along with this, in m/s.",
		[](PartOf<Character> self) { return self->GroundVelocity; });
	api.Field("Ground", "What it stands on, or nil.",
		[](ScriptCall& call, PartOf<Character> self) -> std::optional<Entity>
		{
			const Entity ground = call.Game().Content().Find(self->Ground);
			return ground == Entity::None ? std::nullopt : std::optional(ground);
		});

	api.Component("Joint");
	api.Field(
		"IsBroken", "Set to true it lets go. Set back to false it holds again, as the two stand then.",
		[](PartOf<Joint> self) { return self->IsBroken; },
		[](PartOf<Joint> self, bool isBroken) { self->IsBroken = isBroken; });
	api.Field("Travel", "How far it has turned or gone, in degrees or metres. Of a Distance how long it is.",
		[](PartOf<Joint> self) { return self->Travel; });
	api.Field("Force", "With how much it holds, in N.", [](PartOf<Joint> self) { return self->Force; });
	api.Field("Torque", "The same around its axes, in N m.", [](PartOf<Joint> self) { return self->Torque; });

	api.Component("Animator");
	api.Function("Play", {"motion"}, "One of its Motions from its beginning, also if it is being played already.",
		[](PartOf<Animator> self, const std::string& motion)
		{
			if (!self->Find(motion))
			{
				std::vector<std::string> known;
				for (const Motion& each : self->Motions)
					known.push_back(each.Name);
				FailScript(std::format("it has no motion \"{}\".{}{}", motion, Suggest(motion, known),
					known.empty() ? "" : " There are " + JoinWords(known)));
			}
			self->Play(motion);
		});
	api.Function("Set", {"parameter", "value"},
		"Sets a parameter of its Animation Graph: a number, true and false, a Vec3 such as the WorldPosition of what a "
		"Look At follows, or for a Quat a Rotation such as the WorldRotation of what a foot stands on.",
		[](ScriptCall& call, PartOf<Animator> self, const std::string& parameter, LuaAnything value)
		{
			const bool isVec3 = Detail::LuaType<vec3>::Is(call.L, value.Index),
					   isRotation = Detail::LuaType<quat>::Is(call.L, value.Index);
			CheckKind(call, *self.Is, parameter,
				isVec3       ? ParameterKind::Vec3
				: isRotation ? ParameterKind::Quat
							 : ParameterKind::Number);
			if (isVec3)
				self->Set(parameter, Detail::LuaType<vec3>::Get(call.L, value.Index, {"value"}));
			else if (isRotation)
				self->Set(parameter, Detail::LuaType<quat>::Get(call.L, value.Index, {"value"}));
			else if (lua_type(call.L, value.Index) == LUA_TBOOLEAN)
				self->Set(parameter, lua_toboolean(call.L, value.Index) != 0);
			else if (Detail::LuaType<float>::Is(call.L, value.Index))
				self->Set(parameter, static_cast<float>(lua_tonumber(call.L, value.Index)));
			else
				FailScript(std::format("value has to be a number, true or false, a Vec3 or a Rotation, not {}",
					DescribeAt(call.L, value.Index)));
		});
	api.Function("Fire", {"trigger"}, "Sets off a trigger of its Animation Graph.",
		[](PartOf<Animator> self, const std::string& trigger) { self->Fire(trigger); });
	api.Function("Progress", {"motion"},
		"How far through a motion, or a state of its Animation Graph, it is: from 0 to 1, or nil if that is not "
		"played now.",
		[](ScriptCall& call, PartOf<Animator> self, const std::string& motion) -> std::optional<float>
		{
			if (self->Graph)
				return ProgressInGraph(call, *self.Is, motion);
			for (auto track = self->Tracks.rbegin(); track != self->Tracks.rend(); ++track)
				if (track->Name == motion)
					return track->Phase;
			return std::nullopt;
		});
	api.Function("State", {"machine"},
		"The name of the state that a State Machine of its Animation Graph is in. Without the machine's name the first "
		"one.",
		[](ScriptCall& call, PartOf<Animator> self,
			const std::optional<std::string>& machine) -> std::optional<std::string>
		{
			const std::shared_ptr<const AnimationGraph> graph = GraphOf(call, *self.Is);
			for (const GraphMachinePlay& play : self->InGraph.Machines)
			{
				const GraphNode* node = graph->Find(play.Node);
				if (!node || play.Stays.empty() || (machine && !IsSameName(node->Label, *machine)))
					continue;
				const GraphState* state = graph->FindState(play.Stays.back().State);
				return state ? std::optional(state->Name) : std::nullopt;
			}
			return std::nullopt;
		});

	api.Component("SpriteAnimator");
	api.Function("Play", {"clip"}, "A clip of its texture from its beginning, also if it is being played already.",
		[](PartOf<SpriteAnimator> self, const std::string& clip) { self->Play(clip); });
	api.Field("HasEnded", "The clip came to its end: one that does not loop and has none to follow.",
		[](PartOf<SpriteAnimator> self) { return self->HasEnded; });
	api.Field("Seconds", "How far into the clip it is.", [](PartOf<SpriteAnimator> self) { return self->Seconds; });

	api.Component("ParticleSource");
	api.Function("Play", {},
		"From its beginning, also when it is being played already. What is still in the air from "
		"before is gone. Setting IsPlaying keeps it.",
		[](PartOf<ParticleSource> self) { self->Play(); });
	api.Function("Set", {"parameter", "value"},
		"Sets a parameter of its effect, for this source alone: a number, a Vec3 or a Color.",
		[](ScriptCall& call, PartOf<ParticleSource> self, const std::string& parameter, LuaAnything value)
		{ self->Set(parameter, ReadParticleValue(call, *self.Is, parameter, value)); });
	api.Field("Seconds", "How long it has been playing, by its own time. Below 0: it has not begun.",
		[](PartOf<ParticleSource> self) { return self->Seconds; });

	api.Component("SoundSource");
	api.Function("Play", {}, "From its beginning, also when it is being played already.",
		[](PartOf<SoundSource> self) { self->Play(); });
	api.Field("Seconds", "How far into the sound it is.", [](PartOf<SoundSource> self) { return self->Seconds; });

	api.Component("TileMap");
	api.Function("Get", {"x", "y"},
		"The number of the picture in a cell, from 0, or nil for an empty one. Cell 0, 0 lies right above and to the "
		"right of the entity.",
		[](PartOf<TileMap> self, int x, int y) -> std::optional<int>
		{
			const int tile = self->At(CellOf(x, y));
			return tile == Tile::Nothing ? std::nullopt : std::optional(Tile::Unpack(tile).Frame);
		});
	api.Function("Put", {"x", "y", "tile"}, "Puts a picture into a cell, by its number from 0. Nil empties it.",
		[](PartOf<TileMap> self, int x, int y, std::optional<int> tile)
		{
			if (tile && (*tile < 0 || *tile >= Tile::MostFrames))
				FailScript(std::format("there is no picture {}: they are counted from 0", *tile));
			self->Put(CellOf(x, y), tile.value_or(Tile::Nothing));
			if (!tile)
				self->DropEmpty();
		});
	api.Function("CellAt", {"place"}, "The two numbers of the cell in which a place in the world lies.",
		   [](ScriptCall& call, LuaPart* self, const vec3& place)
		   {
			   const ScriptGame& game = call.Game();
			   const TileMap* map = game.Content().TryGet<TileMap>(self->At);
			   if (!map)
				   FailScript("it is no TileMap");
			   const Result<std::shared_ptr<const Texture>> texture = game.Assets().Load<Texture>(map->Texture);
			   const vec2 size = CellSizeOf(*map, texture ? ShownShape(ShapesOf(**texture), 0) : FrameShape());
			   const vec3 local = vec3(glm::inverse(WorldMatrix(game.Content(), self->At)) * vec4(place, 1));
			   lua_pushinteger(call.L, static_cast<lua_Integer>(std::floor(local.x / size.x)));
			   lua_pushinteger(call.L, static_cast<lua_Integer>(std::floor(local.y / size.y)));
			   return Results{2};
		   })
		.Returns = "integer, integer";
}

} // namespace Engine
