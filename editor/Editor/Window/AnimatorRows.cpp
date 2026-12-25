#include "Editor/Window/AnimatorRows.h"

#include "Editor/Window/ItemBook.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Core/Text.h"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <deque>
#include <format>
#include <new>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float RowPoints = 28; // As the rows of PropertyRows.

std::string NoteOf(const GraphParameter& parameter)
{
	switch (parameter.Kind)
	{
	case ParameterKind::Number:
		return std::format("A number. In a script: self.Entity.Animator:Set(\"{}\", 1)", parameter.Name);
	case ParameterKind::Switch:
		return std::format("On or off. In a script: self.Entity.Animator:Set(\"{}\", true)", parameter.Name);
	case ParameterKind::Trigger:
		return std::format("On for one moment. In a script: self.Entity.Animator:Fire(\"{}\")\nTicked here it goes off "
						   "when the game begins",
			parameter.Name);
	case ParameterKind::Vec3:
		return std::format("Three numbers, as a place in the world. In a script: self.Entity.Animator:Set(\"{}\", "
						   "Vec3(0, 1.6, 2)), or the WorldPosition of an entity",
			parameter.Name);
	}
	return {};
}

// In an Animator.
std::string PathOf(const std::string& parameter)
{
	return std::format("Parameters[{}]", parameter);
}

vec3 StartOf(const GraphParameter& parameter)
{
	return parameter.Kind == ParameterKind::Vec3 ? parameter.StartVec3 : vec3(parameter.Start, 0, 0);
}

// Gives each of them this value, or takes it away again where it is what the graph says anyway.
void SetParameters(
	Workspace& workspace, const std::vector<EntityId>& ids, const AnimationGraph& graph, const Json& values)
{
	const World& world = workspace.Edited.Shown();
	for (const EntityId id : ids)
	{
		const Animator* animator = world.TryGet<Animator>(world.Find(id));
		if (!animator)
			continue;
		Animator changed;
		changed.Parameters = animator->Parameters;
		for (const Json::Member& each : values.AsObject())
		{
			// Of three numbers mostly one is changed, as "LookAtTarget.y". The others stay as each of them has them.
			const size_t dot = each.Name.find('.');
			const GraphParameter* parameter = graph.FindParameter(each.Name.substr(0, dot));
			if (!parameter)
				continue;
			vec3 value = StartOf(*parameter);
			for (const AnimatorParameter& own : changed.Parameters)
				if (IsSameName(own.Name, parameter->Name))
					value = own.AsVec3();
			if (dot != std::string::npos)
				value[each.Name.back() - 'x'] = static_cast<float>(each.Value.AsReal());
			else if (parameter->Kind == ParameterKind::Vec3)
				value = FromJson<vec3>(each.Value, each.Name).Take();
			else
				value.x = each.Value.IsBool() ? float(each.Value.AsBool()) : static_cast<float>(each.Value.AsReal());
			if (value == StartOf(*parameter))
				std::erase_if(changed.Parameters,
					[&](const AnimatorParameter& own) { return IsSameName(own.Name, parameter->Name); });
			else
				changed.Set(parameter->Name, value);
		}
		workspace.Run("Component.Set",
			Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", TypeOf<Animator>().Name},
				{"Values", Json::MakeObject({{"Parameters", ToJson(changed.Parameters)}})}}),
			{.MergeKey = workspace.DragKey()});
	}
}

} // namespace

// The parameters of a graph as a struct, made while the program runs, so that they are drawn like any other values.
class AnimatorRows::Form
{
public:
	explicit Form(const AnimationGraph& graph)
		: m_Graph(graph)
	{
		m_Type.Kind = TypeKind::Struct;
		m_Type.Name = "Parameters";
		m_Type.Alignment = alignof(Slot);
		m_Type.Size = std::max<size_t>(1, graph.Parameters.size()) * sizeof(Slot);
		for (const GraphParameter& parameter : graph.Parameters)
		{
			const bool isNumber = parameter.Kind == ParameterKind::Number;
			Field field{.Name = parameter.Name,
				.ValueType = isNumber                                ? &TypeOf<float>()
							 : parameter.Kind == ParameterKind::Vec3 ? &TypeOf<vec3>()
																	 : &TypeOf<bool>(),
				.Offset = m_Type.Fields.size() * sizeof(Slot),
				.Note = NoteOf(parameter),
				.Unit = parameter.Unit};
			if (isNumber && parameter.HasLimits())
			{
				field.Min = double(parameter.Min);
				field.Max = double(parameter.Max);
			}
			m_Type.Fields.push_back(std::move(field));
		}
	}
	Form(const Form&) = delete;
	Form& operator=(const Form&) = delete;

	const Type& Description() const { return m_Type; }
	// What the game would begin with. Good as long as the form.
	const void* Fill(const Animator& animator)
	{
		std::vector<Slot>& slots = m_Filled.emplace_back(std::max<size_t>(1, m_Graph.Parameters.size()));
		for (size_t i = 0; i < m_Graph.Parameters.size(); i++)
		{
			const GraphParameter& parameter = m_Graph.Parameters[i];
			vec3 value = StartOf(parameter);
			for (const AnimatorParameter& own : animator.Parameters)
				if (IsSameName(own.Name, parameter.Name))
					value = own.AsVec3();
			if (parameter.Kind == ParameterKind::Vec3)
				new (slots[i].Bytes.data()) vec3(value);
			else if (parameter.Kind == ParameterKind::Number)
				new (slots[i].Bytes.data()) float(value.x);
			else
				new (slots[i].Bytes.data()) bool(value.x > 0.5f);
		}
		return slots.data();
	}

private:
	struct alignas(vec3) Slot // For any of them.
	{
		std::array<std::byte, sizeof(vec3)> Bytes{};
	};

	const AnimationGraph& m_Graph;
	Type m_Type;
	std::deque<std::vector<Slot>> m_Filled;
};

const AnimationGraph* AnimatorRows::GraphOf(Workspace& workspace, const std::vector<Entity>& entities)
{
	const World& world = workspace.Edited.Shown();
	const AssetId id = world.TryGet<Animator>(entities.back())->Graph;
	if (!id ||
		std::ranges::any_of(entities, [&](Entity entity) { return world.TryGet<Animator>(entity)->Graph != id; }))
		return nullptr;
	const Result<std::shared_ptr<const AnimationGraph>> graph = workspace.Edited.Assets().Load<AnimationGraph>(id);
	m_Graph = graph ? *graph : nullptr;
	return m_Graph.get();
}

size_t AnimatorRows::CountChanged(
	Workspace& workspace, const std::vector<Entity>& entities, const PropertySource& animator)
{
	if (animator.Copy) // Also those that its graph does not have.
		return static_cast<size_t>(std::ranges::count_if(
			animator.Copy->Own, [](const std::string& path) { return path.starts_with("Parameters"); }));
	const AnimationGraph* graph = GraphOf(workspace, entities);
	if (!graph)
		return 0;
	Form form(*graph);
	PropertySource source{.What = &form.Description(), .Standard = form.Fill({})};
	for (const Entity entity : entities)
		source.Values.push_back(form.Fill(*workspace.Edited.Shown().TryGet<Animator>(entity)));
	return PropertyRows::CountChanged(source);
}

size_t AnimatorRows::Draw(Workspace& workspace, const std::vector<Entity>& entities, const PropertySource& animator,
	PropertyRows& rows, const PropertyRows::Filter& filter, bool isShown)
{
	const World& world = workspace.Edited.Shown();
	const AnimationGraph* graph = GraphOf(workspace, entities);
	const bool isFiltered = !filter.Words.empty() || filter.HasOnlyChanged;
	if (!graph)
	{
		// Without a graph there is nothing to be told.
		const bool hasGraph =
			std::ranges::any_of(entities, [&](Entity entity) { return bool(world.TryGet<Animator>(entity)->Graph); });
		if (isShown && hasGraph && !isFiltered)
			DrawHead(entities.size() > 1 ? "of several graphs" : "the graph cannot be read");
		return 0;
	}
	Form form(*graph);
	PropertySource source{.Name = "Animator Parameters",
		.What = &form.Description(),
		.Standard = form.Fill(animator.Copy ? *static_cast<const Animator*>(animator.Standard) : Animator()),
		.KeepsNames = true,
		.Depth = 1};
	PrefabFields copy;
	if (animator.Copy)
	{
		for (const GraphParameter& parameter : graph->Parameters)
			if (animator.Copy->Has(PathOf(parameter.Name)))
				copy.Own.push_back(parameter.Name);
		copy.Run = [run = animator.Copy->Run](const char* command, const std::string& name)
		{ run(command, PathOf(name)); };
		source.Copy = &copy;
	}
	std::vector<EntityId> ids;
	for (const Entity entity : entities)
	{
		ids.push_back(world.IdOf(entity));
		source.Values.push_back(form.Fill(*world.TryGet<Animator>(entity)));
	}
	source.Set = [&workspace, ids, held = m_Graph](const PropertyChange& change)
	{
		if (!change.Values.AsObject().empty())
			SetParameters(workspace, change.Thing ? std::vector{ids[*change.Thing]} : ids, *held, change.Values);
		if (change.IsDone)
			workspace.EndDrag();
	};
	// What was set for another graph, or under a name that the parameter no longer has.
	std::vector<std::string> unknown;
	for (const AnimatorParameter& own : world.TryGet<Animator>(entities.back())->Parameters)
		if (!graph->FindParameter(own.Name) && HasWords("Animator Parameters " + own.Name, filter.Words))
			unknown.push_back(own.Name);

	const size_t listed = rows.Draw(workspace, source, filter, false) + unknown.size();
	if (!isShown || (isFiltered && listed == 0))
		return listed;
	const size_t changed = PropertyRows::CountChanged(source);
	if (!DrawHead(graph->Parameters.empty() ? "its graph has none"
				  : changed == 0            ? (animator.Copy ? "as in the prefab" : "as the graph says")
											: std::format("{} changed", changed)) &&
		!isFiltered)
		return listed;
	rows.Draw(workspace, source, filter);
	for (const std::string& name : unknown)
		DrawUnknown(workspace, ids, name, rows);
	return listed;
}

bool AnimatorRows::DrawHead(const std::string& remark)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x, height = Pixels(RowPoints);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y);
	ImGui::SetCursorScreenPos(at);
	if (ImGui::InvisibleButton("graph parameters", {right - left, height}))
		m_IsFolded = !m_IsFolded;
	NameItem(ImGui::GetItemID(), "graph parameters");
	const bool isHovered = ImGui::IsItemHovered();
	Hint("What its Animation Graph is told, by which it says what the character does. A value set here is this "
		 "character's own; scripts change it while the game is played");
	if (isHovered)
		list->AddRectFilled(at, {right, at.y + height}, s_Colors.Hover);
	list->AddRectFilled({left, at.y + height - 1}, {right, at.y + height}, s_Colors.Line);
	DrawIcon(list, m_IsFolded ? Icon::Right : Icon::Down,
		{left + Pixels(6), at.y + std::floor((height - Pixels(10)) / 2)}, Pixels(10), s_Colors.Dim);
	const float end = right - Pixels(10), from = end - TextWidth(remark);
	TextIn(list, {left + Pixels(20), at.y}, {from - Pixels(6), at.y + height}, "Parameters",
		isHovered ? s_Colors.Bright : s_Colors.Text);
	TextIn(list, {from, at.y}, {end + 1, at.y + height}, remark, s_Colors.Dim);
	ImGui::SetCursorScreenPos(at);
	ImGui::Dummy({1, height});
	return !m_IsFolded;
}

void AnimatorRows::DrawUnknown(
	Workspace& workspace, const std::vector<EntityId>& ids, const std::string& name, PropertyRows& rows)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x, height = Pixels(RowPoints),
				reset = Pixels(24), split = std::floor(left + (right - left) * workspace.Settings().NamesWidth);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y);
	ImGui::PushID(name.c_str());
	list->AddRectFilled({left, at.y + height - 1}, {right, at.y + height}, s_Colors.Line);
	TextIn(list, {left + Pixels(24), at.y}, {split - Pixels(6), at.y + height}, name, s_Colors.Faint);
	TextIn(list, {split + Pixels(2), at.y}, {right - reset - Pixels(4), at.y + height}, "Not in its graph",
		s_Colors.Warning);
	ImGui::SetCursorScreenPos({right - reset, at.y + std::floor((height - FieldHeight()) / 2)});
	const bool isPressed = Button(std::format("##take out {}", name).c_str(), Icon::Close,
		{.Width = Pixels(22), .IconSize = 12, .IconColor = s_Colors.Dim}, "Take it out: it does nothing");
	if (isPressed)
		rows.Later(
			[&workspace, ids, name]
			{
				const World& world = workspace.Edited.Shown();
				for (const EntityId id : ids)
				{
					std::vector<AnimatorParameter> left = world.TryGet<Animator>(world.Find(id))->Parameters;
					if (std::erase_if(left, [&](const AnimatorParameter& own) { return IsSameName(own.Name, name); }))
						workspace.Run("Component.Set",
							Json::MakeObject(
								{{"Entities", Json::MakeArray({id.ToText()})}, {"Component", TypeOf<Animator>().Name},
									{"Values", Json::MakeObject({{"Parameters", ToJson(left)}})}}),
							{.MergeKey = workspace.DragKey()});
				}
				workspace.EndDrag();
			});
	ImGui::PopID();
	ImGui::SetCursorScreenPos(at);
	ImGui::Dummy({1, height});
}

} // namespace Engine::Editor::Ui
