#include "Editor/Window/SettingRows.h"

#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float RowPoints = 28, WidestField = 190, ResetPoints = 24;

std::string IdOf(const char* name)
{
	return std::string("###") + name;
}

float WidthOf(std::span<const RowChoice> choices)
{
	float words = 0;
	for (const RowChoice& choice : choices)
		words += TextWidth(choice.Name);
	return words;
}

} // namespace

bool WordChoice(int& index, std::span<const RowChoice> choices, float width)
{
	const float words = WidthOf(choices);
	const float spare = std::floor((width - words) / float(choices.size()));
	ImVec2 at = ImGui::GetCursorScreenPos();
	const float left = at.x, height = FieldHeight();
	ImDrawList* list = ImGui::GetWindowDrawList();
	const bool isEnabled = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) == 0;
	list->AddRectFilled(at, {at.x + width, at.y + height}, s_Colors.Well, Pixels(3));
	bool isChanged = false;
	for (size_t i = 0; i < choices.size(); i++)
	{
		const ImVec2 end(i + 1 < choices.size() ? std::floor(at.x + TextWidth(choices[i].Name) + spare) : left + width,
			at.y + height);
		ImGui::SetCursorScreenPos(at);
		const bool isPressed = ImGui::InvisibleButton(choices[i].Name, {end.x - at.x, height}),
				   isHovered = ImGui::IsItemHovered(), isOn = index == static_cast<int>(i);
		if (isOn || isHovered)
			list->AddRectFilled(at, end,
				!isOn       ? s_Colors.ButtonHot
				: isEnabled ? s_Colors.Selected
							: s_Colors.Header,
				Pixels(3));
		TextIn(list, at, {end.x + 1, end.y}, choices[i].Name,
			Fade(isOn || isHovered ? s_Colors.Bright : s_Colors.Text, isEnabled ? 1.0f : 0.45f), 0.5f);
		Hint(choices[i].Note);
		if (isPressed && !isOn)
		{
			index = static_cast<int>(i);
			isChanged = true;
		}
		at.x = end.x;
	}
	return isChanged;
}

void SettingRows::Begin(Workspace& workspace)
{
	m_Workspace = &workspace;
}

void SettingRows::End()
{
	DragNamesWidth(m_Workspace->Settings().NamesWidth);
	m_Workspace = nullptr;
}

bool SettingRows::Section(const char* name)
{
	bool isOpen = !m_Folded.contains(name);
	Ui::Section(name, isOpen);
	if (isOpen)
		m_Folded.erase(name);
	else
		m_Folded.insert(name);
	return isOpen;
}

float SettingRows::Frame::Width() const
{
	return std::max(Pixels(40), Right - Pixels(ResetPoints) - Split - Pixels(4));
}

SettingRows::Frame SettingRows::BeginRow(const char* name, const RowLook& look, bool isChanged, int lines)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	Frame frame{.At = ImGui::GetCursorScreenPos(), .Left = window->InnerRect.Min.x, .Right = window->InnerRect.Max.x};
	frame.Split = std::floor(frame.Left + (frame.Right - frame.Left) * m_Workspace->Settings().NamesWidth);
	frame.Height = Pixels(RowPoints) * float(lines);
	frame.HasReset = isChanged && look.IsEnabled;
	const float top = frame.At.y, bottom = top + frame.Height;
	const bool isHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
						   ImGui::IsMouseHoveringRect({frame.Left, top}, {frame.Right, bottom});
	if (isHovered)
		list->AddRectFilled({frame.Left, top}, {frame.Right, bottom}, s_Colors.Hover);
	list->AddRectFilled({frame.Left, bottom - 1}, {frame.Right, bottom}, s_Colors.Line);
	if (isChanged)
		list->AddRectFilled({frame.Left, top}, {frame.Left + Pixels(2), bottom - 1}, s_Colors.Accent);
	ImGui::PushID(name);
	ImGui::SetCursorScreenPos({frame.Left, top});
	ImGui::InvisibleButton("name", {std::max(1.0f, frame.Split - frame.Left), Pixels(RowPoints)});
	Hint(*look.Note ? std::string(name) + "\n" + look.Note : std::string(name));
	TextIn(list, {frame.Left + Pixels(10), top}, {frame.Split - Pixels(6), top + Pixels(RowPoints)}, name,
		Fade(isHovered ? s_Colors.Bright : s_Colors.Text, look.IsEnabled ? 1.0f : 0.45f));
	ImGui::SetCursorScreenPos({frame.Split + Pixels(2), top + std::floor((Pixels(RowPoints) - FieldHeight()) / 2)});
	ImGui::BeginDisabled(!look.IsEnabled);
	return frame;
}

bool SettingRows::EndRow(const Frame& frame)
{
	ImGui::EndDisabled();
	bool isReset = false;
	if (frame.HasReset)
	{
		ImGui::SetCursorScreenPos(
			{frame.Right - Pixels(ResetPoints), frame.At.y + std::floor((Pixels(RowPoints) - FieldHeight()) / 2)});
		isReset = Button("##reset", Icon::Reset, {.Width = Pixels(22), .IconSize = 13, .IconColor = s_Colors.Dim},
			"Back to the standard");
	}
	ImGui::PopID();
	ImGui::SetCursorScreenPos(frame.At);
	ImGui::Dummy({1, frame.Height});
	return isReset;
}

Edit SettingRows::DrawNumber(const char* name, double& value, const RowLook& look, bool isWhole)
{
	const Frame frame = BeginRow(name, look, look.Standard && std::abs(value - *look.Standard) > 1e-6);
	Edit edit = NumberField(IdOf(name).c_str(), value,
		{.Low = look.Low,
			.High = look.High,
			.Typed = look.Typed,
			.Step = look.Step > 0 ? look.Step
					: isWhole     ? 0.1
								  : 0.05,
			.HasBar = look.HasBar,
			.Unit = look.Unit,
			.IsWhole = isWhole},
		std::min(frame.Width(), Pixels(WidestField)));
	if (EndRow(frame))
	{
		value = *look.Standard;
		edit = {.IsChanged = true, .IsDone = true};
	}
	return edit;
}

Edit SettingRows::Number(const char* name, double& value, const RowLook& look)
{
	return DrawNumber(name, value, look, false);
}

Edit SettingRows::Whole(const char* name, int& value, const RowLook& look)
{
	double number = value;
	const Edit edit = DrawNumber(name, number, look, true);
	value = static_cast<int>(std::lround(number));
	return edit;
}

bool SettingRows::Switch(const char* name, bool& isOn, const RowLook& look)
{
	const Frame frame = BeginRow(name, look, look.Standard && isOn != (*look.Standard != 0));
	bool isChanged = CheckBox(IdOf(name).c_str(), isOn);
	if (EndRow(frame))
	{
		isOn = !isOn;
		isChanged = true;
	}
	return isChanged;
}

bool SettingRows::Choice(const char* name, int& index, std::span<const RowChoice> choices, const RowLook& look)
{
	const Frame frame = BeginRow(name, look, look.Standard && index != static_cast<int>(*look.Standard));
	const float width = std::min(frame.Width(), Pixels(WidestField));
	bool isChanged = false;
	if (choices.size() <= 3 && WidthOf(choices) + Pixels(9) * float(choices.size()) <= width)
		isChanged = WordChoice(index, choices, width);
	else
	{
		std::vector<std::string> names;
		for (const RowChoice& choice : choices)
			names.emplace_back(choice.Name);
		isChanged = ChoiceField(IdOf(name).c_str(), index, names, width);
		if (index >= 0 && static_cast<size_t>(index) < choices.size())
			Hint(choices[static_cast<size_t>(index)].Note);
	}
	if (EndRow(frame))
	{
		index = static_cast<int>(*look.Standard);
		isChanged = true;
	}
	return isChanged;
}

Edit SettingRows::Place(const char* name, dvec3& at, const RowLook& look)
{
	constexpr const char* letters[] = {"X", "Y", "Z"};
	const auto isOther = [&](int axis) { return look.Standard && std::abs(at[axis] - *look.Standard) > 1e-6; };
	// Side by side where a number like -176.5 can be read in each of them, else one below the other.
	const float gap = Pixels(4), share = m_Workspace->Settings().NamesWidth,
				room = ImGui::GetCurrentWindow()->InnerRect.GetWidth() * (1 - share) - Pixels(ResetPoints + 4);
	const bool areBeside = room >= 3 * Pixels(62) + 2 * gap;
	const Frame frame = BeginRow(name, look, isOther(0) || isOther(1) || isOther(2), areBeside ? 1 : 3);
	const ImVec2 from = ImGui::GetCursorScreenPos();
	Edit edit;
	for (int i = 0; i < 3; i++)
	{
		if (areBeside && i > 0)
			ImGui::SameLine(0, gap);
		else
			ImGui::SetCursorScreenPos({from.x, from.y + Pixels(RowPoints) * float(i)});
		// What comes out of a turned grid is never quite round.
		double value = std::round(at[i] * 1e5) / 1e5;
		const Edit part = NumberField((IdOf(name) + " " + letters[i]).c_str(), value,
			{.Low = look.Low,
				.High = look.High,
				.Step = look.Step > 0 ? look.Step : 0.05,
				.HasBar = look.HasBar,
				.Unit = look.Unit,
				.Axis = s_Colors.Axis(i),
				.Letter = letters[i]},
			areBeside ? std::floor((frame.Width() - 2 * gap) / 3) : std::min(frame.Width(), Pixels(WidestField)));
		if (part.IsChanged || part.IsTakenBack)
			at[i] = value;
		edit.IsChanged |= part.IsChanged;
		edit.IsDone |= part.IsDone;
		edit.IsTakenBack |= part.IsTakenBack;
	}
	if (EndRow(frame))
	{
		at = dvec3(*look.Standard);
		edit = {.IsChanged = true, .IsDone = true};
	}
	return edit;
}

Edit SettingRows::Color(const char* name, vec3& color, const RowLook& look)
{
	const Frame frame = BeginRow(name, look, look.Standard && color != vec3(float(*look.Standard)));
	vec4 value(color, 1);
	Edit edit = ColorField(IdOf(name).c_str(), value, false, std::min(frame.Width(), Pixels(WidestField)));
	if (EndRow(frame))
	{
		value = vec4(vec3(float(*look.Standard)), 1);
		edit = {.IsChanged = true, .IsDone = true};
	}
	color = vec3(value);
	return edit;
}

bool SettingRows::Asset(const char* name, AssetId& asset, std::string_view kind, const char* none, const RowLook& look)
{
	const Frame frame = BeginRow(name, look, static_cast<bool>(asset));
	bool isChanged = m_Assets.Draw(*m_Workspace, asset, kind, frame.Width(), {.None = none});
	if (EndRow(frame))
	{
		asset = {};
		isChanged = true;
	}
	return isChanged;
}

void SettingRows::Reading(const char* name, std::string_view text, const RowLook& look)
{
	const Frame frame = BeginRow(name, look, false);
	const ImVec2 at = ImGui::GetCursorScreenPos();
	TextIn(ImGui::GetWindowDrawList(), at, {at.x + frame.Width(), at.y + FieldHeight()}, text, s_Colors.Dim);
	EndRow(frame);
}

void SettingRows::Note(std::string_view text)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x + Pixels(10), width = window->InnerRect.Max.x - Pixels(10) - left;
	const ImVec2 at = ImGui::GetCursorScreenPos(),
				 size = ImGui::CalcTextSize(text.data(), text.data() + text.size(), false, width);
	window->DrawList->AddText(ImGui::GetFont(), ImGui::GetFontSize(), {left, at.y + Pixels(6)}, s_Colors.Dim,
		text.data(), text.data() + text.size(), width);
	ImGui::Dummy({1, size.y + Pixels(12)});
}

int SettingRows::Buttons(std::span<const RowButton> buttons, int across)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const int count = static_cast<int>(buttons.size());
	const float left = window->InnerRect.Min.x + Pixels(8), gap = Pixels(4),
				each =
					std::floor((window->InnerRect.Max.x - Pixels(8) - left - gap * float(across - 1)) / float(across)),
				top = ImGui::GetCursorScreenPos().y + Pixels(4), step = FieldHeight() + gap;
	int pressed = -1;
	for (int i = 0; i < count; i++)
	{
		const RowButton& button = buttons[static_cast<size_t>(i)];
		ImGui::SetCursorScreenPos({left + float(i % across) * (each + gap), top + float(i / across) * step});
		if (Button(button.Name, button.Look,
				{.IsOn = button.IsOn, .IsEnabled = button.IsEnabled, .IsFlat = false, .Width = each},
				std::string(button.Name) + (*button.Note ? "\n" : "") + button.Note, button.Keys))
			pressed = i;
	}
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, top});
	ImGui::Dummy({1, step * float((count + across - 1) / across)});
	return pressed;
}

} // namespace Engine::Editor::Ui
