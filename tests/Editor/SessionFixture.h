#pragma once
#include "Editor/Session.h"
#include "Engine/Core/Log.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/World/Scene.h"
#include "Engine/World/Transform.h"
#include "Unit/SampleComponents.h"

namespace Engine::Editor
{

// An editor without a window, with the components of the tests.
struct SessionFixture
{
	explicit SessionFixture(std::vector<System> systems = {MakeMover()}, PluginFolders plugins = {})
	{
		Log::SetEcho(false);
		AddEngineComponents(Components);
		Samples::Register(Components);
		Editor = std::make_unique<Session>(Components, std::move(systems), std::move(plugins));
	}

	// Something that happens in a game: everything with a Transform goes three metres a second to where the project's
	// action "Move" points.
	static System MakeMover()
	{
		return {"Mover", "test", [](StepContext& context)
			{
				const ActionState* move = context.Input.Find("Move");
				if (!move)
					return;
				context.Content.Each<Transform>([&](Entity, Transform& transform)
					{ transform.Position += vec3(move->Value.x, 0, -move->Value.y) * 3.0f * context.Seconds; });
			}};
	}

	Json Run(std::string_view command, std::string_view arguments = "{}", const RunOptions& options = {})
	{
		Result<Json> result = Editor->Run(command, *ReadJson(arguments), options);
		REQUIRE_MESSAGE(result.IsOk(), result.GetError().Describe());
		return result.Take();
	}
	std::string FailureOf(std::string_view command, std::string_view arguments = "{}")
	{
		const std::string before = Text();
		const Result<Json> result = Editor->Run(command, *ReadJson(arguments));
		CHECK_EQ(Text(), before); // A command that fails has changed nothing.
		return result ? "no error" : result.GetError().Describe();
	}
	std::string Create(std::string_view name, std::string_view parent = {})
	{
		Json arguments = Json::MakeObject({{"Name", name}});
		if (!parent.empty())
			arguments.Set("Parent", parent);
		return Editor->Run("Entity.Create", arguments)->Find("Entity")->AsString();
	}
	// Fills in ids for $1, $2, ...
	static std::string With(std::string text, const std::vector<std::string>& ids)
	{
		for (size_t i = 0; i < ids.size(); i++)
			for (size_t at; (at = text.find("$" + std::to_string(i + 1))) != std::string::npos;)
				text.replace(at, 2, "\"" + ids[i] + "\"");
		return text;
	}
	std::string Text() const { return WriteJson(SaveScene(Editor->Scene())); }
	// "a(b c(d))"
	std::string Tree(Entity parent = Entity::None) const
	{
		std::string out;
		for (const Entity entity : Editor->Scene().ChildrenOf(parent))
		{
			out += (out.empty() ? "" : " ") + Editor->Scene().NameOf(entity);
			if (!Editor->Scene().ChildrenOf(entity).empty())
				out += "(" + Tree(entity) + ")";
		}
		return out;
	}
	Entity Find(std::string_view id) const { return Editor->Scene().Find(*EntityId::Parse(id)); }
	template <class T>
	const T& Get(std::string_view id) const
	{
		return *Editor->Scene().TryGet<T>(Find(id));
	}

	ComponentRegistry Components;
	std::unique_ptr<Session> Editor;
};

} // namespace Engine::Editor
