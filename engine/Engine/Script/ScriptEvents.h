#pragma once
// What scripts are told when something happens. Tables with these fields, which the reference describes.
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Reflect/Type.h"

#include <string>

struct lua_State;

namespace Engine
{

class ComponentRegistry;
class World;

struct ScriptTouch
{
	EntityId Other;
	EntityId Part;
	EntityId OtherPart;
	bool IsTrigger = false;
	vec3 Position{0.0f};
	vec3 Normal{0.0f};
	float Speed = 0;
};
void Describe(StructBuilder<ScriptTouch>& type);
ScriptTouch Tellable(const World& world, const Touch& touch);

struct ScriptBreak
{
	vec3 Position{0.0f};
	float Force = 0;
	float Torque = 0;
};
void Describe(StructBuilder<ScriptBreak>& type);

struct ScriptEvent
{
	std::string Name;
	std::string Motion;
};
void Describe(StructBuilder<ScriptEvent>& type);

// Lets entities have what components are registered.
void OpenComponentApi(lua_State* L, const ComponentRegistry& components);
// Gives the table on top of the stack what every script can do.
void AttachScriptBase(lua_State* L);

} // namespace Engine
