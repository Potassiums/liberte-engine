#include "Editor/Window/Effects/EffectsPanel.h"

#include "Editor/Window/CanvasLook.h"
#include "Editor/Window/ItemBook.h"
#include "Engine/Particles/ParticleProgram.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_HeaderHeight = 34;
constexpr float s_LeastForSide = 400; // Points of width, below which the page shows the cards only.

// As text in the clipboard, so that it goes from one effect to another, and into a message to somebody.
constexpr const char *s_CopiedModule = "ParticleModule", *s_CopiedEmitter = "ParticleEmitter";

std::string TitleOf(const ParticleModule& module)
{
	return InfoOf(module.Kind).Name;
}

std::string NameOfEffect(EmitterStart start)
{
	return start == EmitterStart::Empty ? "New Effect" : NameOf(start);
}

} // namespace

std::string NameOf(EmitterStart start)
{
	return TypeOf<EmitterStart>().Values[static_cast<size_t>(start)].Name;
}

Icon IconOf(EmitterStart start)
{
	switch (start)
	{
	case EmitterStart::Fountain:
		return Icon::Drop;
	case EmitterStart::Smoke:
		return Icon::Cloud;
	case EmitterStart::Dust:
		return Icon::Wind;
	case EmitterStart::Shards:
		return Icon::Cube;
	case EmitterStart::Empty:
		return Icon::Axes;
	default:
		return Icon::Effect;
	}
}

const EffectsPanel::ListText& EffectsPanel::TextOfList(Part list)
{
	static constexpr ListText start{
		"Start", "When a Particle Begins", "Done once to each particle, from the first to the last"},
		update{"Update", "While It Lives", "Done to each particle in every step, from the first to the last"};
	return list == Part::Start ? start : update;
}

// --- what is shown ---

AssetId EffectsPanel::Clicked() const
{
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	AssetId clicked;
	if (m_Workspace.IsAssetInDetails)
		clicked = m_Workspace.SelectedAssets.empty() ? AssetId() : m_Workspace.SelectedAssets.back();
	else if (const std::vector<EntityId> selected = m_Workspace.Selected(); !selected.empty())
	{
		const World& world = m_Workspace.Edited.Shown();
		const Entity entity = world.Find(selected.back()); // A game that is played may have deleted it.
		if (const ParticleSource* source = entity == Entity::None ? nullptr : world.TryGet<ParticleSource>(entity))
			clicked = source->Effect;
	}
	const AssetEntry* entry = assets.Find(clicked);
	return entry && entry->Kind == ParticleEffect::s_AssetKind ? clicked : AssetId();
}

EntityId EffectsPanel::SourceWithout() const
{
	const std::vector<EntityId> selected = m_Workspace.Selected();
	if (m_Workspace.IsAssetInDetails || selected.empty() || !m_Workspace.IsEditing())
		return {};
	const World& world = m_Workspace.Edited.Scene();
	const Entity entity = world.Find(selected.back());
	const ParticleSource* source = entity == Entity::None ? nullptr : world.TryGet<ParticleSource>(entity);
	return source && !m_Workspace.Edited.Assets().Find(source->Effect) ? selected.back() : EntityId();
}

void EffectsPanel::Follow()
{
	if (m_Asset && !m_Workspace.Edited.Assets().Find(m_Asset))
	{
		TurnTo({});
		m_IsPinned = false;
	}
	// What has no effect changes nothing here: one looks at a light and goes on with the smoke. But the page is not
	// empty while something is selected that has one.
	const AssetId clicked = Clicked();
	if (clicked == m_LastClicked && (m_Asset || !clicked))
		return;
	m_LastClicked = clicked;
	if (clicked && !m_IsPinned)
		TurnTo(clicked);
}

void EffectsPanel::TurnTo(AssetId effect)
{
	if (effect == m_Asset)
		return;
	m_Asset = effect;
	m_Effect.reset();
	m_Seconds = 0;
	m_IsHeld = false;
	m_Look = {.HasFloor = m_Look.HasFloor};
	m_Pull.reset();
	m_Renamed.reset();
	Choose({.What = Part::Emitter});
	m_HasToShow = true;
}

void EffectsPanel::Load()
{
	m_Problem.clear();
	if (!m_Asset)
	{
		m_Effect.reset();
		return;
	}
	const Result<std::shared_ptr<const ParticleEffect>> effect =
		m_Workspace.Edited.Assets().Load<ParticleEffect>(m_Asset);
	if (!effect)
	{
		m_Effect.reset();
		m_Problem = effect.GetError().Describe();
		return;
	}
	if (m_Effect == *effect)
		return;
	m_Effect = *effect;
	KeepChoice();
	m_Tails.clear();
	for (const ParticleEmitter& emitter : m_Effect->Emitters)
	{
		ParticleEffect alone{.Emitters = {emitter}, .Parameters = m_Effect->Parameters};
		alone.Emitters[0].IsOn = true;
		alone.Emitters[0].Loops = false;
		m_Tails.push_back(static_cast<float>(SpanOf(alone, {}).Life));
	}
}

void EffectsPanel::KeepChoice()
{
	const std::vector<ParticleEmitter>& all = m_Effect->Emitters;
	const size_t before = std::exchange(m_Count, all.size());
	if (m_Renamed && *m_Renamed >= all.size())
		m_Renamed.reset();
	if (m_Chosen.What == Part::Effect)
		return;
	if (!m_ChosenName.empty())
	{
		const auto now = std::ranges::find(all, m_ChosenName, &ParticleEmitter::Name);
		if (now != all.end())
			m_Chosen.Emitter = static_cast<size_t>(now - all.begin());
		else if (all.size() != before) // Else it only got another name.
			m_Chosen = {};
	}
	if (m_Chosen.Emitter >= all.size())
		m_Chosen = {};
	if (m_Chosen.What == Part::Effect)
		return;
	m_ChosenName = ChosenEmitter().Name;
	if (!IsModule(m_Chosen.What))
		return;
	const ParticleModule* module = ChosenModule();
	if (module && m_ChosenKind == ParticleModuleKind::Count)
		m_ChosenKind = module->Kind;
	if (!module || module->Kind != m_ChosenKind)
		m_Chosen = {.What = Part::Emitter, .Emitter = m_Chosen.Emitter};
}

const ParticleModule* EffectsPanel::ChosenModule() const
{
	if (!IsModule(m_Chosen.What) || m_Chosen.Emitter >= m_Effect->Emitters.size())
		return nullptr;
	const std::vector<ParticleModule>& list = ListOf(ChosenEmitter(), m_Chosen.What);
	return m_Chosen.Module < list.size() ? &list[m_Chosen.Module] : nullptr;
}

void EffectsPanel::Choose(Choice choice)
{
	m_Chosen = choice;
	m_ChosenName.clear();
	m_ChosenKind = ParticleModuleKind::Count;
	if (!m_Effect || choice.What == Part::Effect)
		return;
	if (choice.Emitter < m_Effect->Emitters.size())
		m_ChosenName = ChosenEmitter().Name;
	if (const ParticleModule* module = m_ChosenName.empty() ? nullptr : ChosenModule())
		m_ChosenKind = module->Kind;
}

void EffectsPanel::ChooseShown(Choice choice)
{
	Choose(choice);
	m_HasToShow = true;
}

bool EffectsPanel::CanEdit() const
{
	return m_Workspace.IsEditing() && m_Asset && m_Workspace.Edited.Assets().EditableTypeOf(m_Asset);
}

bool EffectsPanel::CanAdd() const
{
	return m_Asset ? m_Effect && CanEdit() : m_Workspace.IsEditing();
}

// --- the frame ---

void EffectsPanel::Draw(Workspace&)
{
	Follow();
	Load();
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	DrawHeader();
	const ImVec2 at = ImGui::GetCursorScreenPos(), room = ImGui::GetContentRegionAvail();
	if (room.y > Pixels(20) && room.x > Pixels(40))
	{
		if (!m_Problem.empty())
			DrawUnreadable();
		else if (!m_Effect)
			DrawCards(room);
		else
		{
			// On a narrow page the values take the room of the picture: without them nothing can be changed.
			const bool hasSide = m_Workspace.Settings().Effects.Side && room.x > Pixels(s_LeastForSide),
					   hasPicture = room.x > Pixels(700) || (!hasSide && room.x > Pixels(s_LeastForSide));
			const float side = hasSide ? std::floor(std::min(Pixels(330), room.x * 0.5f)) : 0,
						picture =
							hasPicture ? std::floor(std::min(std::max(room.y * 1.2f, Pixels(200)), room.x * 0.32f)) : 0;
			if (hasPicture)
				DrawPreview({picture, room.y});
			ImGui::SetCursorScreenPos({at.x + picture, at.y});
			DrawCards({room.x - picture - side, room.y});
			if (hasSide)
			{
				ImGui::SetCursorScreenPos({at.x + room.x - side, at.y});
				DrawSide({side, room.y});
			}
		}
	}
	ImGui::PopStyleVar();
	DrawPopups();
	UseKeys();
	m_Rows.CarryOut();
}

void EffectsPanel::DrawUnreadable()
{
	ImGui::PushStyleColor(ImGuiCol_ChildBg, s_CanvasGround);
	ImGui::BeginChild("no effect", ImGui::GetContentRegionAvail());
	ImGui::PopStyleColor();
	EmptyNote(Icon::Warning, "The effect cannot be read", m_Problem.c_str());
	ImGui::EndChild();
}

// --- the header ---

void EffectsPanel::DrawHeader()
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x, height = Pixels(s_HeaderHeight),
				y = at.y + std::floor((height - FieldHeight()) / 2), each = Pixels(28);
	list->AddRectFilled({at.x, at.y + height - 1}, {at.x + width, at.y + height}, s_Colors.Line);
	const bool hasWords = width > Pixels(760);
	float x = at.x + Pixels(6);
	const auto menu = [&](const char* name, Icon icon, Menu which, bool isEnabled, const char* hint)
	{
		ImGui::SetCursorScreenPos({x, y});
		if (Button(std::format("{}###{}", hasWords ? name : "", name).c_str(), icon,
				{.IsEnabled = isEnabled, .Opens = true}, hint))
			Open(which, {ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + Pixels(2)});
		x = ImGui::GetItemRectMax().x + Pixels(2);
	};
	menu("New Effect", Icon::CreateNew, Menu::NewEffect, m_Workspace.IsEditing(),
		"Another effect, in a file of its own. It begins with an emitter that works");
	menu("Add Emitter", Icon::Plus, Menu::AddEmitter, CanAdd(), "Another source of particles in this one");

	float right = at.x + width - Pixels(5) - each;
	EffectSettings& settings = m_Workspace.Settings().Effects;
	ImGui::SetCursorScreenPos({right, y});
	const bool hasRoom = width > Pixels(s_LeastForSide);
	if (Button("##effect values", Icon::Drawer,
			{.IsOn = settings.Side && hasRoom, .IsEnabled = hasRoom, .IsQuiet = true, .Width = each - Pixels(2)},
			hasRoom ? "Show the values of what is chosen"
					: "The values of what is chosen\nThis page is too narrow for them"))
		settings.Side = !settings.Side;
	const char* const place = "Put into Scene";
	const float wide = hasWords ? TextWidth(place) + Pixels(40) : each;
	right -= wide + Pixels(4);
	ImGui::SetCursorScreenPos({right, y});
	if (Button(std::format("{}###{}", hasWords ? place : "", place).c_str(), Icon::Upright,
			{.IsEnabled = m_Effect && m_Workspace.IsEditing(), .Width = wide},
			"Something that plays this effect, in the middle of the viewport"))
		m_Rows.Later([this] { m_Workspace.AssetToPlace = m_Asset; });
	DrawSubject(x + Pixels(10), right - Pixels(10), y);
	ImGui::SetCursorScreenPos({at.x, at.y + height});
	ImGui::Dummy({0, 0}); // Dear ImGui wants something there if nothing follows.
}

void EffectsPanel::DrawSubject(float left, float right, float y)
{
	const float room = right - left, each = Pixels(28), name = std::min(Pixels(280), room - each - Pixels(4)),
				all = name + each + Pixels(4);
	if (name < Pixels(70))
		return;
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float x = std::floor(std::clamp(
		window->Pos.x + (window->Size.x - all) / 2, left, std::max(left, right - all))); // In the middle, if it can be.
	ImGui::SetCursorScreenPos({x, y});
	AssetId shown = m_Asset;
	const bool isFollowed = !m_IsPinned && !m_Workspace.IsAssetInDetails && Clicked(); // It would be shown again.
	if (m_Field.Draw(
			m_Workspace, shown, ParticleEffect::s_AssetKind, name, {.None = "No Effect", .HasNone = !isFollowed}))
	{
		TurnTo(shown);
		if (!shown && !m_IsPinned && m_Workspace.IsAssetInDetails && Clicked())
			m_Workspace.IsAssetInDetails = false; // What is selected in the scene is meant again, as in Details.
		if (shown && !m_IsPinned) // As if it had been clicked, so that everything else is about it as well.
		{
			m_Workspace.SelectedAssets = {shown};
			m_Workspace.IsAssetInDetails = true;
			m_LastClicked = shown;
		}
	}
	ImGui::SetCursorScreenPos({x + name + Pixels(4), y});
	if (Button("##pin effect", Icon::Pin,
			{.IsOn = m_IsPinned, .IsEnabled = m_Asset || m_IsPinned, .Width = each - Pixels(2)},
			m_IsPinned ? "Follow what is selected again" : "Keep this one here, whatever is selected"))
	{
		m_IsPinned = !m_IsPinned;
		m_LastClicked = {};
	}
}

// --- the menus ---

void EffectsPanel::Open(Menu menu, ImVec2 at)
{
	m_ToOpen = menu;
	m_MenuAt = at;
}

void EffectsPanel::DrawPopups()
{
	constexpr std::array ids = {"", "new effect", "add emitter", "add module", "emitter", "module", "effect"};
	if (const Menu menu = std::exchange(m_ToOpen, Menu::None); menu != Menu::None)
		ImGui::OpenPopup(ids[size_t(menu)]);
	const auto draw = [&](Menu menu, bool isThere, const auto& fill)
	{
		if (!BeginPopupMenu(ids[size_t(menu)], m_MenuAt))
			return;
		if (isThere)
			fill();
		else
			ImGui::CloseCurrentPopup();
		EndPopupMenu();
	};
	const auto starts = [&](const auto& run)
	{
		for (size_t i = 0; i < static_cast<size_t>(EmitterStart::Count); i++)
			if (const auto start = static_cast<EmitterStart>(i); MenuItem(NameOf(start).c_str(), IconOf(start)))
				run(start);
	};
	const bool canEdit = m_Effect && CanEdit();
	draw(Menu::NewEffect, m_Workspace.IsEditing(),
		[&]
		{
			MenuHeading("Begin With");
			starts([&](EmitterStart start) { NewEffect(start); });
		});
	draw(Menu::AddEmitter, CanAdd(), [&] { starts([&](EmitterStart start) { AddEmitter(start); }); });
	draw(Menu::AddModule, canEdit && m_AddTo.Emitter < m_Effect->Emitters.size(), [&] { DrawModuleKinds(); });
	draw(Menu::Emitter, m_Effect && m_Chosen.What == Part::Emitter, [&] { DrawEmitterMenu(); });
	draw(Menu::Module, m_Effect && ChosenModule(), [&] { DrawModuleMenu(); });
	draw(Menu::Ground, CanAdd(),
		[&]
		{
			if (BeginMenu("Add Emitter", Icon::Plus))
			{
				starts([&](EmitterStart start) { AddEmitter(start); });
				EndMenu();
			}
			if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, CanPaste()))
				Paste();
		});
}

void EffectsPanel::DrawModuleKinds()
{
	const char* group = "";
	for (size_t i = 0; i < static_cast<size_t>(ParticleModuleKind::Count); i++)
	{
		const ParticleModuleInfo& info = InfoOf(static_cast<ParticleModuleKind>(i));
		if (!Fits(info, m_AddTo.What))
			continue;
		if (std::string_view(group) != info.Group)
			MenuHeading(group = info.Group);
		if (MenuItem(info.Name))
			AddModule(m_AddTo, MakeParticleModule(info.Kind));
		Hint(info.Note);
	}
}

void EffectsPanel::DrawEmitterMenu()
{
	const bool canEdit = CanEdit();
	const size_t at = m_Chosen.Emitter, count = m_Effect->Emitters.size();
	if (MenuItem("Rename", Icon::Rename, "F2", false, canEdit))
		Rename(at);
	if (MenuItem("Shown", Icon::Eye, "H", ChosenEmitter().IsOn, canEdit))
		Switch(m_Chosen);
	const auto isAlone = [&]
	{
		for (size_t i = 0; i < count; i++)
			if (m_Effect->Emitters[i].IsOn != (i == at))
				return false;
		return true;
	};
	if (const bool isOnly = isAlone(); MenuItem("Only This One", Icon::Target, nullptr, isOnly, canEdit && count > 1))
	{
		SetEmitters(
			[&](std::vector<ParticleEmitter>& all)
			{
				for (size_t i = 0; i < all.size(); i++)
					all[i].IsOn = isOnly || i == at;
			});
	}
	Hint("The others are left out until this is chosen again");
	ImGui::Separator();
	if (MenuItem("Duplicate", Icon::Duplicate, "Ctrl+D", false, canEdit))
		Duplicate();
	if (MenuItem("Copy", Icon::Copy, "Ctrl+C"))
		Copy();
	if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, canEdit && CanPaste()))
		Paste();
	if (MenuItem("Move Left", Icon::Left, "Alt+Left", false, canEdit && at > 0))
		MoveChosen(-1);
	if (MenuItem("Move Right", Icon::Right, "Alt+Right", false, canEdit && at + 1 < count))
		MoveChosen(1);
	ImGui::Separator();
	if (MenuItem("Delete", Icon::Trash, "Del", false, canEdit))
		Remove();
}

void EffectsPanel::DrawModuleMenu()
{
	const bool canEdit = CanEdit();
	const size_t at = m_Chosen.Module, count = ListOf(ChosenEmitter(), m_Chosen.What).size();
	if (MenuItem("On", Icon::Eye, "H", ChosenModule()->IsOn, canEdit))
		Switch(m_Chosen);
	ImGui::Separator();
	if (MenuItem("Duplicate", Icon::Duplicate, "Ctrl+D", false, canEdit))
		Duplicate();
	if (MenuItem("Copy", Icon::Copy, "Ctrl+C"))
		Copy();
	if (MenuItem("Paste", Icon::Paste, "Ctrl+V", false, canEdit && CanPaste()))
		Paste();
	if (MenuItem("Move Up", Icon::Up, "Alt+Up", false, canEdit && at > 0))
		MoveChosen(-1);
	if (MenuItem("Move Down", Icon::Down, "Alt+Down", false, canEdit && at + 1 < count))
		MoveChosen(1);
	ImGui::Separator();
	if (MenuItem("Delete", Icon::Trash, "Del", false, canEdit))
		Remove();
}

// --- the keys ---

void EffectsPanel::UseKeys()
{
	const ImGuiIO& io = ImGui::GetIO();
	if (m_Workspace.InUse != PanelId::Effects || m_Workspace.HasGameInput || io.WantTextInput ||
		ImGui::IsMouseDown(0) || ImGui::GetDragDropPayload() || m_ToOpen != Menu::None ||
		ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
		return;
	const auto isPressed = [](ImGuiKeyChord keys) { return ImGui::IsKeyChordPressed(keys); };
	if (!m_Effect)
	{
		if (CanAdd() && isPressed(ImGuiMod_Shift | ImGuiKey_A))
			Open(Menu::AddEmitter, io.MousePos);
		else if (CanAdd() && isPressed(ImGuiMod_Ctrl | ImGuiKey_V))
			Paste();
		return;
	}
	const auto isWalked = [&](ImGuiKey key) { return io.KeyMods == 0 && ImGui::IsKeyPressed(key); }; // Goes on.
	const bool canEdit = CanEdit(), isEmitter = m_Chosen.What == Part::Emitter,
			   isPart = isEmitter || IsModule(m_Chosen.What);
	if (isPressed(ImGuiKey_Space))
		m_IsHeld = !m_IsHeld;
	else if (isPressed(ImGuiKey_Home))
		m_Seconds = 0;
	else if (isPressed(ImGuiKey_Escape))
		Choose(m_Chosen.What == Part::Effect || isEmitter ? Choice()
														  : Choice{.What = Part::Emitter, .Emitter = m_Chosen.Emitter});
	else if (isWalked(ImGuiKey_LeftArrow))
		Walk(-1, 0);
	else if (isWalked(ImGuiKey_RightArrow))
		Walk(1, 0);
	else if (isWalked(ImGuiKey_UpArrow))
		Walk(0, -1);
	else if (isWalked(ImGuiKey_DownArrow))
		Walk(0, 1);
	else if (isPart && isPressed(ImGuiMod_Ctrl | ImGuiKey_C))
		Copy();
	else if (!canEdit)
		return;
	else if (isPressed(ImGuiMod_Ctrl | ImGuiKey_V))
		Paste();
	else if (isPressed(ImGuiMod_Shift | ImGuiKey_A))
		Open(Menu::AddEmitter, io.MousePos);
	else if (!isPart)
		return;
	else if (isPressed(ImGuiKey_Delete) || isPressed(ImGuiKey_X))
		Remove();
	else if (isPressed(ImGuiMod_Ctrl | ImGuiKey_X))
	{
		Copy();
		Remove();
	}
	else if (isPressed(ImGuiMod_Ctrl | ImGuiKey_D))
		Duplicate();
	else if (isPressed(ImGuiKey_H))
		Switch(m_Chosen);
	else if (isEmitter && isPressed(ImGuiKey_F2))
		Rename(m_Chosen.Emitter);
	else if (isPressed(ImGuiMod_Alt | (isEmitter ? ImGuiKey_LeftArrow : ImGuiKey_UpArrow)))
		MoveChosen(-1);
	else if (isPressed(ImGuiMod_Alt | (isEmitter ? ImGuiKey_RightArrow : ImGuiKey_DownArrow)))
		MoveChosen(1);
}

// From one row to the next as they are on the cards, or to the same row of the next card.
void EffectsPanel::Walk(int cards, int rows)
{
	const std::vector<ParticleEmitter>& all = m_Effect->Emitters;
	if (all.empty())
		return;
	if (m_Chosen.What == Part::Effect)
	{
		ChooseShown({.What = Part::Emitter});
		return;
	}
	const auto rowsOf = [](size_t index, const ParticleEmitter& emitter)
	{
		std::vector<Choice> found{{Part::Emitter, index}};
		for (const Part list : {Part::Start, Part::Update})
			for (size_t i = 0; i < ListOf(emitter, list).size(); i++)
				found.push_back({list, index, i});
		found.push_back({Part::Look, index});
		return found;
	};
	const std::vector<Choice> here = rowsOf(m_Chosen.Emitter, ChosenEmitter());
	const ptrdiff_t row = std::ranges::find(here, m_Chosen) - here.begin();
	const auto card = static_cast<size_t>(
		std::clamp(static_cast<ptrdiff_t>(m_Chosen.Emitter) + cards, ptrdiff_t(0), std::ssize(all) - 1));
	const std::vector<Choice> there = rowsOf(card, all[card]);
	ChooseShown(there[static_cast<size_t>(std::clamp(row + rows, ptrdiff_t(0), std::ssize(there) - 1))]);
}

// --- what is done ---

void EffectsPanel::Set(Json values, bool isDone)
{
	m_Rows.Later(
		[this, id = m_Asset, values = std::move(values), isDone]
		{
			if (!values.AsObject().empty())
				m_Workspace.Run("Asset.Set", Json::MakeObject({{"Asset", id.ToText()}, {"Values", values}}),
					{.MergeKey = m_Workspace.DragKey()});
			if (isDone)
				m_Workspace.EndDrag();
		});
}

Json EffectsPanel::WithRenamed(Json values) const
{
	ParticleEffect renamed = *m_Effect;
	for (size_t i = 0; i < renamed.Parameters.size(); i++)
		if (const Json* const name = values.Find(std::format("Parameters[{}].Name", i)))
			renamed.RenameParameter(i, name->AsString());
	if (renamed.Emitters != m_Effect->Emitters)
		values.Set("Emitters", ToJson(renamed.Emitters));
	return values;
}

void EffectsPanel::SetEmitters(
	const std::function<void(std::vector<ParticleEmitter>& all)>& change, std::optional<Choice> then)
{
	std::vector<ParticleEmitter> all = m_Effect->Emitters;
	change(all);
	m_Rows.Later(
		[this, id = m_Asset, emitters = ToJson(all), then]
		{
			const std::optional<Json> done = m_Workspace.Run("Asset.Set",
				Json::MakeObject({{"Asset", id.ToText()}, {"Values", Json::MakeObject({{"Emitters", emitters}})}}));
			if (!done || !then)
				return;
			m_Effect.reset(); // It is another one now, in which `then` is meant.
			ChooseShown(*then);
		});
}

AssetId EffectsPanel::MakeEffect(const std::string& name, const std::vector<ParticleEmitter>& emitters)
{
	const EntityId source = SourceWithout();
	const std::optional<Json> made = m_Workspace.Run("Asset.Create",
		Json::MakeObject(
			{{"Path", FreePath(m_Workspace.Edited, "Effects", FileNameFrom(name, "New Effect") + ".particles")},
				{"Values", Json::MakeObject({{"Emitters", ToJson(emitters)}})}}));
	const std::optional<AssetId> effect =
		made ? AssetId::Parse(made->Find("Asset")->AsString()) : std::optional<AssetId>();
	if (!effect)
		return {};
	m_Workspace.NoteUse(*effect);
	TurnTo(*effect);
	if (source) // It was waiting for one.
		GiveTo(source, *effect);
	else
	{
		m_Workspace.SelectedAssets = {*effect};
		m_Workspace.IsAssetInDetails = true;
	}
	m_LastClicked = *effect;
	return *effect;
}

bool EffectsPanel::GiveTo(EntityId source, AssetId effect)
{
	return m_Workspace
		.Run("Component.Set",
			Json::MakeObject({{"Entities", ToJson(std::vector{source})}, {"Component", "ParticleSource"},
				{"Values", Json::MakeObject({{"Effect", effect.ToText()}})}}))
		.has_value();
}

void EffectsPanel::NewEffect(EmitterStart start)
{
	m_Rows.Later([this, start] { MakeEffect(NameOfEffect(start), {MakeEmitter(start)}); });
}

bool EffectsPanel::IsBlank() const
{
	return !m_Effect || (m_Asset == m_Begun && m_Effect->Emitters.empty());
}

void EffectsPanel::BeginEffect(const std::string& name, ParticleEmitter emitter)
{
	ParticleEffect whole = m_Effect ? *m_Effect : ParticleEffect();
	whole.Emitters = {std::move(emitter)};
	m_Rows.Later(
		[this, name, whole = std::move(whole), before = m_Effect ? m_Asset : AssetId()]
		{
			if (!CanBegin(m_Workspace, whole, CheckParticleEffect(whole)))
				return;
			Session& session = m_Workspace.Edited;
			session.BeginGroup("Add " + whole.Emitters[0].Name);
			const EntityId source = before ? SourceWithout() : EntityId();
			const AssetId effect = before ? before : MakeEffect(name, {});
			const bool isGood = effect &&
								m_Workspace.Run("Asset.Set",
									Json::MakeObject({{"Asset", effect.ToText()},
										{"Values", Json::MakeObject({{"Emitters", ToJson(whole.Emitters)}})}})) &&
								(!source || GiveTo(source, effect));
			static_cast<void>(isGood ? session.EndGroup() : session.CancelGroup());
			if (!isGood)
				return;
			m_Begun = effect;
			m_Effect.reset();
			ChooseShown({.What = Part::Emitter});
		});
}

void EffectsPanel::AddEmitter(EmitterStart start)
{
	if (IsBlank())
		return BeginEffect(NameOfEffect(start), MakeEmitter(start));
	m_Rows.Later(
		[this, id = m_Asset, start, count = m_Effect->Emitters.size()]
		{
			if (!m_Workspace.Run(
					"Particles.AddEmitter", Json::MakeObject({{"Effect", id.ToText()}, {"From", NameOf(start)}})))
				return;
			m_Effect.reset();
			ChooseShown({.What = Part::Emitter, .Emitter = count});
		});
}

void EffectsPanel::AddModule(Choice list, ParticleModule module)
{
	const std::vector<ParticleModule>& before = ListOf(m_Effect->Emitters[list.Emitter], list.What);
	list.Module = std::min(list.Module, before.size());
	m_Rows.Later(
		[this, id = m_Asset, name = m_Effect->Emitters[list.Emitter].Name, list, module = std::move(module)]
		{
			const std::string field = TextOfList(list.What).Field;
			const Json whole = ToJson(module);
			if (!m_Workspace.Run("Particles.AddModule",
					Json::MakeObject(
						{{"Effect", id.ToText()}, {"Emitter", name}, {"In", field}, {"Kind", *whole.Find("Kind")},
							{"Values", module.Values}, {"At", static_cast<int64_t>(list.Module)}})))
				return;
			m_Effect.reset();
			ChooseShown(list);
		});
}

void EffectsPanel::MoveModule(const Choice& from, Choice to, bool isCopy)
{
	const ParticleModule module = ListOf(m_Effect->Emitters[from.Emitter], from.What)[from.Module];
	const bool isSameList = from.Emitter == to.Emitter && from.What == to.What;
	if (!isCopy && isSameList)
	{
		if (to.Module > from.Module) // It is gone from before there.
			to.Module--;
		if (to.Module == from.Module)
			return;
	}
	SetEmitters(
		[&](std::vector<ParticleEmitter>& all)
		{
			const auto at = [](std::vector<ParticleModule>& list, size_t index)
			{ return list.begin() + static_cast<ptrdiff_t>(index); };
			std::vector<ParticleModule>& before = ListOf(all[from.Emitter], from.What);
			std::vector<ParticleModule>& after = ListOf(all[to.Emitter], to.What);
			if (!isCopy)
				before.erase(at(before, from.Module));
			after.insert(at(after, to.Module), module);
		},
		to);
}

void EffectsPanel::MoveEmitter(size_t from, size_t to, bool isCopy)
{
	if (!isCopy && to > from)
		to--;
	if (!isCopy && to == from)
		return;
	SetEmitters(
		[&](std::vector<ParticleEmitter>& all)
		{
			ParticleEmitter emitter = all[from];
			if (isCopy)
				emitter.Name = m_Effect->FreeEmitterName(emitter.Name);
			else
				all.erase(all.begin() + static_cast<ptrdiff_t>(from));
			all.insert(all.begin() + static_cast<ptrdiff_t>(to), std::move(emitter));
		},
		Choice{.What = Part::Emitter, .Emitter = to});
}

void EffectsPanel::MoveChosen(int by)
{
	const bool isModule = ChosenModule() != nullptr;
	const size_t at = isModule ? m_Chosen.Module : m_Chosen.Emitter,
				 count = isModule ? ListOf(ChosenEmitter(), m_Chosen.What).size() : m_Effect->Emitters.size();
	if (by < 0 ? at == 0 : at + 1 >= count)
		return;
	const size_t to = by < 0 ? at - 1 : at + 2; // Before which one it goes.
	if (isModule)
		MoveModule(m_Chosen, {m_Chosen.What, m_Chosen.Emitter, to}, false);
	else
		MoveEmitter(at, to, false);
}

void EffectsPanel::Duplicate()
{
	if (ChosenModule())
		MoveModule(m_Chosen, {m_Chosen.What, m_Chosen.Emitter, m_Chosen.Module + 1}, true);
	else if (m_Chosen.What == Part::Emitter)
		MoveEmitter(m_Chosen.Emitter, m_Chosen.Emitter + 1, true);
}

void EffectsPanel::Remove()
{
	if (ChosenModule())
	{
		const size_t left = ListOf(ChosenEmitter(), m_Chosen.What).size() - 1;
		SetEmitters(
			[&](std::vector<ParticleEmitter>& all)
			{
				std::vector<ParticleModule>& list = ListOf(all[m_Chosen.Emitter], m_Chosen.What);
				list.erase(list.begin() + static_cast<ptrdiff_t>(m_Chosen.Module));
			},
			left == 0 ? Choice{.What = Part::Emitter, .Emitter = m_Chosen.Emitter}
					  : Choice{m_Chosen.What, m_Chosen.Emitter, std::min(m_Chosen.Module, left - 1)});
	}
	else if (m_Chosen.What == Part::Emitter)
	{
		const size_t left = m_Effect->Emitters.size() - 1;
		SetEmitters([&](std::vector<ParticleEmitter>& all)
			{ all.erase(all.begin() + static_cast<ptrdiff_t>(m_Chosen.Emitter)); },
			left == 0 ? Choice() : Choice{.What = Part::Emitter, .Emitter = std::min(m_Chosen.Emitter, left - 1)});
	}
}

void EffectsPanel::Copy()
{
	const ParticleModule* module = ChosenModule();
	if (!module && m_Chosen.What != Part::Emitter)
		return;
	const Json copied = module ? Json::MakeObject({{s_CopiedModule, ToJson(*module)}})
							   : Json::MakeObject({{s_CopiedEmitter, ToJson(ChosenEmitter())}});
	ImGui::SetClipboardText(WriteJson(copied, JsonStyle::Pretty).c_str());
	m_Workspace.Say(std::format("{} is copied", module ? TitleOf(*module) : ChosenEmitter().Name));
}

bool EffectsPanel::CanPaste() const
{
	const char* text = ImGui::GetClipboardText();
	const Result<Json> copied = ReadJson(text ? text : "");
	return copied && copied->IsObject() && (copied->Find(s_CopiedModule) || copied->Find(s_CopiedEmitter));
}

void EffectsPanel::Paste()
{
	if (!CanPaste())
	{
		m_Workspace.Say("There is no emitter and no module in the clipboard", LogLevel::Warning);
		return;
	}
	const Json copied = *ReadJson(ImGui::GetClipboardText());
	if (const Json* one = copied.Find(s_CopiedModule))
	{
		const Result<ParticleModule> module = FromJson<ParticleModule>(*one, s_CopiedModule);
		if (!module || !m_Effect || m_Chosen.What == Part::Effect)
		{
			m_Workspace.Say(module ? "Choose the emitter first that the module is for" : module.GetError().Describe(),
				LogLevel::Warning);
			return;
		}
		// Behind the one that is chosen, or at the end of the list that it can stand in.
		const ParticleModuleInfo& info = InfoOf(module->Kind);
		const bool isBeside = ChosenModule() && Fits(info, m_Chosen.What);
		const Part list = isBeside ? m_Chosen.What : info.IsForUpdate ? Part::Update : Part::Start;
		AddModule({list, m_Chosen.Emitter, isBeside ? m_Chosen.Module + 1 : ParticleEmitter::s_MostModules}, *module);
		return;
	}
	Result<ParticleEmitter> emitter = FromJson<ParticleEmitter>(*copied.Find(s_CopiedEmitter), s_CopiedEmitter);
	if (!emitter)
	{
		m_Workspace.Say(emitter.GetError().Describe(), LogLevel::Warning);
		return;
	}
	if (IsBlank())
		return BeginEffect(emitter->Name, *emitter);
	emitter->Name = m_Effect->FreeEmitterName(emitter->Name);
	const size_t to = m_Chosen.What == Part::Effect ? m_Effect->Emitters.size() : m_Chosen.Emitter + 1;
	SetEmitters([&](std::vector<ParticleEmitter>& all)
		{ all.insert(all.begin() + static_cast<ptrdiff_t>(to), *emitter); },
		Choice{.What = Part::Emitter, .Emitter = to});
}

void EffectsPanel::Switch(const Choice& which)
{
	const ParticleEmitter& emitter = m_Effect->Emitters[which.Emitter];
	const std::string path = std::format("Emitters[{}]", which.Emitter);
	if (which.What == Part::Emitter)
		Set(Json::MakeObject({{path + ".IsOn", !emitter.IsOn}}));
	else if (IsModule(which.What))
		Set(Json::MakeObject({{std::format("{}.{}[{}].IsOn", path, TextOfList(which.What).Field, which.Module),
			!ListOf(emitter, which.What)[which.Module].IsOn}}));
}

void EffectsPanel::Rename(size_t emitter)
{
	m_Renamed = emitter;
	m_NewName = m_Effect->Emitters[emitter].Name;
	m_StartsName = true;
	m_HasToShow = true;
}

} // namespace Engine::Editor::Ui
