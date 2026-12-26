#include "Editor/Window/ParameterRows.h"

#include "Editor/Window/ItemBook.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Core/Text.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/World/Prefab.h"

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

// In the component.
std::string PathOf(const std::string& parameter)
{
	return std::format("Parameters[{}]", parameter);
}

} // namespace

// The parameters of an asset as a struct, made while the program runs, so that they are drawn like any other values.
class ParameterRows::Form
{
public:
	explicit Form(const std::vector<Parameter>& parameters)
		: m_Parameters(parameters)
	{
		m_Type.Kind = TypeKind::Struct;
		m_Type.Name = "Parameters";
		m_Type.Alignment = alignof(Slot);
		m_Type.Size = std::max<size_t>(1, parameters.size()) * sizeof(Slot);
		for (const Parameter& parameter : parameters)
			m_Type.Fields.push_back({.Name = parameter.Name,
				.ValueType = parameter.What,
				.Offset = m_Type.Fields.size() * sizeof(Slot),
				.Note = parameter.Note,
				.Unit = parameter.Unit,
				.Min = parameter.Min,
				.Max = parameter.Max,
				.IsColor = parameter.What == &TypeOf<vec4>()});
	}
	Form(const Form&) = delete;
	Form& operator=(const Form&) = delete;

	const Type& Description() const { return m_Type; }
	// What the game would begin with. Good as long as the form.
	const void* Fill(const std::vector<Own>& all)
	{
		std::vector<Slot>& slots = m_Filled.emplace_back(std::max<size_t>(1, m_Parameters.size()));
		for (size_t i = 0; i < m_Parameters.size(); i++)
		{
			const Parameter& parameter = m_Parameters[i];
			vec4 value = parameter.Start;
			for (const Own& own : all)
				if (IsSameName(own.Name, parameter.Name))
					value = own.Value;
			std::byte* const slot = slots[i].Bytes.data();
			if (parameter.What == &TypeOf<vec4>())
				new (slot) vec4(value);
			else if (parameter.What == &TypeOf<vec3>())
				new (slot) vec3(value);
			else if (parameter.What == &TypeOf<quat>())
				new (slot) quat(value.w, value.x, value.y, value.z);
			else if (parameter.What == &TypeOf<float>())
				new (slot) float(value.x);
			else
				new (slot) bool(value.x > 0.5f);
		}
		return slots.data();
	}

private:
	struct alignas(vec4) Slot // For any of them.
	{
		std::array<std::byte, sizeof(vec4)> Bytes{};
	};

	const std::vector<Parameter>& m_Parameters;
	Type m_Type;
	std::deque<std::vector<Slot>> m_Filled;
};

std::vector<ParameterRows::Own> ParameterRows::OwnOf(Workspace& workspace, EntityId id) const
{
	const World& world = workspace.Edited.Shown();
	const Entity entity = world.Find(id);
	const ComponentType* type = world.Registry().Find(Say().Component);
	const void* component = entity != Entity::None && type ? world.TryGet(entity, *type) : nullptr;
	return component ? OwnOf(component) : std::vector<Own>();
}

void ParameterRows::Write(Workspace& workspace, EntityId id, const std::vector<Own>& own) const
{
	workspace.Run("Component.Set",
		Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", Say().Component},
			{"Values", Json::MakeObject({{"Parameters", ListOf(own)}})}}),
		{.MergeKey = workspace.DragKey()});
}

// Gives each of them this value, or takes it away again where it is what the asset says anyway.
void ParameterRows::Set(Workspace& workspace, const std::vector<EntityId>& ids,
	const std::vector<Parameter>& parameters, const Json& values) const
{
	for (const EntityId id : ids)
	{
		std::vector<Own> all = OwnOf(workspace, id);
		for (const Json::Member& each : values.AsObject())
		{
			// Of three numbers mostly one is changed, as "LookAtTarget.y". The others stay as each of them has them.
			const auto parameter = std::ranges::find_if(parameters, [&](const Parameter& one)
				{ return each.Name == one.Name || (one.What == &TypeOf<vec3>() && LeadsInto(each.Name, one.Name)); });
			if (parameter == parameters.end())
				continue;
			const auto own =
				std::ranges::find_if(all, [&](const Own& one) { return IsSameName(one.Name, parameter->Name); });
			vec4 value = own == all.end() ? parameter->Start : own->Value;
			if (each.Name != parameter->Name)
				value[each.Name.back() - 'x'] = static_cast<float>(each.Value.AsReal());
			else if (parameter->What == &TypeOf<vec4>())
				value = FromJson<vec4>(each.Value, each.Name).Take();
			else if (parameter->What == &TypeOf<vec3>())
				value = vec4(FromJson<vec3>(each.Value, each.Name).Take(), parameter->Start.w);
			else if (parameter->What == &TypeOf<quat>())
			{
				const quat turn = FromJson<quat>(each.Value, each.Name).Take();
				value = {turn.x, turn.y, turn.z, turn.w};
				// Degrees that were typed do not give the last digit of what the asset says.
				const vec4& start = parameter->Start;
				if (glm::distance(glm::dot(value, start) < 0 ? -value : value, start) < 1e-6f)
					value = start;
			}
			else
				value.x = each.Value.IsBool() ? float(each.Value.AsBool()) : static_cast<float>(each.Value.AsReal());
			if (value == parameter->Start)
				std::erase_if(all, [&](const Own& one) { return IsSameName(one.Name, parameter->Name); });
			else if (own != all.end())
				own->Value = value;
			else
				all.push_back({parameter->Name, value});
		}
		Write(workspace, id, all);
	}
}

std::optional<std::vector<ParameterRows::Parameter>> ParameterRows::Find(
	Workspace& workspace, const PropertySource& component)
{
	const AssetId id = AssetOf(component.Values.back());
	if (!id || std::ranges::any_of(component.Values, [&](const void* value) { return AssetOf(value) != id; }))
		return {};
	return Read(workspace.Edited.Assets(), id);
}

size_t ParameterRows::CountChanged(Workspace& workspace, const PropertySource& component)
{
	if (component.Copy) // Also those that its asset does not have.
		return static_cast<size_t>(std::ranges::count_if(
			component.Copy->Own, [](const std::string& path) { return path.starts_with("Parameters"); }));
	const std::optional<std::vector<Parameter>> parameters = Find(workspace, component);
	if (!parameters)
		return 0;
	Form form(*parameters);
	PropertySource source{.What = &form.Description(), .Standard = form.Fill({})};
	for (const void* value : component.Values)
		source.Values.push_back(form.Fill(OwnOf(value)));
	return PropertyRows::CountChanged(source);
}

size_t ParameterRows::Draw(Workspace& workspace, const std::vector<EntityId>& ids, const PropertySource& component,
	PropertyRows& rows, const PropertyRows::Filter& filter, bool isShown)
{
	const std::optional<std::vector<Parameter>> parameters = Find(workspace, component);
	const bool isFiltered = !filter.Words.empty() || filter.HasOnlyChanged;
	const std::string name = std::format("{} Parameters", Say().Component);
	if (!parameters)
	{
		// Without an asset there is nothing to be told.
		const bool hasAsset =
			std::ranges::any_of(component.Values, [&](const void* value) { return bool(AssetOf(value)); });
		if (isShown && hasAsset && !isFiltered)
			DrawHead(ids.size() > 1 ? Say().Several : Say().Unreadable);
		return 0;
	}
	Form form(*parameters);
	PropertySource source{.Name = name,
		.What = &form.Description(),
		.Standard = form.Fill(component.Copy ? OwnOf(component.Standard) : std::vector<Own>()),
		.KeepsNames = true,
		.Depth = 1};
	PrefabFields copy;
	if (component.Copy)
	{
		for (const Parameter& parameter : *parameters)
			if (component.Copy->Has(PathOf(parameter.Name)))
				copy.Own.push_back(parameter.Name);
		copy.Run = [run = component.Copy->Run](const char* command, const std::string& parameter)
		{ run(command, PathOf(parameter)); };
		source.Copy = &copy;
	}
	for (const void* value : component.Values)
		source.Values.push_back(form.Fill(OwnOf(value)));
	source.Set = [this, &workspace, ids, held = *parameters](const PropertyChange& change)
	{
		if (!change.Values.AsObject().empty())
			Set(workspace, change.Thing ? std::vector{ids[*change.Thing]} : ids, held, change.Values);
		if (change.IsDone)
			workspace.EndDrag();
	};
	// What was set for another asset, or under a name that the parameter no longer has.
	std::vector<std::string> unknown;
	for (const Own& own : OwnOf(component.Values.back()))
		if (std::ranges::none_of(
				*parameters, [&](const Parameter& parameter) { return IsSameName(parameter.Name, own.Name); }) &&
			HasWords(name + " " + own.Name, filter.Words))
			unknown.push_back(own.Name);

	const size_t listed = rows.Draw(workspace, source, filter, false) + unknown.size();
	if (!isShown || (isFiltered && listed == 0))
		return listed;
	const size_t changed = PropertyRows::CountChanged(source);
	if (!DrawHead(parameters->empty() ? std::format("{} has none", Say().Its)
				  : changed == 0      ? (component.Copy ? "as in the prefab" : std::format("as {} says", Say().Its))
									  : std::format("{} changed", changed)) &&
		!isFiltered)
		return listed;
	rows.Draw(workspace, source, filter);
	for (const std::string& each : unknown)
		DrawUnknown(workspace, ids, each, rows);
	return listed;
}

bool ParameterRows::DrawHead(const std::string& remark)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x, height = Pixels(RowPoints);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y);
	ImGui::SetCursorScreenPos(at);
	if (ImGui::InvisibleButton(Say().Id, {right - left, height}))
		m_IsFolded = !m_IsFolded;
	NameItem(ImGui::GetItemID(), Say().Id);
	const bool isHovered = ImGui::IsItemHovered();
	Hint(Say().Note);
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

void ParameterRows::DrawUnknown(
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
	TextIn(list, {split + Pixels(2), at.y}, {right - reset - Pixels(4), at.y + height},
		std::format("Not in {}", Say().Its), s_Colors.Warning);
	ImGui::SetCursorScreenPos({right - reset, at.y + std::floor((height - FieldHeight()) / 2)});
	const bool isPressed = Button(std::format("##take out {}", name).c_str(), Icon::Close,
		{.Width = Pixels(22), .IconSize = 12, .IconColor = s_Colors.Dim}, "Take it out: it does nothing");
	if (isPressed)
		rows.Later(
			[this, &workspace, ids, name]
			{
				for (const EntityId id : ids)
				{
					std::vector<Own> left = OwnOf(workspace, id);
					if (std::erase_if(left, [&](const Own& own) { return IsSameName(own.Name, name); }))
						Write(workspace, id, left);
				}
				workspace.EndDrag();
			});
	ImGui::PopID();
	ImGui::SetCursorScreenPos(at);
	ImGui::Dummy({1, height});
}

// --- of an Animator ---

namespace
{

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
	case ParameterKind::Quat:
		return std::format("A rotation, in degrees around X, Y and Z. In a script: self.Entity.Animator:Set(\"{}\", "
						   "Rotation.Degrees(0, 90, 0)), or the WorldRotation of an entity",
			parameter.Name);
	case ParameterKind::Vec3:
		return std::format("Three numbers, as a place in the world. In a script: self.Entity.Animator:Set(\"{}\", "
						   "Vec3(0, 1.6, 2)), or the WorldPosition of an entity",
			parameter.Name);
	}
	return {};
}

} // namespace

const ParameterRows::Words& AnimatorRows::Say() const
{
	static constexpr Words words{.Component = "Animator",
		.Id = "graph parameters",
		.Note = "What its Animation Graph is told, by which it says what the character does. A value set here is this "
				"character's own; scripts change it while the game is played",
		.Its = "its graph",
		.Several = "of several graphs",
		.Unreadable = "the graph cannot be read"};
	return words;
}

AssetId AnimatorRows::AssetOf(const void* component) const
{
	return static_cast<const Animator*>(component)->Graph;
}

std::vector<ParameterRows::Own> AnimatorRows::OwnOf(const void* component) const
{
	std::vector<Own> all;
	for (const AnimatorParameter& own : static_cast<const Animator*>(component)->Parameters)
		all.push_back({own.Name, own.AsVec4()});
	return all;
}

Json AnimatorRows::ListOf(const std::vector<Own>& own) const
{
	Animator changed;
	for (const Own& each : own)
		changed.Set(each.Name, each.Value);
	return ToJson(changed.Parameters);
}

std::optional<std::vector<ParameterRows::Parameter>> AnimatorRows::Read(AssetDatabase& assets, AssetId asset)
{
	const Result<std::shared_ptr<const AnimationGraph>> graph = assets.Load<AnimationGraph>(asset);
	if (!graph)
		return {};
	m_Graph = *graph;
	std::vector<Parameter> all;
	for (const GraphParameter& parameter : (*graph)->Parameters)
	{
		const bool isNumber = parameter.Kind == ParameterKind::Number, isVec3 = parameter.Kind == ParameterKind::Vec3,
				   isQuat = parameter.Kind == ParameterKind::Quat;
		const quat& turn = parameter.StartQuat;
		Parameter& out = all.emplace_back(Parameter{.Name = parameter.Name,
			.What = isNumber ? &TypeOf<float>()
					: isVec3 ? &TypeOf<vec3>()
					: isQuat ? &TypeOf<quat>()
							 : &TypeOf<bool>(),
			// What is not needed is as in an AnimatorParameter, so that the file does not have it.
			.Start = isVec3   ? vec4(parameter.StartVec3, 1)
					 : isQuat ? vec4(turn.x, turn.y, turn.z, turn.w)
							  : vec4(parameter.Start, 0, 0, 1),
			.Note = NoteOf(parameter),
			.Unit = parameter.Unit});
		if (isNumber && parameter.HasLimits())
		{
			out.Min = double(parameter.Min);
			out.Max = double(parameter.Max);
		}
	}
	return all;
}

// --- of a ParticleSource ---

const ParameterRows::Words& ParticleRows::Say() const
{
	static constexpr Words words{.Component = "ParticleSource",
		.Id = "effect parameters",
		.Note = "What its effect leaves to whoever uses it. A value set here is this source's own; scripts change it "
				"while the game is played",
		.Its = "its effect",
		.Several = "of several effects",
		.Unreadable = "the effect cannot be read"};
	return words;
}

AssetId ParticleRows::AssetOf(const void* component) const
{
	return static_cast<const ParticleSource*>(component)->Effect;
}

std::vector<ParameterRows::Own> ParticleRows::OwnOf(const void* component) const
{
	std::vector<Own> all;
	for (const ParticleParameterValue& own : static_cast<const ParticleSource*>(component)->Parameters)
		all.push_back({own.Name, own.AsVec4()});
	return all;
}

Json ParticleRows::ListOf(const std::vector<Own>& own) const
{
	ParticleSource changed;
	for (const Own& each : own)
		changed.Set(each.Name, each.Value);
	return ToJson(changed.Parameters);
}

std::optional<std::vector<ParameterRows::Parameter>> ParticleRows::Read(AssetDatabase& assets, AssetId asset)
{
	const Result<std::shared_ptr<const ParticleEffect>> effect = assets.Load<ParticleEffect>(asset);
	if (!effect)
		return {};
	m_Effect = *effect;
	std::vector<Parameter> all;
	for (const ParticleParameter& parameter : (*effect)->Parameters)
	{
		const bool isNumber = parameter.Kind == ParticleParameterKind::Number,
				   isColor = parameter.Kind == ParticleParameterKind::Color;
		all.push_back({.Name = parameter.Name,
			.What = isNumber  ? &TypeOf<float>()
					: isColor ? &TypeOf<vec4>()
							  : &TypeOf<vec3>(),
			// What is not needed is as in a ParticleParameterValue, so that the file does not have it.
			.Start = isNumber  ? vec4(parameter.Number, 0, 0, 1)
					 : isColor ? parameter.Color
							   : vec4(parameter.Vector, 1),
			.Note = std::format("In a script: self.Entity.ParticleSource:Set(\"{}\", {})", parameter.Name,
				isNumber  ? "1"
				: isColor ? "Color(1, 0.5, 0)"
						  : "Vec3(0, 1, 0)")});
	}
	return all;
}

} // namespace Engine::Editor::Ui
