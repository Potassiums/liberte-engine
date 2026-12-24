#include "Engine/Script/ScriptEvents.h"

#include "Engine/World/World.h"

namespace Engine
{

void Describe(StructBuilder<ScriptTouch>& type)
{
	type.Name("Touch").Note("Two things that touch, seen from the one whose script is told");
	type.Field("Other", &ScriptTouch::Other, {.Note = "Nil if it is gone already"});
	type.Field("Part", &ScriptTouch::Part, {.Note = "With the Collider that touches, if a body has several"});
	type.Field("OtherPart", &ScriptTouch::OtherPart, {.Note = "The same of the other one"});
	type.Field("IsTrigger", &ScriptTouch::IsTrigger, {.Note = "One of the two is a trigger, so nothing is stopped"});
	type.Field("Position", &ScriptTouch::Position, {.Note = "Where, in the world"});
	type.Field("Normal", &ScriptTouch::Normal, {.Note = "Of the other's surface, towards this one"});
	type.Field("Speed", &ScriptTouch::Speed, {.Note = "How fast they came together", .Unit = "m/s"});
}

ScriptTouch Tellable(const World& world, const Touch& touch)
{
	const auto id = [&](Entity entity) { return world.IsAlive(entity) ? world.IdOf(entity) : EntityId(); };
	return {id(touch.Other), id(touch.Part), id(touch.OtherPart), touch.IsTrigger, touch.Position, touch.Normal,
		touch.Speed};
}

void Describe(StructBuilder<ScriptBreak>& type)
{
	type.Name("JointBreak").Note("A joint that had to hold more than it can");
	type.Field("Position", &ScriptBreak::Position, {.Note = "Where it held, in the world"});
	type.Field("Force", &ScriptBreak::Force, {.Note = "What it had to hold", .Unit = "N"});
	type.Field("Torque", &ScriptBreak::Torque, {.Unit = "N m"});
}

void Describe(StructBuilder<ScriptEvent>& type)
{
	type.Name("AnimationEvent").Note("Something that a clip told while it was played");
	type.Field("Name", &ScriptEvent::Name, {.Note = "As the clip calls it: \"Step\""});
	type.Field("Motion", &ScriptEvent::Motion, {.Note = "Which motion or clip it was"});
}

} // namespace Engine
