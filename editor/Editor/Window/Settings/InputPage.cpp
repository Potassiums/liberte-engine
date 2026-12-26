#include "Editor/Window/Settings/InputPage.h"

#include "Editor/Window/Settings/ListRow.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <limits>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_Trash = 24;

std::string WrittenName(InputControl control)
{
	return ToJson(control).AsString();
}

const char* NoteOf(InputControl control)
{
	switch (control)
	{
	case InputControl::GamepadSouth:
		return "The lowest of the four: A on an Xbox controller, the cross on a PlayStation's";
	case InputControl::GamepadEast:
		return "The right one of the four: B on an Xbox controller, the circle on a PlayStation's";
	case InputControl::GamepadWest:
		return "The left one of the four: X on an Xbox controller, the square on a PlayStation's";
	case InputControl::GamepadNorth:
		return "The highest of the four: Y on an Xbox controller, the triangle on a PlayStation's";
	case InputControl::MouseX:
	case InputControl::MouseY:
		return "How far the mouse moved, in pixels. A game that has it in an action holds the pointer";
	case InputControl::WheelX:
	case InputControl::WheelY:
		return "How far the wheel was turned, in notches";
	default:
		return "";
	}
}

const char* GroupOf(InputControl control)
{
	return control >= InputControl::MouseX ||
				   (control >= InputControl::MouseLeft && control < InputControl::GamepadSouth)
			   ? "Mouse"
		   : control >= InputControl::GamepadSouth ? "Gamepad"
												   : "Keyboard";
}

std::string FreeActionName(const std::vector<InputAction>& all)
{
	std::string name = "Action";
	for (int i = 2; std::ranges::find(all, name, &InputAction::Name) != all.end(); i++)
		name = std::format("Action {}", i);
	return name;
}

struct Way
{
	ActionPart Part = ActionPart::X;
	float Scale = 1;
};
// Where a key most likely points: what it is called or where it lies says so, and else it is the next one in turn.
Way WayOf(InputControl control, size_t before, bool isVector)
{
	constexpr Way up{ActionPart::Y, 1}, left{ActionPart::X, -1}, down{ActionPart::Y, -1}, right{ActionPart::X, 1};
	Way way;
	switch (control)
	{
	case InputControl::W:
	case InputControl::Up:
	case InputControl::GamepadUp:
		way = up;
		break;
	case InputControl::A:
	case InputControl::Left:
	case InputControl::GamepadLeft:
		way = left;
		break;
	case InputControl::S:
	case InputControl::Down:
	case InputControl::GamepadDown:
		way = down;
		break;
	case InputControl::D:
	case InputControl::Right:
	case InputControl::GamepadRight:
		way = right;
		break;
	default:
		way = isVector ? std::array{up, left, down, right}[before % 4] : std::array{right, left}[before % 2];
	}
	return isVector ? way : Way{ActionPart::X, way.Scale};
}

const char* HowToAsk(ActionKind kind)
{
	return kind == ActionKind::Button ? "Input.WasPressed(\"{}\"), or IsDown and WasReleased"
		   : kind == ActionKind::Axis ? "Input.Value(\"{}\"), a number from -1 to 1"
									  : "Input.Vector(\"{}\"), with x to the right and y up";
}

} // namespace

std::string NameOfControl(InputControl control)
{
	std::string name = WrittenName(control);
	if (name.starts_with("Digit"))
		return name.substr(5);
	name = WordsOf(name);
	if (!name.empty() && std::isdigit(static_cast<unsigned char>(name.back())) && name.starts_with("Keypad"))
		name.insert(name.size() - 1, " ");
	return name;
}

InputBinding BindingFor(const InputAction& action, const InputBinding* now, InputControl control, float value)
{
	InputBinding made = now ? *now : InputBinding();
	made.Control = control;
	made.Direction = AxisDirection::Both;
	made.Disabled = false;
	const bool wasButton = now && IsButton(now->Control);
	if (IsButton(control))
	{
		if (wasButton || action.Kind == ActionKind::Button)
		{
			if (!wasButton)
				made.Scale = 1;
			return made; // Another key for the same.
		}
		const auto before = static_cast<size_t>(
			std::ranges::count_if(action.Bindings, [](const InputBinding& each) { return IsButton(each.Control); }));
		const Way way = WayOf(control, before, action.Kind == ActionKind::Vector);
		made.Part = way.Part;
		made.Scale = way.Scale;
		return made;
	}
	if (!now || wasButton)
		made.Scale = 1;
	if (action.Kind == ActionKind::Vector)
		made.Part = WrittenName(control).ends_with('Y') ? ActionPart::Y : ActionPart::X;
	// A stick that is to work as a button does so on the side to which it was pushed.
	else if (action.Kind == ActionKind::Button)
	{
		made.Scale = std::copysign(made.Scale, value);
		if (CategoryOf(control) == InputCategory::GamepadStickAxis)
			made.Direction = value < 0 ? AxisDirection::Negative : AxisDirection::Positive;
	}
	return made;
}

void InputPage::Change(const Edit& edit, std::function<void(Actions& all)> change)
{
	if (edit)
		m_Changes.emplace_back(edit, std::move(change));
}

void InputPage::Ask(Place place)
{
	m_Asked = place;
	m_WantsToAsk = true;
}

void InputPage::Bind(Place place, InputControl control, float value)
{
	Change({.IsChanged = true, .IsDone = true},
		[place, control, value](Actions& all)
		{
			if (place.Action >= all.size() || place.Binding > all[place.Action].Bindings.size())
				return; // Somebody else took it out meanwhile.
			InputAction& action = all[place.Action];
			const bool isNew = place.Binding == action.Bindings.size();
			const InputBinding made =
				BindingFor(action, isNew ? nullptr : &action.Bindings[place.Binding], control, value);
			if (isNew)
				action.Bindings.push_back(made);
			else
				action.Bindings[place.Binding] = made;
		});
}

void InputPage::Draw(Workspace& workspace)
{
	if (m_Advanced)
	{
		ImGui::SetCursorPosX(Pixels(10));
		if (Button("Back to Actions", Icon::Keys, {.IsFlat = false}, "Press controls to bind them"))
			m_Advanced = false;
		WrappedText("Players are local. Expand an action's Rules to allow or block controls. In Bindings, give a slot "
					"a stable Id and a Player (0 for all).",
			s_Colors.Dim);
		static const InputMap standard;
		m_Rows.Draw(workspace,
			{.Name = "ProjectInput",
				.What = &TypeOf<InputMap>(),
				.Values = {&workspace.Edited.Project()->Input},
				.Standard = &standard,
				.Set =
					[&workspace](const PropertyChange& change)
				{
					Json values = Json::MakeObject();
					for (const auto& each : change.Values.AsObject())
						values.Set("Input." + each.Name, each.Value);
					if (!values.AsObject().empty())
						workspace.Run("Project.Set", Json::MakeObject({{"Values", std::move(values)}}),
							{.MergeKey = workspace.DragKey()});
					if (change.IsDone)
						workspace.EndDrag();
				}},
			{});
		return;
	}
	const Actions& all = workspace.Edited.Project()->Input.Actions;
	WrappedText("What the player can do. Scripts ask for it by these names, so that the keys can be others later.",
		s_Colors.Dim);
	for (size_t i = 0; i < all.size(); i++)
		DrawAction(all, i);
	ImGui::Dummy({1, Pixels(8)});
	ImGui::SetCursorPosX(Pixels(10));
	if (Button("Add Action", Icon::Plus, {.IsFlat = false}, "Something else that the player can do"))
		Change({.IsChanged = true, .IsDone = true},
			[this](Actions& now)
			{
				now.push_back({.Name = FreeActionName(now)});
				m_Unfolded.insert(now.back().Name);
			});
	ImGui::SameLine(0, Pixels(10));
	if (Button("Players and Rebinding", Icon::Keys, {.IsFlat = false},
			"Local players, controller assignment, binding slots and restrictions"))
		m_Advanced = true;
}

void InputPage::DrawAction(const Actions& all, size_t index)
{
	const InputAction& action = all[index];
	const std::string id = std::format("action {}", index);
	const bool isOpen = m_Unfolded.contains(action.Name);
	{
		ListRow row;
		if (FoldButton(std::format("##{}", id).c_str(), isOpen, row.Left(20)))
		{
			if (isOpen)
				m_Unfolded.erase(action.Name);
			else
				m_Unfolded.insert(action.Name);
		}
		std::string name = action.Name;
		const Edit renamed = TextField(std::format("##{} name", id).c_str(), name, row.Left(150));
		std::string hint = std::format("In a script: {}", HowToAsk(action.Kind));
		if (const size_t at = hint.find("{}"); at != std::string::npos)
			hint.replace(at, 2, action.Name);
		Hint(hint);
		Change(renamed,
			[this, index, name](Actions& now)
			{
				// One that is refused stays as it is.
				if (!name.empty() && std::ranges::find(now, name, &InputAction::Name) == now.end() &&
					m_Unfolded.erase(now[index].Name) > 0)
					m_Unfolded.insert(name);
				now[index].Name = name;
			});

		static const std::vector<std::string> kinds = {"Button", "Axis", "Vector"};
		int kind = static_cast<int>(action.Kind);
		if (ChoiceField(std::format("##{} kind", id).c_str(), kind, kinds, row.Left(84)))
			Change({.IsChanged = true, .IsDone = true},
				[index, kind](Actions& now) { now[index].Kind = static_cast<ActionKind>(kind); });
		Hint("Button: down or not\nAxis: one number, as for a throttle\nVector: two numbers, as for walking");

		row.Right(s_Trash);
		if (Button(std::format("##{} remove", id).c_str(), Icon::Trash, {.Width = Pixels(s_Trash), .IconSize = 14},
				"Take the action out"))
			Change({.IsChanged = true, .IsDone = true},
				[index](Actions& now) { now.erase(now.begin() + static_cast<ptrdiff_t>(index)); });
		if (!isOpen)
		{
			std::string bound;
			for (const InputBinding& each : action.Bindings)
				bound += (bound.empty() ? "" : ", ") + NameOfControl(each.Control);
			row.Words(bound.empty() ? "nothing is bound to it" : bound, s_Colors.Dim);
		}
	}
	if (!isOpen)
		return;
	for (size_t i = 0; i < action.Bindings.size(); i++)
		DrawBinding(all, {index, i});
	DrawNewBinding(all, index);
	if (std::ranges::none_of(action.Bindings,
			[](const InputBinding& each) { return !IsButton(each.Control) && !IsMotion(each.Control); }))
		return;
	ListRow row(24);
	row.Words("Dead zone of sticks", s_Colors.Text, 174);
	double zone = std::round(double(action.DeadZone) * 1e4) / 1e4;
	const Edit edit = NumberField(
		std::format("##{} dead zone", id).c_str(), zone, {.Low = 0, .High = 0.9, .Step = 0.005}, row.Left(104));
	Hint("Sticks that are tilted less than this count as at rest: they never are quite");
	Change(edit, [index, zone](Actions& now) { now[index].DeadZone = static_cast<float>(zone); });
}

void InputPage::DrawBinding(const Actions& all, Place place)
{
	const InputAction& action = all[place.Action];
	const InputBinding& binding = action.Bindings[place.Binding];
	const std::string id = std::format("action {} binding {}", place.Action, place.Binding);
	const bool isButton = IsButton(binding.Control);
	const auto change = [&](const Edit& edit, std::function<void(InputBinding & now)> set)
	{ Change(edit, [place, set = std::move(set)](Actions& now) { set(now[place.Action].Bindings[place.Binding]); }); };
	ListRow row(24);
	const std::string note = NoteOf(binding.Control);
	if (Button(std::format("{}###{}", NameOfControl(binding.Control), id).c_str(), Icon::None,
			{.IsFlat = false, .Width = row.Left(150)},
			(note.empty() ? "" : note + "\n") + "Click to press another one"))
		Ask(place);
	DrawControlChoices(all, place,
		Button(std::format("##{} list", id).c_str(), Icon::Down,
			{.IsFlat = false, .Width = row.Left(20), .IconSize = 11}, "Choose from a list"));
	if (action.Kind == ActionKind::Vector)
	{
		static const std::vector<std::string> ways = {"Right", "Left", "Up", "Down"}, parts = {"Sideways", "Upwards"};
		int way = static_cast<int>(binding.Part) * (isButton ? 2 : 1) + (isButton && binding.Scale < 0 ? 1 : 0);
		if (ChoiceField(std::format("##{} way", id).c_str(), way, isButton ? ways : parts, row.Left(104)))
			change({.IsChanged = true, .IsDone = true},
				[isButton, way](InputBinding& now)
				{
					now.Part = static_cast<ActionPart>(isButton ? way / 2 : way);
					if (isButton)
						now.Scale = way % 2 == 1 ? -std::abs(now.Scale) : std::abs(now.Scale);
				});
	}
	const bool hasWay = isButton && action.Kind == ActionKind::Vector; // Then that says already if it is below 0.
	const float sign = hasWay && binding.Scale < 0 ? -1.0f : 1.0f;
	double scale = std::round(double(binding.Scale * sign) * 1e4) / 1e4;
	const Edit edit = NumberField(std::format("##{} scale", id).c_str(), scale,
		{.Low = hasWay ? 0 : -std::numeric_limits<double>::infinity(), .Step = 0.01, .HasBar = false, .Unit = "x"},
		row.Left(70));
	Hint(hasWay ? "What it counts is multiplied by this"
				: "What it counts is multiplied by this. Below 0 turns it around");
	change(edit, [scale, sign](InputBinding& now) { now.Scale = static_cast<float>(scale) * sign; });
	row.Right(s_Trash);
	if (Button(std::format("##{} remove", id).c_str(), Icon::Close, {.Width = Pixels(s_Trash), .IconSize = 12},
			"Take it out"))
		Change({.IsChanged = true, .IsDone = true},
			[place](Actions& now)
			{
				std::vector<InputBinding>& bindings = now[place.Action].Bindings;
				bindings.erase(bindings.begin() + static_cast<ptrdiff_t>(place.Binding));
			});
}

void InputPage::DrawNewBinding(const Actions& all, size_t action)
{
	const Place place{action, all[action].Bindings.size()};
	ListRow row(24);
	if (Button(std::format("Press to Add###action {} add", action).c_str(), Icon::Plus, {.Width = row.Left(150)},
			"Then press a key or a button, or push a stick"))
		Ask(place);
	DrawControlChoices(all, place,
		Button(std::format("##action {} add from list", action).c_str(), Icon::Down,
			{.Width = row.Left(20), .IconSize = 11}, "Choose from a list"));
}

void InputPage::DrawControlChoices(const Actions& all, Place place, bool isPressed)
{
	const float width = Pixels(230);
	if (!BeginPicker(std::format("controls {} {}", place.Action, place.Binding).c_str(), isPressed, m_Words, width))
		return;
	const std::vector<InputBinding>& bindings = all[place.Action].Bindings;
	ImGui::BeginChild("list", {width, Pixels(300)});
	const char* group = "";
	for (size_t i = 0; i < s_InputControlCount; i++)
	{
		const auto control = static_cast<InputControl>(i);
		const std::string name = NameOfControl(control);
		if (!HasWords(std::format("{} {} {}", GroupOf(control), name, WrittenName(control)), m_Words))
			continue;
		if (std::string_view(group) != GroupOf(control))
			MenuHeading(group = GroupOf(control));
		if (ChoiceRow(std::format("{}###control {}", name, WrittenName(control)).c_str(), Icon::None,
				place.Binding < bindings.size() && bindings[place.Binding].Control == control, NoteOf(control)))
		{
			Bind(place, control, 1);
			ImGui::CloseCurrentPopup();
		}
	}
	ImGui::EndChild();
	EndPopupMenu();
}

void InputPage::Hear(const std::vector<InputEvent>& events)
{
	if (!m_IsListening)
		return;
	for (const InputEvent& event : events)
	{
		// The mouse always moves a little, and Esc is the way out. Both can be chosen from the list.
		if (event.Control == InputControl::Count || event.Control == InputControl::Escape ||
			event.Control == InputControl::MouseX || event.Control == InputControl::MouseY)
			continue;
		const float least = IsMotion(event.Control) ? 0.01f : 0.6f; // A stick that is not quite at rest is not meant.
		if (!m_Heard && std::abs(event.Value) >= least)
			m_Heard = event;
	}
}

void InputPage::DrawQuestion(Workspace& workspace)
{
	const ProjectSettings& settings = *workspace.Edited.Project();
	if (std::exchange(m_WantsToAsk, false) && workspace.IsEditing())
	{
		ImGui::OpenPopup("press a control");
		m_Heard.reset();
	}
	m_IsListening = m_Asked.Action < settings.Input.Actions.size() &&
					BeginQuestion("press a control", "Press a Key or a Button", 380);
	if (m_IsListening)
	{
		workspace.StayAwake(); // Nobody announces what a gamepad does.
		ImGui::PushTextWrapPos();
		ImGui::TextUnformatted(std::format("It will be bound to {}. A stick, a trigger and the wheel will do as well.",
			settings.Input.Actions[m_Asked.Action].Name)
				.c_str());
		ImGui::PopTextWrapPos();
		ImGui::Dummy({1, Pixels(10)});
		const float width = Pixels(96);
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width);
		// Not by Enter and not by Space: these can be meant.
		const bool isPressed = Button("Cancel", Icon::None, {.IsFlat = false, .Width = width}, {}, "Esc"),
				   isOverIt = ImGui::IsItemHovered();
		if (m_Heard && m_Heard->Control == InputControl::MouseLeft && isOverIt)
			m_Heard.reset();
		if (m_Heard)
			Bind(m_Asked, m_Heard->Control, m_Heard->Value);
		if (m_Heard || isPressed || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		{
			ImGui::CloseCurrentPopup();
			m_IsListening = false;
		}
		EndQuestion();
	}
}

void InputPage::CarryOut(Workspace& workspace)
{
	m_Rows.CarryOut();
	for (const auto& [edit, change] : std::exchange(m_Changes, {}))
	{
		if (edit.IsChanged || edit.IsTakenBack)
		{
			Actions all = workspace.Edited.Project()->Input.Actions;
			change(all);
			workspace.Run("Project.Set",
				Json::MakeObject({{"Values", Json::MakeObject({{"Input.Actions", ToJson(all)}})}}),
				{.MergeKey = workspace.DragKey()});
		}
		if (edit.IsDone || edit.IsTakenBack)
			workspace.EndDrag();
	}
}

} // namespace Engine::Editor::Ui
