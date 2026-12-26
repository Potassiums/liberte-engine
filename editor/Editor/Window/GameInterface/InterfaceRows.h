#pragma once
// What the design in the Details is written with. Only its own files include this.
#include "Editor/Window/GameInterface/InterfaceDetails.h"

#include "Editor/Window/ItemBook.h"
#include "Engine/Math/Color.h"

#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

inline constexpr Edit s_Click{.IsChanged = true, .IsDone = true};

struct InterfaceDetails::Rows // Fields below each other.
{
	static constexpr float s_Gap = 6, s_Row = 29; // Points.

	float Left, Y, Width;

	explicit Rows(float width)
		: Left(ImGui::GetCursorScreenPos().x),
		  Y(ImGui::GetCursorScreenPos().y),
		  Width(width)
	{
	}
	// The next field goes to one of so many columns. Returns how wide that is.
	float Cell(int column, int columns) const
	{
		const float gap = Pixels(s_Gap), each = std::floor((Width - gap * float(columns - 1)) / float(columns));
		ImGui::SetCursorScreenPos({Left + float(column) * (each + gap), Y});
		return column + 1 == columns ? Width - float(column) * (each + gap) : each;
	}
	void Next(float points = s_Row) { Y += Pixels(points); }
	void End() const
	{
		ImGui::SetCursorScreenPos({Left, Y});
		ImGui::Dummy({0, 0}); // Dear ImGui wants something there if nothing follows.
	}
	// Begins a section, below a line. True: the button at its right was pressed, whose name in tests is `id`.
	bool Heading(const char* name, const char* id = nullptr, Icon icon = Icon::None, std::string_view hint = {})
	{
		const ImGuiWindow* window = ImGui::GetCurrentWindow();
		ImDrawList* list = ImGui::GetWindowDrawList();
		Next(5);
		list->AddRectFilled({window->InnerRect.Min.x, Y}, {window->InnerRect.Max.x, Y + 1}, s_Colors.Shell);
		Next(5);
		PushFace(Face::Strong);
		TextIn(list, {Left, Y}, {Left + Width - Pixels(28), Y + FieldHeight()}, name, s_Colors.Text);
		PopFace();
		const bool isPressed = id && Small(id, icon, hint);
		Next();
		return isPressed;
	}
	// The name of one of several things in a section, with a button to take it away.
	bool Name(const char* name, const char* id, std::string_view hint)
	{
		TextIn(
			ImGui::GetWindowDrawList(), {Left, Y}, {Left + Width - Pixels(28), Y + FieldHeight()}, name, s_Colors.Dim);
		const bool isPressed = Small(id, Icon::Minus, hint);
		Next(s_Row - 1);
		return isPressed;
	}
	bool Small(const char* id, Icon icon, std::string_view hint) const
	{
		ImGui::SetCursorScreenPos({Left + Width - Pixels(24), Y});
		return Button(id, icon, {.Width = Pixels(26), .IconSize = 14, .IconColor = s_Colors.Dim}, hint);
	}
	bool Check(const char* id, bool& isOn, bool isMixed, const char* words, std::string_view hint)
	{
		ImGui::SetCursorScreenPos({Left, Y});
		const bool isPressed = CheckBox(id, isOn, isMixed);
		Hint(hint);
		TextIn(ImGui::GetWindowDrawList(), {Left + Pixels(26), Y}, {Left + Width, Y + FieldHeight()}, words,
			s_Colors.Text);
		Next(s_Row - 2);
		return isPressed;
	}
	void Words(std::string_view text)
	{
		ImGui::SetCursorScreenPos({Left, Y});
		DrawWords(text, s_Colors.Dim, Width);
		Y = ImGui::GetCursorScreenPos().y;
	}
};

// A field for a number that is a member of a component, for all that are given.
template <class T, class Member>
void InterfaceDetails::NumberOf(
	std::span<const EntityId> ids, float width, const FieldText& text, Member member, NumberLook look, double times)
{
	const World& world = Scene();
	const auto valueOf = [&](EntityId id) { return double(member(*world.TryGet<T>(world.Find(id)))) * times; };
	NumberOfAll(ids, text.Id, width, look, text.Hint, valueOf,
		[&](float value)
		{
			Set(ids, text.Component, text.Field,
				look.IsWhole && times == 1 ? Json(static_cast<int64_t>(value)) : Json(value / float(times)));
		});
}

// A field to choose one of the values of an enum in, of which `names` has one for each.
template <class T, class Value>
void InterfaceDetails::ChoiceOf(std::span<const EntityId> ids, float width, const FieldText& text, Value T::* member,
	std::span<const std::string> names)
{
	const World& world = Scene();
	const auto valueOf = [&](EntityId id) { return world.TryGet<T>(world.Find(id))->*member; };
	const Value now = valueOf(ids.back());
	const bool isMixed = std::ranges::any_of(ids, [&](EntityId id) { return valueOf(id) != now; });
	int index = int(now);
	if (ChoiceField(text.Id, index, names, width, isMixed))
		Hold({.IsChanged = true, .IsDone = true},
			[&] { Set(ids, text.Component, text.Field, ToJson(static_cast<Value>(index))); });
	Hint(text.Hint);
}

template <class T>
void InterfaceDetails::CheckOf(
	Rows& rows, std::span<const EntityId> ids, const FieldText& text, bool T::* member, const char* words)
{
	const World& world = Scene();
	const auto valueOf = [&](EntityId id) { return world.TryGet<T>(world.Find(id))->*member; };
	bool isOn = valueOf(ids.back());
	const bool isMixed = std::ranges::any_of(ids, [&](EntityId id) { return valueOf(id) != isOn; });
	if (rows.Check(text.Id, isOn, isMixed, words, text.Hint))
		Hold({.IsChanged = true, .IsDone = true}, [&] { Set(ids, text.Component, text.Field, isOn); });
}

} // namespace Engine::Editor::Ui
