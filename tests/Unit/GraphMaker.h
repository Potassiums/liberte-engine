#pragma once
// Animation graphs for tests, in few words.
#include "Engine/Animation/AnimationGraph.h"

#include <doctest/doctest.h>

namespace Tests
{

struct GraphMaker
{
	Engine::AnimationGraph Graph;

	uint32_t Add(Engine::GraphNodeKind kind, std::initializer_list<std::pair<const char*, Engine::Json>> values = {},
		const std::string& code = "", uint32_t state = 0)
	{
		Engine::GraphNode node = Engine::MakeGraphNode(kind);
		node.Id = Graph.FreeId();
		node.State = state;
		node.Code = code;
		for (const auto& [name, value] : values)
			node.Values.Set(name, value);
		Graph.Nodes.push_back(node);
		return node.Id;
	}
	void Wire(uint32_t from, uint32_t to, const char* input)
	{
		const Engine::Result<void> good = Graph.Connect({from, to, input});
		REQUIRE_MESSAGE(good.IsOk(), good.GetError().Message);
	}
	uint32_t State(uint32_t machine, const char* name) { return Graph.AddState(machine, name, Engine::vec2(0)); }
	// Linear, and without a condition when that is empty: then it waits for the end.
	uint32_t Change(uint32_t machine, uint32_t from, uint32_t to, const char* condition, float seconds = 0)
	{
		Engine::GraphTransition change;
		change.Id = Graph.FreeId();
		change.Machine = machine;
		change.From = from;
		change.To = to;
		change.Condition = condition;
		change.Wait = *condition ? Engine::TransitionWait::Condition : Engine::TransitionWait::Finished;
		change.Seconds = seconds;
		change.Curve = Engine::TransitionCurve::Linear;
		Graph.Transitions.push_back(change);
		return change.Id;
	}
	void Number(const char* name, float start = 0)
	{
		Graph.Parameters.push_back({name, Engine::ParameterKind::Number, start});
	}
	void Switch(const char* name, bool start = false)
	{
		Graph.Parameters.push_back({name, Engine::ParameterKind::Switch, float(start)});
	}
	void Vec3(const char* name, Engine::vec3 start = Engine::vec3(0))
	{
		Graph.Parameters.push_back({.Name = name, .Kind = Engine::ParameterKind::Vec3, .StartVec3 = start});
	}
	void Quat(const char* name, Engine::quat start = Engine::quat(1, 0, 0, 0))
	{
		Graph.Parameters.push_back({.Name = name, .Kind = Engine::ParameterKind::Quat, .StartQuat = start});
	}
	void Trigger(const char* name) { Graph.Parameters.push_back({name, Engine::ParameterKind::Trigger}); }
	uint32_t Reads(const char* parameter, uint32_t state = 0)
	{
		const uint32_t id = Add(Engine::GraphNodeKind::Parameter, {}, "", state);
		Graph.Find(id)->Parameter = parameter;
		return id;
	}
};

} // namespace Tests
