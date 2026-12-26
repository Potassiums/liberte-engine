#include "Editor/Window/PropertyRows.h"

#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Core/Text.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/World/Prefab.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float RowPoints = 28, WidestField = 190;
constexpr size_t MostElements = 200; // Of a list. Nobody looks through more of them by hand.

std::string UnitOf(const Field* field)
{
	return !field ? "" : field->Unit == "degrees" ? "\xC2\xB0" : field->Unit;
}

const void* FieldIn(const void* value, const Field& field)
{
	return static_cast<const char*>(value) + field.Offset;
}

bool IsLeftOut(const PropertySource& source, const Field& field)
{
	return std::ranges::find(source.Without, field.Name) != source.Without.end();
}

bool IsParticleValue(const Type& type)
{
	return &type == &TypeOf<ParticleNumber>() || &type == &TypeOf<ParticleVector>() ||
		   &type == &TypeOf<ParticleColor>();
}

// Where its place is among them, whatever the case. -1: it is none of them.
int IndexAmong(const std::vector<std::string>& names, std::string_view name)
{
	const auto found = std::ranges::find_if(names, [&](const std::string& each) { return IsSameName(each, name); });
	return found == names.end() ? -1 : static_cast<int>(found - names.begin());
}

// Whether each element of such a list has to have a name of its own.
bool NeedsName(const Type& element)
{
	const Field* name = element.Kind == TypeKind::Struct && !element.IsRow ? element.FindField("Name") : nullptr;
	return name && name->IsRequired && name->ValueType->Kind == TypeKind::String;
}

// What is to join the others, with a name that none of them has: "Layer 2" beside "Layer".
Json WithFreeName(Json one, const Json::Array& others, std::string wish)
{
	const auto isTaken = [&](const std::string& name)
	{
		return std::ranges::any_of(
			others, [&](const Json& other) { return IsSameName(other.Find("Name")->AsString(), name); });
	};
	std::string name = wish;
	// After "Layer 2" comes "Layer 3", and not "Layer 2 2".
	if (const size_t last = wish.find_last_not_of("0123456789");
		last != std::string::npos && last > 0 && wish[last] == ' ')
		wish.resize(last);
	for (int i = 2; isTaken(name); i++)
		name = std::format("{} {}", wish, i);
	one.Set("Name", name);
	return one;
}

// What counts in none of them, as they are set, is not offered.
bool CountsInAny(const Type& type, const Field& field, const std::vector<const void*>& values)
{
	return std::ranges::any_of(values, [&](const void* value) { return Counts(type, field, value); });
}

// Where a value of a particle comes from is chosen in its own row, and not once more below it.
bool IsInRowOfValue(const Type& type, const Field& field)
{
	return IsParticleValue(type) && (field.Name == "Kind" || field.Name == "Parameter");
}

// A struct is found as well by what is in it.
bool IsFoundBy(const Field& field, std::string_view words)
{
	if (HasWords(std::format("{} {} {}", WordsOf(field.Name), field.Name, field.Note), words))
		return true;
	return field.ValueType->Kind == TypeKind::Struct &&
		   std::ranges::any_of(field.ValueType->Fields, [&](const Field& inner) { return IsFoundBy(inner, words); });
}

NumberLook LookFor(const Type& type, const Field* field, std::string& unit)
{
	unit = UnitOf(field);
	NumberLook look{.Unit = unit.c_str(), .IsWhole = type.Kind == TypeKind::Integer};
	if (type.Kind == TypeKind::Integer)
	{
		const auto [low, high] = IntegerRange(type);
		look.Low = static_cast<double>(low);
		look.High = static_cast<double>(high);
	}
	if (field)
	{
		look.Low = std::max(look.Low, field->Min);
		look.High = std::min(look.High, field->Max);
	}
	// A bar from 0 to a million tells nothing, and a hand could not set it.
	look.HasBar = look.High - look.Low <= 1000;
	return look;
}

std::string DescribeStandard(const Type& type, const void* standard)
{
	const Json value = ToJson(type, standard);
	std::string text = value.IsString() ? value.AsString()
					   : value.IsBool() ? value.AsBool() ? "on" : "off"
										: WriteJson(value, JsonStyle::Compact);
	return text.empty() || value.IsNull() ? "nothing" : text.size() > 60 ? std::string() : text;
}

} // namespace

void DrawParticleCurve(ImDrawList* list, const Type& type, const void* value, ImVec2 low, ImVec2 high)
{
	DrawWell(list, low, high, false);
	std::vector<std::pair<float, vec4>> keys;
	int lines = 1;
	if (&type == &TypeOf<ParticleNumber>())
		for (const ParticleNumberKey& key : static_cast<const ParticleNumber*>(value)->Keys)
			keys.emplace_back(std::clamp(key.At, 0.0f, 1.0f), vec4(key.Value));
	else if (&type == &TypeOf<ParticleVector>())
	{
		for (const ParticleVectorKey& key : static_cast<const ParticleVector*>(value)->Keys)
			keys.emplace_back(std::clamp(key.At, 0.0f, 1.0f), vec4(key.Value, 0));
		lines = 3;
	}
	else
	{
		for (const ParticleColorKey& key : static_cast<const ParticleColor*>(value)->Keys)
			keys.emplace_back(std::clamp(key.At, 0.0f, 1.0f), key.Value);
		lines = 0;
	}
	if (keys.empty())
		return;
	const float left = low.x + 1, right = high.x - 1, top = low.y + 1, bottom = high.y - 1;
	keys.insert(keys.begin(), {0.0f, keys.front().second});
	keys.emplace_back(1.0f, keys.back().second);
	const auto across = [&](float at) { return left + (right - left) * at; };
	if (lines == 0)
	{
		const auto shown = [](vec4 color)
		{
			// As bright as the screen can, in its own hue: light goes far beyond 1.
			const float most = std::max({color.x, color.y, color.z, 1.0f});
			const vec3 seen = glm::pow(vec3(color) / most, vec3(1 / 2.2f));
			return ImGui::ColorConvertFloat4ToU32({seen.x, seen.y, seen.z, std::clamp(color.w, 0.0f, 1.0f)});
		};
		for (size_t i = 0; i + 1 < keys.size(); i++)
		{
			const ImU32 from = shown(keys[i].second), to = shown(keys[i + 1].second);
			list->AddRectFilledMultiColor(
				{across(keys[i].first), top}, {across(keys[i + 1].first), bottom}, from, to, to, from);
		}
		return;
	}
	float least = 0, most = 0;
	for (const auto& [at, what] : keys)
		for (int i = 0; i < lines; i++)
		{
			least = std::min(least, what[i]);
			most = std::max(most, what[i]);
		}
	const float room = std::max(most - least, 1e-6f), edge = Pixels(3);
	for (int line = 0; line < lines; line++)
		for (size_t i = 0; i + 1 < keys.size(); i++)
		{
			const auto up = [&](const vec4& what)
			{ return bottom - edge - (bottom - top - 2 * edge) * (what[line] - least) / room; };
			list->AddLine({across(keys[i].first), up(keys[i].second)},
				{across(keys[i + 1].first), up(keys[i + 1].second)}, lines == 1 ? s_Colors.Accent : s_Colors.Axis(line),
				Pixels(1.5f));
		}
}

// Six numbers have no room beside a name, and neither have the keys of a curve: they are below it.
bool PropertyRows::BeginsOpen(const Row& row)
{
	if (row.Values.empty() || !IsParticleValue(*row.ValueType))
		return false;
	const auto is = [&](ParticleValueKind kind)
	{
		const Field& field = *std::ranges::find(row.ValueType->Fields, std::string_view("Kind"), &Field::Name);
		return *static_cast<const ParticleValueKind*>(FieldIn(row.Values.back(), field)) == kind;
	};
	return is(ParticleValueKind::Curve) ||
		   (is(ParticleValueKind::Random) && row.ValueType == &TypeOf<ParticleVector>());
}

bool PropertyRows::IsOpen(const Row& row) const
{
	const auto found = m_Unfolded.find(m_Source->Name + "/" + row.Path);
	return found == m_Unfolded.end() ? BeginsOpen(row) : found->second;
}

void PropertyRows::Unfold(const std::string& path, bool isOpen)
{
	m_Unfolded[m_Source->Name + "/" + path] = isOpen;
}

bool PropertyRows::IsMixed(const Row& row)
{
	return std::ranges::any_of(
		row.Values, [&](const void* value) { return !AreEqual(*row.ValueType, value, row.Values.back()); });
}

bool PrefabFields::Has(std::string_view path) const
{
	return std::ranges::any_of(
		Own, [&](const std::string& own) { return LeadsInto(own, path) || LeadsInto(path, own); });
}

bool PropertyRows::IsChanged(const Row& row) const
{
	if (m_Source->Copy)
		return row.Standard && m_Source->Copy->Has(row.Path);
	return row.Standard && std::ranges::any_of(row.Values,
							   [&](const void* value) { return !AreEqual(*row.ValueType, value, row.Standard); });
}

size_t PropertyRows::CountChanged(const PropertySource& source)
{
	return static_cast<size_t>(std::ranges::count_if(source.What->Fields,
		[&](const Field& field)
		{
			if (IsLeftOut(source, field) || !CountsInAny(*source.What, field, source.Values))
				return false;
			if (source.Copy)
				return source.Copy->Has(field.Name);
			return std::ranges::any_of(source.Values, [&](const void* value)
				{ return !AreEqual(*field.ValueType, FieldIn(value, field), FieldIn(source.Standard, field)); });
		}));
}

void PropertyRows::CarryOut()
{
	for (const std::function<void()>& run : std::exchange(m_Later, {}))
		run();
}

// --- changing ---

// Remembers what each of them has when a drag begins, for the way back.
void PropertyRows::Hold(const Row& row)
{
	const std::string held = m_Source->Name + "/" + row.Path;
	if (m_HeldPath == held)
		return;
	m_HeldPath = held;
	m_Held.clear();
	for (const void* value : row.Values)
		m_Held.push_back(ToJson(*row.ValueType, value));
}

void PropertyRows::Put(const Row& row, const std::string& path, Json value, const Edit& edit)
{
	if (!edit)
		return;
	if (edit.IsChanged)
		Hold(row);
	const auto set = m_Source->Set;
	if (edit.IsTakenBack)
	{
		// Each gets what it had.
		for (size_t i = 0; i < m_Held.size(); i++)
			Later([set, change = PropertyChange{i, Json::MakeObject({{row.Path, m_Held[i]}}), i + 1 == m_Held.size()}]
				{ set(change); });
	}
	else
		Later([set, change = PropertyChange{{},
						edit.IsChanged ? Json::MakeObject({{path, std::move(value)}}) : Json::MakeObject(),
						edit.IsDone}] { set(change); });
	if (edit.IsDone || edit.IsTakenBack)
		m_HeldPath.clear();
}

void PropertyRows::TakeBack(const Row& row)
{
	if (const PrefabFields* const copy = m_Source->Copy)
		Later([run = copy->Run, path = row.Path] { run("Prefab.Revert", path); });
	else
		Replace(row, ToJson(*row.ValueType, row.Standard));
}

void PropertyRows::EditList(const Row& list, const std::function<void(Json::Array&)>& edit)
{
	const auto set = m_Source->Set;
	for (size_t i = 0; i < list.Values.size(); i++)
	{
		Json value = ToJson(*list.ValueType, list.Values[i]);
		edit(value.AsArray());
		Later([set, change = PropertyChange{i, Json::MakeObject({{list.Path, std::move(value)}}),
						i + 1 == list.Values.size()}] { set(change); });
	}
}

// "Keys[2]": the list is what is before the last bracket.
ptrdiff_t PropertyRows::IndexOf(const Row& element)
{
	return static_cast<ptrdiff_t>(std::stoul(element.Path.substr(element.Path.rfind('[') + 1)));
}

PropertyRows::Row PropertyRows::ListAround(const Row& element) const
{
	Row list{.Path = element.Path.substr(0, element.Path.rfind('['))};
	for (const void* value : m_Source->Values)
	{
		const Result<ValueRef> found = FindValue(*m_Source->What, const_cast<void*>(value), list.Path, m_Source->Name);
		list.ValueType = found->ValueType;
		list.Values.push_back(found->Value);
	}
	return list;
}

// --- rows ---

size_t PropertyRows::Draw(Workspace& workspace, const PropertySource& source, const Filter& filter, bool isShown)
{
	m_Workspace = &workspace;
	m_Source = &source;
	m_Filter = filter;
	// All of them, if it is the whole that was searched for.
	const bool isAllFound = filter.Words.empty() || HasWords(WordsOf(source.Name) + " " + source.Name, filter.Words);
	ImGui::PushID(source.Name.c_str());
	size_t listed = 0;
	for (const Field& field : source.What->Fields)
	{
		if (IsLeftOut(source, field) || !CountsInAny(*source.What, field, source.Values) ||
			(!isAllFound && !IsFoundBy(field, filter.Words)))
			continue;
		Row row{.Path = field.Name,
			.Name = source.KeepsNames ? field.Name : WordsOf(field.Name),
			.ValueType = field.ValueType,
			.About = &field,
			.Standard = FieldIn(source.Standard, field),
			.Depth = source.Depth};
		for (const void* value : source.Values)
			row.Values.push_back(FieldIn(value, field));
		// One that is being dragged may not vanish from under the mouse when it is as it comes for a moment.
		if (filter.HasOnlyChanged && !IsChanged(row) && m_HeldPath != source.Name + "/" + row.Path)
			continue;
		listed++;
		if (isShown)
			DrawRow(row);
	}
	ImGui::PopID();
	m_Workspace = nullptr;
	m_Source = nullptr;
	return listed;
}

void PropertyRows::DrawRow(const Row& row)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x, right = window->InnerRect.Max.x, height = Pixels(RowPoints);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y);
	const bool isList = row.ValueType->Kind == TypeKind::List, isStruct = row.ValueType->Kind == TypeKind::Struct,
			   folds = isList || isStruct;
	const std::string foldKey = m_Source->Name + "/" + row.Path;
	const bool isOpen = folds && (IsOpen(row) || (isStruct && !m_Filter.Words.empty()));

	// What is far out of sight only takes its room; but not while it is being changed.
	const bool isSeen = at.y + height >= window->ClipRect.Min.y && at.y <= window->ClipRect.Max.y;
	if (isSeen || m_HeldPath == foldKey || ImGui::IsAnyItemActive())
	{
		ImGui::PushID(row.Path.c_str());
		const float split = std::floor(left + (right - left) * m_Workspace->Settings().NamesWidth), reset = Pixels(24);
		const bool isHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
							   ImGui::IsMouseHoveringRect(at, {right, at.y + height});
		const bool isChanged = IsChanged(row), isLit = isHovered || ImGui::IsPopupOpen("row");
		if (isLit)
			list->AddRectFilled(at, {right, at.y + height}, s_Colors.Hover);
		list->AddRectFilled({left, at.y + height - 1}, {right, at.y + height}, s_Colors.Line);
		if (isChanged)
			list->AddRectFilled(at, {left + Pixels(2), at.y + height - 1}, s_Colors.Accent);

		// Its name.
		const float x = left + Pixels(10) + float(row.Depth) * Pixels(14),
					y = at.y + std::floor((height - FieldHeight()) / 2);
		ImGui::SetCursorScreenPos({left, at.y});
		if (ImGui::InvisibleButton("name", {std::max(1.0f, split - left), height}) && folds)
			Unfold(row.Path, !isOpen);
		NameItem(ImGui::GetItemID(), row.Path.c_str());
		if (ImGui::IsItemHovered() && ImGui::IsMouseReleased(1))
			ImGui::OpenPopup("row");
		if (row.About && !row.IsElement)
		{
			std::string hint = row.About->Note;
			const std::string valid = DescribeValid(*row.ValueType, row.About);
			if (row.ValueType->Kind == TypeKind::Integer || row.ValueType->Kind == TypeKind::Real)
				hint += (hint.empty() ? "" : "\n") + std::string("Valid: ") + valid;
			// An entity there is not the one here, so nobody could do anything with its id.
			if (row.Standard && !folds && !(m_Source->Copy && CanNameEntities(*row.ValueType)))
				if (const std::string standard = DescribeStandard(*row.ValueType, row.Standard); !standard.empty())
					hint += (hint.empty() ? "" : "\n") +
							std::string(m_Source->Copy ? "In the prefab: " : "Standard: ") + standard;
			Hint(hint);
		}
		if (folds)
			DrawIcon(list, isOpen ? Icon::Down : Icon::Right,
				{x - Pixels(4), at.y + std::floor((height - Pixels(10)) / 2)}, Pixels(10), s_Colors.Dim);
		TextIn(list, {x + (folds ? Pixels(10) : 0), at.y}, {split - Pixels(6), at.y + height}, row.Name,
			isLit ? s_Colors.Bright : s_Colors.Text);

		// Its value.
		ImGui::SetCursorScreenPos({split + Pixels(2), y});
		const float room = right - reset - split - Pixels(4);
		if (room > Pixels(20))
			DrawValue(row, room);

		ImGui::SetCursorScreenPos({right - reset, y});
		if (row.IsElement)
		{
			if (isLit &&
				Button("##take out", Icon::Close, {.Width = Pixels(22), .IconSize = 12, .IconColor = s_Colors.Dim},
					"Take it out of the list"))
				EditList(ListAround(row), [at = IndexOf(row)](Json::Array& all) { all.erase(all.begin() + at); });
		}
		else if (isChanged &&
				 Button("##reset", Icon::Reset, {.Width = Pixels(22), .IconSize = 13, .IconColor = s_Colors.Dim},
					 m_Source->Copy ? "Back to the prefab's" : "Back to the standard"))
			TakeBack(row);
		DrawRowMenu(row);
		ImGui::PopID();
	}
	ImGui::SetCursorScreenPos(at);
	ImGui::Dummy({1, height});

	if (!isOpen)
		return;
	if (isStruct)
	{
		for (const Field& field : row.ValueType->Fields)
		{
			if (!CountsInAny(*row.ValueType, field, row.Values) || IsInRowOfValue(*row.ValueType, field))
				continue;
			Row inner{.Path = row.Path + "." + field.Name,
				.Name = WordsOf(field.Name),
				.ValueType = field.ValueType,
				.About = &field,
				.Standard = row.Standard ? FieldIn(row.Standard, field) : nullptr,
				.Depth = row.Depth + 1};
			for (const void* value : row.Values)
				inner.Values.push_back(FieldIn(value, field));
			DrawRow(inner);
		}
		return;
	}
	const Type& type = *row.ValueType;
	const size_t count = type.ListCount(row.Values.back());
	if (std::ranges::any_of(row.Values, [&](const void* value) { return type.ListCount(value) != count; }))
		return; // Which of them belong together?
	for (size_t i = 0; i < std::min(count, MostElements); i++)
	{
		Row inner{.Path = std::format("{}[{}]", row.Path, i),
			.Name = std::to_string(i),
			.ValueType = type.Element,
			.About = row.About,
			.Depth = row.Depth + 1,
			.IsElement = true};
		for (const void* value : row.Values)
			inner.Values.push_back(type.ListAt(const_cast<void*>(value), i)); // Only to look at.
		DrawRow(inner);
	}
	if (count > MostElements)
	{
		const ImVec2 below(left + Pixels(24) + float(row.Depth) * Pixels(14), ImGui::GetCursorScreenPos().y);
		TextIn(list, below, {right, below.y + height}, std::format("and {} more", count - MostElements), s_Colors.Dim);
		ImGui::Dummy({1, height});
	}
}

void PropertyRows::DrawRowMenu(const Row& row)
{
	if (!BeginContextMenu("row"))
		return;
	if (MenuItem("Copy Value", Icon::Copy))
	{
		const Json value = ToJson(*row.ValueType, row.Values.back());
		ImGui::SetClipboardText((value.IsString() ? value.AsString() : WriteJson(value, JsonStyle::Compact)).c_str());
	}
	if (MenuItem("Paste Value", Icon::Paste))
	{
		const char* text = ImGui::GetClipboardText();
		// Words are pasted as they are; everything else is written as JSON.
		Result<Json> read = ReadJson(text ? text : "");
		const bool isWords = row.ValueType->Kind == TypeKind::String && (!read || !read->IsString());
		Json value = isWords || !read ? Json(std::string(text ? text : "")) : read.Take();
		AnyValue trial(*row.ValueType);
		if (const Result<void> good = FromJson(*row.ValueType, trial.Data(), value, row.Name, row.About); !good)
			m_Workspace->Say(good.GetError().Describe(), LogLevel::Warning);
		else
			Replace(row, std::move(value));
	}
	if (MenuItem("Copy Name"))
		ImGui::SetClipboardText((m_Source->KeepsNames ? row.Path : m_Source->Name + "." + row.Path).c_str());
	if (row.IsElement)
	{
		ImGui::Separator();
		const Row whole = ListAround(row);
		const ptrdiff_t index = IndexOf(row),
						count = static_cast<ptrdiff_t>(whole.ValueType->ListCount(whole.Values.back()));
		if (MenuItem("Move Up", Icon::Up, nullptr, false, index > 0))
			EditList(
				whole, [index](Json::Array& all) { std::iter_swap(all.begin() + index, all.begin() + index - 1); });
		if (MenuItem("Move Down", Icon::Down, nullptr, false, index + 1 < count))
			EditList(
				whole, [index](Json::Array& all) { std::iter_swap(all.begin() + index, all.begin() + index + 1); });
		if (MenuItem("Duplicate", Icon::Duplicate))
			EditList(whole,
				[index, needsName = NeedsName(*row.ValueType)](Json::Array& all)
				{
					Json copy = all[static_cast<size_t>(index)];
					if (needsName)
						copy = WithFreeName(copy, all, copy.Find("Name")->AsString());
					all.insert(all.begin() + index + 1, std::move(copy));
				});
		if (MenuItem("Take Out", Icon::Trash))
			EditList(whole, [index](Json::Array& all) { all.erase(all.begin() + index); });
	}
	else if (row.Standard)
	{
		ImGui::Separator();
		const PrefabFields* const copy = m_Source->Copy;
		if (MenuItem(
				copy ? "Back to the Prefab's" : "Back to the Standard", Icon::Reset, nullptr, false, IsChanged(row)))
			TakeBack(row);
		if (copy && MenuItem("Apply to the Prefab", Icon::Check, nullptr, false, IsChanged(row)))
			Later([run = copy->Run, path = row.Path] { run("Prefab.Apply", path); });
	}
	EndPopupMenu();
}

// --- values ---

void PropertyRows::DrawValue(const Row& row, float width)
{
	const Type& type = *row.ValueType;
	const void* value = row.Values.back();
	const bool isMixed = IsMixed(row);
	const float field = std::min(width, Pixels(WidestField));
	switch (type.Kind)
	{
	case TypeKind::Bool:
	{
		bool isOn = *static_cast<const bool*>(value);
		if (CheckBox("##value", isOn, isMixed))
			Replace(row, isOn);
		break;
	}
	case TypeKind::Integer:
	case TypeKind::Real:
	{
		std::string unit;
		NumberLook look = LookFor(type, row.About, unit);
		look.IsMixed = isMixed;
		double number = ToJson(type, value).AsReal();
		const Edit edit = NumberField("##value", number, look, field);
		Put(row, row.Path, look.IsWhole ? Json(static_cast<int64_t>(number)) : Json(static_cast<float>(number)), edit);
		break;
	}
	case TypeKind::String:
	{
		if (const auto choices = m_Source->Choices.find(row.Path); choices != m_Source->Choices.end())
		{
			DrawTextChoice(row, choices->second, width);
			break;
		}
		std::string text = *static_cast<const std::string*>(value);
		const Edit edit = TextField("##value", text, width, isMixed);
		Put(row, row.Path, text, edit);
		break;
	}
	case TypeKind::Vector:
		if (row.About && row.About->IsColor && type.Count >= 3)
		{
			const float* parts = static_cast<const float*>(value);
			vec4 color(parts[0], parts[1], parts[2], type.Count > 3 ? parts[3] : 1);
			const Edit edit = ColorField("##value", color, type.Count > 3, field, isMixed);
			Put(row, row.Path, type.Count > 3 ? ToJson(color) : ToJson(vec3(color)), edit);
		}
		else
			DrawNumbers(row, width, type.Count);
		break;
	case TypeKind::Rotation:
		DrawRotation(row, width);
		break;
	case TypeKind::Entity:
		DrawEntity(row, width);
		break;
	case TypeKind::Asset:
		DrawAsset(row, width);
		break;
	case TypeKind::Enum:
	{
		const std::string name = ToJson(type, value).AsString();
		std::vector<std::string> names;
		int index = -1;
		for (const EnumValue& each : type.Values)
		{
			if (each.Name == name)
				index = static_cast<int>(names.size());
			names.push_back(WordsOf(each.Name));
		}
		if (ChoiceField("##value", index, names, field, isMixed))
			Replace(row, type.Values[static_cast<size_t>(index)].Name);
		break;
	}
	case TypeKind::Any:
	{
		// Only its owner knows what is in it, so it is written as in the file.
		std::string text = WriteJson(*static_cast<const Json*>(value), JsonStyle::Compact);
		if (TextField("##value", text, width, isMixed))
		{
			if (Result<Json> read = ReadJson(text))
				Replace(row, read.Take());
			else
				m_Workspace->Say(read.GetError().Describe(), LogLevel::Warning);
		}
		break;
	}
	case TypeKind::List:
		DrawListHead(row, width);
		break;
	case TypeKind::Struct:
		if (IsParticleValue(type))
			DrawParticleValue(row, width);
		else if (row.IsElement && NeedsName(type)) // Else one would have to unfold them all to find one.
		{
			const auto& name = *static_cast<const std::string*>(FieldIn(value, *type.FindField("Name")));
			const ImVec2 at = ImGui::GetCursorScreenPos();
			TextIn(ImGui::GetWindowDrawList(), at, {at.x + width, at.y + FieldHeight()}, isMixed ? "several" : name,
				s_Colors.Dim);
		}
		break; // Of others the fields say it, below.
	case TypeKind::Shared:
	{
		// Too much to show: only how much there is of what.
		std::string text;
		const void* inside = type.LookInto(value);
		for (const Field& each : type.Element->Fields)
			if (each.ValueType->Kind == TypeKind::List)
				text += std::format("{}{} {}", text.empty() ? "" : ", ",
					each.ValueType->ListCount(FieldIn(inside, each)), WordsOf(each.Name));
		std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		const ImVec2 at = ImGui::GetCursorScreenPos();
		TextIn(ImGui::GetWindowDrawList(), at, {at.x + width, at.y + FieldHeight()}, text, s_Colors.Dim);
		break;
	}
	}
}

void PropertyRows::DrawParticleValue(const Row& row, float width)
{
	const Type& type = *row.ValueType;
	const auto part = [&](const char* name)
	{
		const Field& field = *std::ranges::find(type.Fields, std::string_view(name), &Field::Name);
		Row out{.Path = row.Path + "." + name, .Name = name, .ValueType = field.ValueType, .About = &field};
		for (const void* value : row.Values)
			out.Values.push_back(FieldIn(value, field));
		return out;
	};
	const Row kindRow = part("Kind"), valueRow = part("Value"), keysRow = part("Keys"), nameRow = part("Parameter");
	const auto kind = *static_cast<const ParticleValueKind*>(kindRow.Values.back());
	const bool isMixed = IsMixed(kindRow), isVector = &type == &TypeOf<ParticleVector>();

	struct Way
	{
		ParticleValueKind Kind;
		const char* Name;
		Icon Look;
		const char* Note;
	};
	static constexpr Way ways[] = {{ParticleValueKind::Constant, "Constant", Icon::Minus, "Always the same"},
		{ParticleValueKind::Random, "Random", Icon::Expand, "Between two, another one for each particle"},
		{ParticleValueKind::Curve, "Curve", Icon::Curve, "Changes with the time. Its keys are below"},
		{ParticleValueKind::Parameter, "Parameter", Icon::Key,
			"One of the effect's Parameters, which each source and scripts can change"}};
	const Way& way = ways[static_cast<size_t>(kind)];
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float gap = Pixels(4), button = Pixels(26), left = at.x + button + gap, rest = width - button - gap;
	if (Button("##way", way.Look, {.IsFlat = false, .Width = button, .IconSize = 14},
			isMixed ? "They are not all of one kind" : std::format("{}: {}", way.Name, way.Note)))
		ImGui::OpenPopup("ways");
	if (BeginPopupMenu("ways", {at.x, at.y + FieldHeight() + Pixels(2)}))
	{
		for (const Way& each : ways)
		{
			if (MenuItem(each.Name, each.Look, nullptr, each.Kind == kind && !isMixed))
			{
				Json values = Json::MakeObject({{kindRow.Path, each.Name}});
				// A curve begins as what it was, and not as nothing.
				if (each.Kind == ParticleValueKind::Curve && keysRow.ValueType->ListCount(keysRow.Values.back()) == 0)
				{
					const Json now = ToJson(*valueRow.ValueType, valueRow.Values.back());
					values.Set(keysRow.Path, Json::MakeArray({Json::MakeArray({0, now}), Json::MakeArray({1, now})}));
				}
				// The one it had before may be gone.
				if (each.Kind == ParticleValueKind::Parameter && m_Source->Effect)
					if (const std::vector<std::string> names = m_Source->Effect->ParametersFor(type);
						IndexAmong(names, *static_cast<const std::string*>(nameRow.Values.back())) < 0)
						values.Set(nameRow.Path, names.empty() ? "" : names.front());
				Later([set = m_Source->Set, values = std::move(values)] { set({.Values = values, .IsDone = true}); });
				Unfold(row.Path);
			}
			Hint(each.Note);
		}
		EndPopupMenu();
	}
	if (isMixed || rest < Pixels(20))
		return;

	const auto draw = [&](const Row& what, float x, float room)
	{
		ImGui::SetCursorScreenPos({x, at.y});
		ImGui::PushID(what.Name.c_str());
		DrawValue(what, room);
		ImGui::PopID();
	};
	const float field = std::min(rest, Pixels(WidestField));
	ImDrawList* list = ImGui::GetWindowDrawList();
	switch (kind)
	{
	case ParticleValueKind::Constant:
		draw(valueRow, left, isVector ? rest : field);
		break;
	case ParticleValueKind::Random:
		if (isVector) // Six numbers have no room.
			TextIn(list, {left, at.y}, {left + rest, at.y + FieldHeight()}, "between two, below", s_Colors.Dim);
		else
		{
			const float half = std::floor((field - gap) / 2);
			draw(valueRow, left, half);
			draw(part("Most"), left + half + gap, half);
		}
		break;
	case ParticleValueKind::Curve:
		DrawParticleCurve(list, type, row.Values.back(), {left, at.y}, {left + field, at.y + FieldHeight()});
		break;
	case ParticleValueKind::Parameter:
		if (!m_Source->Effect)
		{
			draw(nameRow, left, field);
			break;
		}
		ImGui::SetCursorScreenPos({left, at.y});
		DrawParameterChoice(nameRow, m_Source->Effect->ParametersFor(type), rest);
		break;
	}
}

// Any other name would be refused.
void PropertyRows::DrawParameterChoice(const Row& name, const std::vector<std::string>& choices, float width)
{
	if (choices.empty())
	{
		const ImVec2 at = ImGui::GetCursorScreenPos();
		TextIn(ImGui::GetWindowDrawList(), at, {at.x + width, at.y + FieldHeight()}, "add one to Parameters, below",
			s_Colors.Dim);
		return;
	}
	int index = IndexAmong(choices, *static_cast<const std::string*>(name.Values.back()));
	if (ChoiceField("##parameter", index, choices, std::min(width, Pixels(WidestField)), IsMixed(name)))
		Replace(name, choices[static_cast<size_t>(index)]);
}

void PropertyRows::DrawNumbers(const Row& row, float width, int count)
{
	constexpr const char* names[] = {"x", "y", "z", "w"};
	constexpr const char* letters[] = {"X", "Y", "Z", "W"};
	constexpr const char* ids[] = {"##x", "##y", "##z", "##w"};
	std::string unit;
	NumberLook look = LookFor(*row.ValueType, row.About, unit);
	look.Step = unit == "m" ? 0.05 : 0.01;
	const float gap = Pixels(4), each = std::floor((width - gap * float(count - 1)) / float(count));
	const float* parts = static_cast<const float*>(row.Values.back());
	for (int i = 0; i < count; i++)
	{
		if (i > 0)
			ImGui::SameLine(0, gap);
		look.IsMixed = std::ranges::any_of(
			row.Values, [&](const void* value) { return static_cast<const float*>(value)[i] != parts[i]; });
		look.Axis = i < 3 ? s_Colors.Axis(i) : s_Colors.Dim;
		look.Letter = letters[i];
		double number = double(parts[i]);
		const Edit edit = NumberField(ids[i], number, look, each);
		// Only this one: the others of the other things stay as they are.
		Put(row, row.Path + "." + names[i], static_cast<float>(number), edit);
	}
}

void PropertyRows::DrawRotation(const Row& row, float width)
{
	constexpr const char* letters[] = {"X", "Y", "Z"};
	constexpr const char* ids[] = {"##x", "##y", "##z"};
	std::vector<vec3>& shown = m_Degrees[m_Source->Name + "/" + row.Path];
	shown.resize(row.Values.size(), vec3(0));
	for (size_t i = 0; i < row.Values.size(); i++)
	{
		// What was typed stays, as long as it is the same rotation: 0, 200, 0 and not 180, -20, 180.
		const vec3 now = ToEulerDegrees(*static_cast<const quat*>(row.Values[i]), shown[i]);
		if (glm::length(now - shown[i]) > 0.02f)
			shown[i] = now;
	}
	const float gap = Pixels(4), each = std::floor((width - gap * 2) / 3);
	for (int i = 0; i < 3; i++)
	{
		if (i > 0)
			ImGui::SameLine(0, gap);
		// What comes out of a quaternion is never quite round.
		double degrees = std::round(double(shown.back()[i]) * 1000) / 1000;
		NumberLook look{.Step = 0.5, .Unit = "\xC2\xB0", .Axis = s_Colors.Axis(i), .Letter = letters[i]};
		look.IsMixed =
			std::ranges::any_of(shown, [&](const vec3& one) { return std::abs(one[i] - shown.back()[i]) > 0.01f; });
		const Edit edit = NumberField(ids[i], degrees, look, each);
		if (!edit)
			continue;
		if (row.Values.size() == 1 || edit.IsTakenBack || !edit.IsChanged)
		{
			if (edit.IsChanged)
				shown.back()[i] = static_cast<float>(degrees);
			Put(row, row.Path, ToJson(shown.back()), edit);
			continue;
		}
		// Each keeps its other two angles.
		Hold(row);
		const auto set = m_Source->Set;
		for (size_t thing = 0; thing < shown.size(); thing++)
		{
			shown[thing][i] = static_cast<float>(degrees);
			Later([set, change = PropertyChange{thing, Json::MakeObject({{row.Path, ToJson(shown[thing])}}),
							edit.IsDone && thing + 1 == shown.size()}] { set(change); });
		}
		if (edit.IsDone)
			m_HeldPath.clear();
	}
}

void PropertyRows::DrawTextChoice(const Row& row, const TextChoices& choices, float width)
{
	const std::string& now = *static_cast<const std::string*>(row.Values.back());
	const bool isMixed = IsMixed(row);
	const bool isMissing = !isMixed && !now.empty() && !choices.Names.empty() &&
						   std::ranges::find(choices.Names, now) == choices.Names.end();
	const bool isPressed = ListField("##value",
		isMixed       ? "several"
		: now.empty() ? "Choose one"
					  : now,
		{.Look = isMissing ? Icon::Warning : Icon::None,
			.IconColor = isMissing ? s_Colors.Bad : 0,
			.IsFaint = isMixed || now.empty()},
		width);
	if (isMissing)
		Hint(choices.WhyMissing);
	const float wide = std::max(width, Pixels(240));
	if (!BeginPicker("texts", isPressed, m_PickerWords, wide))
		return;
	ImGui::BeginChild("list", {wide, Pixels(300)});
	std::vector<const std::string*> found;
	for (const std::string& name : choices.Names)
		if (HasWords(name, m_PickerWords))
			found.push_back(&name);
	if (found.empty())
	{
		ImGui::PushTextWrapPos(wide);
		ImGui::TextDisabled("%s", choices.Names.empty() ? choices.WhyNone.c_str() : "Nothing is called that");
		ImGui::PopTextWrapPos();
	}
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(found.size()));
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
		{
			const std::string& name = *found[static_cast<size_t>(i)];
			if (ChoiceRow(std::format("{}###choice {}", name, name).c_str(), Icon::None, name == now && !isMixed))
			{
				Replace(row, name);
				ImGui::CloseCurrentPopup();
			}
		}
	ImGui::EndChild();
	EndPopupMenu();
}

void PropertyRows::DrawEntity(const Row& row, float width)
{
	const World& world = m_Workspace->Edited.Shown();
	const std::string having = row.About ? row.About->Having : "";
	const ComponentType* const needed = having.empty() ? nullptr : world.Registry().Find(having);
	const auto isPossible = [&](Entity entity) { return !needed || world.TryGet(entity, *needed); };
	const EntityId id = *static_cast<const EntityId*>(row.Values.back());
	const Entity now = world.Find(id);
	const bool isMixed = IsMixed(row);
	const std::string name = isMixed ? "several" : !id ? "None" : now == Entity::None ? "Gone" : world.NameOf(now);
	const bool isPressed = Button(std::format("{}###entity", name).c_str(),
		now != Entity::None && !isMixed ? IconOfEntity(world, now) : Icon::None,
		{.IsFlat = false, .Opens = true, .Width = width, .IconColor = 0},
		now != Entity::None ? "Click to choose another one" : "");
	if (ImGui::BeginDragDropTarget())
	{
		if (ImGui::AcceptDragDropPayload(s_EntityPayload) && !m_Workspace->Dragged.empty())
		{
			const EntityId dragged = m_Workspace->Dragged.back();
			if (const Entity entity = world.Find(dragged); entity != Entity::None && !isPossible(entity))
				m_Workspace->Say(
					std::format("\"{}\" has no {}, which {} needs", world.NameOf(entity), having, row.Name),
					LogLevel::Warning);
			else
				Replace(row, dragged.ToText());
		}
		ImGui::EndDragDropTarget();
	}
	const float wide = std::max(width, Pixels(240));
	if (!BeginPicker("entities", isPressed, m_PickerWords, wide))
		return;
	ImGui::BeginChild("list", {wide, Pixels(300)});
	if (ChoiceRow("None", Icon::None, !id && !isMixed))
	{
		Replace(row, {});
		ImGui::CloseCurrentPopup();
	}
	std::vector<Entity> found;
	for (const World::OutlineEntry& entry : world.Outline())
		if (isPossible(entry.At) && HasWords(world.NameOf(entry.At), m_PickerWords))
			found.push_back(entry.At);
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(found.size()));
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
		{
			const Entity entity = found[static_cast<size_t>(i)];
			if (ChoiceRow(std::format("{}###{}", world.NameOf(entity), world.IdOf(entity).ToText()).c_str(),
					IconOfEntity(world, entity), entity == now && !isMixed))
			{
				Replace(row, world.IdOf(entity).ToText());
				ImGui::CloseCurrentPopup();
			}
		}
	ImGui::EndChild();
	EndPopupMenu();
}

void PropertyRows::DrawAsset(const Row& row, float width)
{
	AssetId asset = *static_cast<const AssetId*>(row.Values.back());
	if (m_Assets.Draw(*m_Workspace, asset, row.About ? row.About->AssetKind : "", width, {.IsMixed = IsMixed(row)}))
		Replace(row, asset ? Json(asset.ToText()) : Json());
}

void PropertyRows::DrawListHead(const Row& row, float width)
{
	const Type& type = *row.ValueType;
	const size_t count = type.ListCount(row.Values.back());
	const bool isUneven =
		std::ranges::any_of(row.Values, [&](const void* value) { return type.ListCount(value) != count; });
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const std::string text = isUneven ? "several" : std::format("{} {}", count, count == 1 ? "element" : "elements");
	TextIn(ImGui::GetWindowDrawList(), at, {at.x + width - Pixels(28), at.y + FieldHeight()}, text, s_Colors.Dim);
	ImGui::SetCursorScreenPos({at.x + width - Pixels(24), at.y});
	if (!Button("##add", Icon::Plus, {.Width = Pixels(24), .IconSize = 14}, "Add one at the end"))
		return;
	// Like the last one, because most lists hold much the same.
	const AnyValue fresh(*type.Element);
	std::string called = row.Name; // The first of the Layers is "Layer".
	if (called.ends_with('s'))
		called.pop_back();
	EditList(row,
		[first = ToJson(*type.Element, fresh.Data()), called, needsName = NeedsName(*type.Element)](Json::Array& all)
		{
			Json next = all.empty() ? first : all.back();
			if (needsName)
				next = WithFreeName(next, all, all.empty() ? called : next.Find("Name")->AsString());
			all.push_back(std::move(next));
		});
	Unfold(row.Path);
	if (type.Element->Kind == TypeKind::Struct && !isUneven) // What is in it is changed next.
		Unfold(std::format("{}[{}]", row.Path, count));
}

} // namespace Engine::Editor::Ui
