#include "Buoys.h"
#include "Editor/PluginApi/EditorPlugin.h"
#include "Engine/PluginApi/PluginExport.h"
#include "Engine/Render/Components.h"
#include "Engine/World/Transform.h"

#include <format>

namespace Buoys
{

using namespace Engine::Editor;

struct RowArguments
{
	int Count = 3;
	float Distance = 2;
	EntityId Parent;
};
void Describe(StructBuilder<RowArguments>& type)
{
	type.Name("RowArguments");
	type.Field("Count", &RowArguments::Count, {.Min = 1, .Max = 100});
	type.Field("Distance", &RowArguments::Distance, {.Unit = "m"});
	type.Field("Parent", &RowArguments::Parent, {.Note = "Null: at the top"});
}

class BuoysEditor final : public EditorPlugin
{
public:
	Result<void> Register(EditorRegistrar& registrar) override
	{
		if (const Result<void> good = registrar.AddEdit<RowArguments>(
				{"PlaceRow", "Row of buoys", "Places buoys in a row and returns their ids as Entities."}, PlaceRow);
			!good)
			return good;
		if (const Result<void> good =
				registrar.AddQuery<NoArguments>({"Count", "Count the buoys", "How many buoys the scene has, as Count."},
					[this](const NoArguments&) { return Count(); });
			!good)
			return good;
		return registrar.AddAction<NoArguments>(
			{"PlaceTwice", "Two rows of buoys", "Places two rows as one step, by the editor's own commands."},
			[this](const NoArguments&) { return PlaceTwice(); });
	}
	Result<void> Start(EditorHost& host) override
	{
		m_Host = &host;
		host.RunTask(
			"Sum",
			[this](std::stop_token)
			{
				for (int i = 1; i <= 100; i++)
					m_Sum += i;
			},
			[this] { m_Host->Log(PluginHost::Level::Info, std::format("the sum is {}", m_Sum)); });
		return {};
	}

private:
	static Result<Json> PlaceRow(EditAccess& edit, const RowArguments& arguments)
	{
		Entity parent = Entity::None;
		if (arguments.Parent)
		{
			const Result<Entity> found = edit.Find(arguments.Parent);
			if (!found)
				return found.GetError();
			parent = *found;
		}
		Json ids = Json::MakeArray();
		for (int i = 0; i < arguments.Count; i++)
		{
			const Result<Entity> entity = edit.Create(std::format("Buoy {}", i + 1), parent);
			if (!entity)
				return entity.GetError();
			const vec3 place(static_cast<float>(i) * arguments.Distance, 0, 0);
			for (const Result<void>& good : {edit.Set(*entity, Transform{.Position = place}), edit.Set(*entity, Buoy{}),
					 edit.Set(*entity, MeshRenderer{.Mesh = ProvidedId("example.buoys", "Cones", "Mesh", "4")})})
				if (!good)
					return good.GetError();
			ids.Append(edit.Scene().IdOf(*entity).ToText());
		}
		return Json::MakeObject({{"Entities", std::move(ids)}});
	}
	Result<Json> Count() const
	{
		int count = 0;
		m_Host->Scene().Each<Buoy>([&](Entity, const Buoy&) { count++; });
		return Json::MakeObject({{"Count", count}});
	}
	Result<Json> PlaceTwice() const
	{
		if (Result<Json> begun = m_Host->Run("Edit.BeginGroup", Json::MakeObject({{"Label", "Two rows"}})); !begun)
			return begun;
		for (int i = 0; i < 2; i++)
			if (Result<Json> row = m_Host->Run("example.buoys/PlaceRow", Json::MakeObject()); !row)
			{
				static_cast<void>(m_Host->Run("Edit.CancelGroup", Json::MakeObject()));
				return row;
			}
		return m_Host->Run("Edit.EndGroup", Json::MakeObject());
	}

	EditorHost* m_Host = nullptr;
	int m_Sum = 0;
};

} // namespace Buoys

ENGINE_EDITOR_PLUGIN(Buoys::BuoysEditor)
