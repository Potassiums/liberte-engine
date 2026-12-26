// What the Details say of links: which Canvases one opens and what on it does so, and what a button opens.
#include "Editor/GameInterface/CanvasLinks.h"
#include "Editor/Window/GameInterface/InterfaceRows.h"

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

const std::string s_Ways[] = {"In its place", "On top of it"}; // As CanvasOpening.
constexpr const char* s_WayHint = "Whether this Canvas is hidden meanwhile, or can still be seen behind the other one";

int IndexOf(std::span<const Entity> entities, Entity entity)
{
	const auto at = std::ranges::find(entities, entity);
	return at == entities.end() ? -1 : int(at - entities.begin());
}

} // namespace

void InterfaceDetails::ChangeLink(EntityId from, size_t index, const char* name, Json value)
{
	Json arguments = Json::MakeObject({{"From", from.ToText()}, {"Index", static_cast<int64_t>(index)}});
	arguments.Set(name, std::move(value));
	Hold(s_Click, [&] { Do("Interface.Link", std::move(arguments)); });
}

void InterfaceDetails::RemoveLink(EntityId from, size_t index)
{
	Hold(s_Click,
		[&]
		{
			Do("Interface.Unlink", Json::MakeObject({{"From", from.ToText()}, {"Index", static_cast<int64_t>(index)}}));
		});
}

void InterfaceDetails::DrawLinks(Rows& rows)
{
	const World& world = Scene();
	const EntityId id = m_Ids.back();
	const Entity entity = world.Find(id);
	std::vector<Entity> others = CanvasesOf(world);
	std::erase(others, entity);
	if (others.empty())
		return;
	const std::vector<CanvasLink> links = world.TryGet<Engine::Canvas>(entity)->Links; // A command may move it.
	const bool wantsMenu = rows.Heading("Links", "##add link", Icon::Plus, "To a Canvas that this one opens");
	const ImVec2 below(ImGui::GetItemRectMin().x - Pixels(150), ImGui::GetItemRectMax().y + Pixels(2));
	if (wantsMenu)
		ImGui::OpenPopup("links");
	if (BeginPopupMenu("links", below))
	{
		for (const Entity other : others)
			if (MenuItem(std::format("{}###to {}", world.NameOf(other), int(other)).c_str(), Icon::Screen))
				Hold(s_Click,
					[&]
					{
						Do("Interface.Link",
							Json::MakeObject({{"From", id.ToText()}, {"To", world.IdOf(other).ToText()}}));
					});
		EndPopupMenu();
	}
	for (size_t i = 0; i < links.size(); i++)
	{
		const CanvasLink& link = links[i];
		const Entity to = world.Find(link.To), by = world.Find(link.By);
		if (to == Entity::None)
			continue;
		if (rows.Name(std::format("Opens {}", world.NameOf(to)).c_str(), std::format("##remove link {}", i).c_str(),
				"Remove the link"))
			return RemoveLink(id, i);
		std::vector<Entity> items;
		for (const Entity button : ButtonsOn(world, entity))
			if (button == by || !LinkBy(world, entity, button)) // One item opens one Canvas.
				items.push_back(button);
		std::vector<std::string> names;
		for (const Entity item : items)
		{
			const std::string words = WordsOn(world, item), &name = world.NameOf(item);
			names.push_back(words == name ? name : std::format("{} \"{}\"", name, words));
		}
		int chosen = IndexOf(items, by);
		if (chosen < 0) // Nobody has said it yet, or it is gone.
		{
			chosen = int(names.size());
			names.push_back("Choose an item");
		}
		float width = rows.Cell(0, 2);
		if (ChoiceField(std::format("##link item {}", i).c_str(), chosen, names, width) &&
			size_t(chosen) < items.size())
			ChangeLink(id, i, "By", world.IdOf(items[size_t(chosen)]).ToText());
		Hint("What a player clicks to open it");
		int way = int(link.Opens);
		width = rows.Cell(1, 2);
		if (ChoiceField(std::format("##link way {}", i).c_str(), way, s_Ways, width))
			ChangeLink(id, i, "Opens", ToJson(CanvasOpening(way)));
		Hint(s_WayHint);
		rows.Next();
	}
}

void InterfaceDetails::DrawOpens(Rows& rows)
{
	const World& world = Scene();
	if (m_Ids.size() != 1)
		return;
	const Entity item = world.Find(m_Ids.back()), canvas = CanvasAround(world, item);
	if (canvas == Entity::None || !world.Has<Engine::Button>(item))
		return;
	std::vector<Entity> targets = CanvasesOf(world);
	std::erase(targets, canvas);
	if (targets.empty())
		return;
	const EntityId from = world.IdOf(canvas);
	const std::optional<size_t> index = LinkBy(world, canvas, item);
	const CanvasLink link = index ? world.TryGet<Engine::Canvas>(canvas)->Links[*index] : CanvasLink();
	std::vector<std::string> names{"Nothing"};
	for (const Entity target : targets)
		names.push_back(world.NameOf(target));
	rows.Heading("A Click Opens");
	int chosen = index ? IndexOf(targets, world.Find(link.To)) + 1 : 0;
	float width = rows.Cell(0, index ? 2 : 1);
	if (ChoiceField("##opens", chosen, names, width))
	{
		if (chosen == 0)
			return RemoveLink(from, *index);
		Json arguments = Json::MakeObject({{"From", from.ToText()},
			{"To", world.IdOf(targets[size_t(chosen) - 1]).ToText()}, {"By", m_Ids.back().ToText()}});
		if (index)
			arguments.Set("Index", static_cast<int64_t>(*index));
		Hold(s_Click, [&] { Do("Interface.Link", std::move(arguments)); });
	}
	Hint("The Canvas that comes when a player clicks on this");
	if (index)
	{
		int way = int(link.Opens);
		width = rows.Cell(1, 2);
		if (ChoiceField("##opens way", way, s_Ways, width))
			ChangeLink(from, *index, "Opens", ToJson(CanvasOpening(way)));
		Hint(s_WayHint);
	}
	rows.Next();
}

} // namespace Engine::Editor::Ui
