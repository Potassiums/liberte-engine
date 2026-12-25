#include "Editor/Window/Modelling/Modeller.h"

#include "Editor/Commands/MeshArguments.h"
#include "Editor/Window/Widgets.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

bool NeedsLines(ToolId tool)
{
	return tool == ToolId::RevolveSpline || tool == ToolId::MeshSplines;
}

bool HasMesh(const World& world, Entity entity)
{
	const EditableMesh* mesh = world.TryGet<EditableMesh>(entity);
	return mesh && !mesh->Content->IsEmpty();
}

bool HasLines(const World& world, Entity entity)
{
	const Splines* splines = world.TryGet<Splines>(entity);
	return splines && !splines->Lines.empty();
}

} // namespace

Modeller::Modeller(Workspace& workspace)
	: m_Workspace(workspace),
	  m_SeenState(workspace.Edited.GetHistory().State()),
	  m_FirstState(workspace.Edited.GetHistory().StateAt(0))
{
}

std::string Modeller::WhyNot(ToolId tool) const
{
	if (m_Workspace.IsPlaying())
		return "Not while the game is played";
	if (!NeedsLines(tool) && tool != ToolId::ExtractSpline)
		return {};
	const World& world = m_Workspace.Edited.Scene();
	for (const EntityId id : m_Workspace.Selected())
		if (NeedsLines(tool) ? HasLines(world, world.Find(id)) : HasMesh(world, world.Find(id)))
			return {};
	return NeedsLines(tool) ? "Select a line first, one that was made with Draw Spline or Extract Spline"
							: "Select a mesh first, one that was made here";
}

// --- how a tool begins and ends ---

ModelWork Modeller::Work()
{
	ModelWork work{m_Workspace, m_Made, m_Memory, m_Look.Seen, m_Look.Low, m_Look.High};
	if (m_Tool)
		work.Hidden = m_Tool->Preview().Hidden;
	work.IsOver = m_Look.IsOver;
	const ModelWork::Sight sight = work.SightAt(ImGui::IsMousePosValid() ? ImGui::GetIO().MousePos : m_Look.Low);
	work.From = sight.From;
	work.Way = sight.Way;
	return work;
}

Modeller::Basis Modeller::BasisOf(ToolId tool, EntityId id) const
{
	const World& world = m_Workspace.Edited.Scene();
	const Entity entity = world.Find(id);
	if (entity == Entity::None)
		return {};
	Basis basis{.Id = id, .Place = WorldMatrix(world, entity)};
	if (const EditableMesh* mesh = world.TryGet<EditableMesh>(entity))
		basis.Mesh = mesh->Content;
	if (const Splines* splines = world.TryGet<Splines>(entity))
		basis.Lines = splines->Lines;
	if (const MeshRenderer* look = world.TryGet<MeshRenderer>(entity); look && tool == ToolId::CubeGrid)
		basis.Materials = look->Materials;
	return basis;
}

bool Modeller::AreAsBefore(ToolId tool, const std::vector<Basis>& bases) const
{
	return std::ranges::all_of(bases, [&](const Basis& basis) { return BasisOf(tool, basis.Id) == basis; });
}

void Modeller::Unselect()
{
	m_Selected = m_Workspace.Selected();
	if (!m_Selected.empty())
		m_Workspace.Select({});
}

void Modeller::Begin(ToolId tool)
{
	if (IsReady())
		Accept();
	if (m_Tool)
		Cancel();
	if (tool == ToolId::None || !WhyNot(tool).empty())
		return;
	const World& world = m_Workspace.Edited.Scene();
	const std::vector<EntityId> selected = m_Workspace.Selected();
	m_Which = tool;
	m_Order = {};
	m_Below = 0;
	m_Level = m_Workspace.Edited.GetHistory().Position();
	if (NeedsLines(tool) || tool == ToolId::ExtractSpline)
	{
		m_WorksOnThing = true;
		for (const EntityId id : selected)
			if (NeedsLines(tool) ? HasLines(world, world.Find(id)) : HasMesh(world, world.Find(id)))
				m_Bases.push_back(BasisOf(tool, id));
	}
	else if (tool == ToolId::CubeGrid)
	{
		if (const EntityId thing = FindCubeGridThing(m_Workspace))
		{
			m_WorksOnThing = true;
			m_Bases.push_back(BasisOf(tool, thing));
		}
		else if (selected.size() == 1 && HasMesh(world, world.Find(selected[0])))
			m_Workspace.Say(std::format("{} is not a closed body. A new one is begun, which can stand on it",
				world.NameOf(world.Find(selected[0]))));
	}
	m_SeenState = m_Workspace.Edited.GetHistory().State();
	ModelWork work = Work();
	m_Tool = tool <= ToolId::Stairs     ? MakeFormTool(static_cast<Modelling::Form>(tool), work)
			 : tool == ToolId::CubeGrid ? MakeCubeGridTool(work)
										: MakeDrawTool(tool, work);
	if (!m_WorksOnThing)
		Unselect();
}

bool Modeller::Commit(const ToolOutcome& outcome)
{
	Session& session = m_Workspace.Edited;
	if (outcome.Things.empty() && outcome.Gone.empty()) // All of it was taken back by hand.
		return true;
	session.BeginGroup(outcome.Label);
	std::vector<EntityId> made;
	for (const ToolOutcome::Thing& thing : outcome.Things)
	{
		std::optional<Json> answer;
		const std::string name = thing.Entity ? std::string() : FreeName(session.Scene(), thing.Name);
		Workspace::NewPlace place{{}, {.Position = thing.Place.Position, .Rotation = thing.Place.Rotation}};
		if (!thing.Entity)
			place = m_Workspace.PlaceOfNew(place.At);
		if (!thing.Mesh->IsEmpty())
			answer = m_Workspace.Run("Mesh.Write", ToJson(MeshCommands::WriteArguments{.Entity = thing.Entity,
													   .Name = name,
													   .Parent = place.Parent,
													   .Position = place.At.Position,
													   .Rotation = place.At.Rotation,
													   .Mesh = thing.Mesh,
													   .Materials = thing.Materials}));
		else
			answer = m_Workspace.Run("Spline.Draw", ToJson(MeshCommands::DrawArguments{.Name = name,
														.Parent = place.Parent,
														.Position = place.At.Position,
														.Rotation = place.At.Rotation,
														.Lines = thing.Lines}));
		const std::optional<EntityId> id =
			answer ? EntityId::Parse(answer->Find("Entity")->AsString()) : std::optional<EntityId>();
		if (!id)
		{
			static_cast<void>(session.CancelGroup());
			return false;
		}
		made.push_back(*id);
	}
	if (!outcome.Gone.empty())
	{
		Json gone = Json::MakeArray();
		for (const EntityId id : outcome.Gone)
			gone.Append(id.ToText());
		if (!m_Workspace.Run("Entity.Delete", Json::MakeObject({{"Entities", std::move(gone)}})))
		{
			static_cast<void>(session.CancelGroup());
			return false;
		}
	}
	static_cast<void>(session.EndGroup());
	m_Workspace.Select(std::move(made));
	return true;
}

void Modeller::Accept()
{
	if (!IsReady())
		return;
	ModelWork work = Work();
	if (Commit(m_Tool->Finish(work)))
		Leave();
}

void Modeller::Cancel(bool canComeBack)
{
	if (!canComeBack)
		m_Gone = {};
	if (!m_Tool)
		return;
	if (m_Workspace.Selected().empty())
		m_Workspace.Select(m_Selected); // Those of them that are gone do not count.
	if (canComeBack && m_Tool->IsWorthKeeping())
	{
		m_Workspace.Say(std::format("{} was cancelled. Ctrl+Z brings it back", Text().Name));
		m_Gone = TakeAway();
	}
	Leave();
}

Modeller::Gone Modeller::TakeAway()
{
	return {std::move(m_Tool), m_Which, m_WorksOnThing, std::move(m_Bases), std::move(m_Order), m_Below,
		m_Workspace.Edited.GetHistory().State()};
}

void Modeller::BringBack(Gone gone)
{
	m_Tool = std::move(gone.Tool);
	m_Which = gone.Which;
	m_WorksOnThing = gone.WorksOnThing;
	m_Bases = std::move(gone.Bases);
	m_Order = std::move(gone.Steps);
	m_Below = gone.Below;
	m_SeenState = m_Workspace.Edited.GetHistory().State();
	m_Workspace.Say(std::format("{} is back as it was", Text().Name));
}

void Modeller::Leave()
{
	m_Tool.reset();
	m_Which = ToolId::None;
	m_Bases.clear();
	m_Order = {};
	m_Selected.clear();
	m_HasButton = m_WorksOnThing = false;
}

void Modeller::Watch()
{
	if (m_Workspace.IsPlaying())
		return;
	const uint64_t state = m_Workspace.Edited.GetHistory().State();
	if (m_Tool && std::exchange(m_SeenState, state) != state && !AreAsBefore(m_Which, m_Bases))
	{
		ModelWork work = Work();
		if (m_Tool->Follow(work))
			for (Basis& basis : m_Bases)
				basis = BasisOf(m_Which, basis.Id);
		else
			PutAside();
	}
	if (m_Aside.empty() || m_Workspace.Settings().Mode != EditMode::Modelling || IsReady())
		return;
	const auto found = std::find_if(m_Aside.rbegin(), m_Aside.rend(),
		[&](const Gone& gone) { return (!m_Tool || m_Which == gone.Which) && AreAsBefore(gone.Which, gone.Bases); });
	if (found == m_Aside.rend())
		return;
	Gone gone = std::move(*found);
	m_Aside.erase(std::next(found).base());
	Leave();
	BringBack(std::move(gone));
}

void Modeller::PutAside()
{
	const World& world = m_Workspace.Edited.Scene();
	const bool isGone =
		std::ranges::any_of(m_Bases, [&](const Basis& basis) { return world.Find(basis.Id) == Entity::None; });
	const ToolId which = m_Which;
	const char* what = isGone ? "is gone" : "was changed";
	if (m_Tool->CanUndo() || m_Tool->CanRedo())
	{
		m_Workspace.Say(
			std::format("What {} worked on {}. What was done comes back when that is as it was", Text().Name, what),
			LogLevel::Warning);
		constexpr size_t Most = 8;
		if (m_Aside.size() == Most)
			m_Aside.erase(m_Aside.begin());
		m_Aside.push_back(TakeAway());
	}
	else if (which != ToolId::CubeGrid) // That one goes on with it as it is, or with something new.
		m_Workspace.Say(std::format("{} has ended: what it worked on {}", Text().Name, what), LogLevel::Warning);
	Leave();
	if (which == ToolId::CubeGrid)
		Begin(which);
}

void Modeller::Update()
{
	const History& history = m_Workspace.Edited.GetHistory();
	// The first state is also another one when the oldest steps were forgotten, but then there are some.
	if (std::exchange(m_FirstState, history.StateAt(0)) != history.StateAt(0) && history.Steps().empty())
	{
		m_Selected.clear();
		m_Aside.clear();
		Cancel(false);
	}
	if (m_Gone.Tool) // It comes back once all that was done since is undone, if there is still a way to that.
	{
		bool isAhead = false;
		for (size_t i = 0; i <= history.Position() && !isAhead; i++)
			isAhead = history.StateAt(i) == m_Gone.State;
		if (!isAhead)
			m_Gone = {};
	}
	if (m_Tool && m_Workspace.Settings().Mode != EditMode::Modelling && m_Workspace.IsEditing())
		Begin(ToolId::None);
	Watch();
	NoteSteps();
}

// --- undoing, in one order with the scene ---

void Modeller::NoteSteps()
{
	const History& history = m_Workspace.Edited.GetHistory();
	const size_t at = history.Position(), was = std::exchange(m_Level, at);
	m_Below =
		at < was ? m_Below + was - at : std::min(m_Below - std::min(m_Below, at - was), history.Steps().size() - at);
	if (!m_Tool)
		return;
	const size_t steps = m_Tool->Steps();
	if (steps > m_Order.Done)
	{
		m_Order.At.resize(m_Order.Done);
		m_Order.At.resize(steps, at);
		m_Below = 0;
	}
	m_Order.Done = steps;
}

bool Modeller::IsScenesTurn() const
{
	return m_Order.Done > 0 && m_Level > m_Order.At[m_Order.Done - 1];
}

bool Modeller::CanComeBack() const
{
	return m_Gone.Tool && !IsReady() && m_Workspace.IsEditing() &&
		   m_Gone.State == m_Workspace.Edited.GetHistory().State();
}

bool Modeller::CanUndo() const
{
	return (m_Tool && m_Tool->CanUndo() && !IsScenesTurn()) || CanComeBack();
}

bool Modeller::Undo()
{
	Watch();
	NoteSteps();
	if (m_Tool && !IsScenesTurn())
	{
		ModelWork work = Work();
		if (m_Tool->Undo(work))
		{
			m_Order.Done = m_Tool->Steps();
			return true;
		}
	}
	if (!CanComeBack())
		return false;
	Gone gone = std::move(m_Gone);
	Cancel(false); // One that has nothing yet.
	BringBack(std::move(gone));
	m_Workspace.Settings().Mode = EditMode::Modelling; // It can have ended because that was left.
	if (!m_WorksOnThing)
		Unselect();
	return true;
}

bool Modeller::Redo()
{
	Watch();
	if (!m_Tool)
		return false;
	NoteSteps();
	// What was undone last comes back first.
	const bool hasUndone = m_Order.Done < m_Order.At.size();
	if (m_Below > 0 && (!hasUndone || m_Level < m_Order.At[m_Order.Done]))
		return false;
	ModelWork work = Work();
	if (!m_Tool->Redo(work))
		return false;
	if (hasUndone && m_Tool->Steps() > m_Order.Done)
		m_Order.At[m_Order.Done++] = m_Level;
	return true;
}

// --- for the viewport ---

ToolHandle* Modeller::Handle()
{
	return m_Tool && m_Workspace.IsEditing() ? m_Tool->Handle() : nullptr;
}

const ToolPreview* Modeller::Preview() const
{
	return m_Tool && m_Workspace.IsEditing() ? &m_Tool->Preview() : nullptr;
}

void Modeller::Use(const Look& look)
{
	m_Look = look;
	Watch();
	if (!m_Tool || m_Workspace.IsPlaying())
		return;
	ModelWork work = Work();
	work.Scene = look.Scene;
	work.IsFree = look.IsFree;
	work.IsPressed = look.IsFree && look.IsOver && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
	work.IsDoubleClicked = work.IsPressed && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
	m_HasButton = m_HasButton || work.IsPressed;
	const bool isDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
	work.IsHeld = m_HasButton && isDown;
	work.IsReleased = m_HasButton && !isDown;
	m_HasButton = m_HasButton && isDown;
	m_Tool->Use(work);
	if (m_Tool->WantsNext())
	{
		if (!Commit(m_Tool->Finish(work)))
			return Cancel();
		work.Scene = nullptr; // That was the scene before.
		m_Tool->BeginNext(work);
		m_WorksOnThing = false;
		m_Bases.clear();
		m_Selected.clear();
		m_Order = {};
	}
	NoteSteps();
}

void Modeller::DrawOver(const Look& look, ImVec2 corner)
{
	m_Look = look;
	if (!m_Tool || m_Workspace.IsPlaying())
		return;
	if (m_Workspace.Settings().Overlays.Handles)
	{
		ModelWork work = Work();
		ImDrawList* list = ImGui::GetWindowDrawList();
		list->PushClipRect(look.Low, look.High, true);
		m_Tool->DrawOver(work, list);
		list->PopClipRect();
	}
	DrawButtons(look, corner);
}

// Its name, Accept and Cancel in one body, at the lower middle; beside or above what stands in the corner.
void Modeller::DrawButtons(const Look& look, ImVec2 corner)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ToolText& text = Text();
	const bool isReady = IsReady();
	const float height = Pixels(36), glyph = Pixels(18), pad = Pixels(6), gap = Pixels(6),
				each = std::max(PillWidth(Icon::Check, "Accept"), PillWidth(Icon::Close, "Cancel"));
	PushFace(Face::Strong);
	float name = Pixels(6) + glyph + Pixels(7) + TextWidth(text.Name) + Pixels(14);
	PopFace();
	const bool hasName = name + 2 * each + gap + 2 * pad <= look.High.x - look.Low.x - Pixels(16);
	if (!hasName)
		name = Pixels(6) + glyph + Pixels(10);
	const float width = name + 2 * each + gap + 2 * pad;
	ImVec2 at(std::floor((look.Low.x + look.High.x - width) / 2), look.High.y - Pixels(8) - height);
	if (at.x + width > corner.x - Pixels(8))
	{
		if (corner.x - Pixels(8) - width >= look.Low.x + Pixels(8))
			at.x = corner.x - Pixels(8) - width;
		else
			at.y = corner.y - Pixels(8) - height;
	}
	const ImVec2 end(at.x + width, at.y + height);
	list->AddRectFilled(at, end, s_Colors.Glass, height / 2);
	list->AddRect(at, end, s_Colors.GlassEdge, height / 2, 1.0f);
	DrawIcon(
		list, text.Look, {at.x + pad + Pixels(6), at.y + std::floor((height - glyph) / 2)}, glyph, s_Colors.Bright);
	if (hasName)
	{
		PushFace(Face::Strong);
		TextIn(list, {at.x + pad + Pixels(13) + glyph, at.y}, {at.x + pad + name, end.y}, text.Name, s_Colors.Bright);
		PopFace();
	}
	const float y = at.y + std::floor((height - Pixels(24)) / 2), x = at.x + pad + name;
	ImGui::SetCursorScreenPos({x, y});
	const bool isAccepted = Pill("Accept", Icon::Check, "Accept", {.IsOn = isReady, .IsEnabled = isReady},
		isReady ? "Put it into the scene" : "There is nothing to accept yet", "Enter");
	ImGui::SetCursorScreenPos({x + each + gap, y});
	const bool isCancelled = Pill("Cancel", Icon::Close, "Cancel", {}, "Throw it away", "Esc");
	// A press beside the two is not for the tool.
	ImGui::SetCursorScreenPos(at);
	ImGui::InvisibleButton("tool's buttons", {width, height});
	if (isAccepted)
		Accept();
	if (isCancelled)
		Cancel();
}

// --- for the rest of the window ---

bool Modeller::UseKeys()
{
	Watch();
	if (!m_Tool || m_Workspace.IsPlaying())
		return false;
	if (m_Workspace.InUse != PanelId::Viewport && m_Workspace.InUse != PanelId::Modelling)
		return false;
	ModelWork work = Work();
	const bool isEscape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
	// In the middle of a drag only that can be broken off. The handles do it by themselves.
	if (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseReleased(ImGuiMouseButton_Left))
	{
		if (m_HasButton && isEscape)
			m_Tool->Escape(work);
		return true;
	}
	bool isUsed = true;
	if (isEscape)
	{
		if (!m_Tool->Escape(work))
			Cancel();
	}
	else if (!m_Tool->UseKeys(work))
	{
		if (IsReady() &&
			(ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)))
			Accept();
		else
			isUsed = false;
	}
	NoteSteps();
	return isUsed;
}

void Modeller::DrawSettings(SettingRows& rows)
{
	if (m_Tool && m_Workspace.IsEditing())
	{
		ModelWork work = Work();
		m_Tool->DrawSettings(work, rows);
		NoteSteps();
	}
	else
		rows.Note(
			"Choose a tool. Without one, a click in the viewport selects what is there, to be moved or worked on.");

	const uint8_t parts = m_Tool ? m_Tool->Parts() : uint8_t(AllParts);
	if (!parts || !rows.Section("New Shape"))
		return;
	static constexpr RowChoice s_Places[] = {
		{"Surface", "It stands on what is under the pointer"}, {"Height", "It stands on a level plane"}};
	static constexpr RowChoice s_Pivots[] = {{"Base", "The gizmo stands at its foot"},
		{"Middle", "The gizmo stands in its middle"}, {"Top", "The gizmo stands on top of it"}};
	static constexpr RowChoice s_Faces[] = {{"One", "All of it is one face"},
		{"Sides", "Each side is a face of its own"}, {"Quads", "Each square of its sides is a face of its own"}};
	if (parts & Painted)
	{
		rows.Asset("Material", m_Made.Material, "Material", "Grid",
			{.Note = "Without one it has a grid that shows sizes: a square is a metre"});
		rows.Number("Picture Size", m_Made.UvMetres,
			{.Low = 0.01, .High = 1000, .Unit = "m", .Note = "How many metres one picture covers", .Standard = 1});
	}
	if (parts & Placed)
	{
		int place = m_Made.IsOnSurface ? 0 : 1;
		if (rows.Choice("Place On", place, s_Places, {.Note = "Where it is put down", .Standard = 0}))
			m_Made.IsOnSurface = place == 0;
		if (!m_Made.IsOnSurface)
			rows.Number("At Height", m_Made.Height,
				{.Low = -10000, .High = 10000, .Unit = "m", .Note = "The height of that plane", .Standard = 0});
	}
	if (parts & Aligned)
		rows.Switch("Align to Surface", m_Made.IsAligned,
			{.Note = "It stands square to the surface instead of upright",
				.Standard = 0,
				.IsEnabled = m_Made.IsOnSurface});
	if (parts & Pivoted)
		rows.Choice("Pivot", m_Made.Pivot, s_Pivots, {.Note = "The point it is moved and turned by", .Standard = 0});
	if (parts & Faced)
		rows.Choice("Faces", m_Made.Faces, s_Faces,
			{.Note = "What counts as one face when it is worked on later, with CubeGrid or Extract Spline",
				.Standard = static_cast<double>(NewShape().Faces)});
}

} // namespace Engine::Editor::Ui
