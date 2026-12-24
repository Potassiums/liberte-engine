#include "Editor/Window/Animation/AnimationWidgets.h"

#include "Editor/Window/ItemBook.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace Engine::Editor::Ui
{

void DrawCharacterMenu(AnimationDesk& desk, ImVec2 at, float width, std::string& words)
{
	const std::string name = desk.NameOfCharacter();
	ImGui::SetCursorScreenPos(at);
	const bool isPressed = Button(std::format("{}###character", name.empty() ? "Character" : name).c_str(),
		width < Pixels(84) ? Icon::None : Icon::Person, {.IsFlat = false, .Opens = true, .Width = width},
		"Who is shown\nIt follows what is selected in the scene");
	if (!BeginPicker("characters", isPressed, words, Pixels(280)))
		return;
	const std::vector<AnimationDesk::Listed> all = desk.Characters();
	bool hasModels = false, isAny = false;
	for (const AnimationDesk::Listed& one : all)
	{
		if (!HasWords(one.Name, words))
			continue;
		if (!isAny && one.Entity)
			MenuHeading("In the Scene");
		if (!one.Entity && !std::exchange(hasModels, true))
			MenuHeading("Models");
		isAny = true;
		const bool isOn = one.Entity ? one.Entity == desk.Object() : !desk.Object() && one.Asset == desk.ShownModel();
		const std::string label =
			std::format("{}###character {}", one.Name, one.Entity ? one.Entity.ToText() : one.Asset.ToText());
		if (!ChoiceRow(label.c_str(), one.Entity ? Icon::Person : Icon::Mesh, isOn))
			continue;
		if (one.Entity)
			desk.TakeEntity(one.Entity);
		else
			desk.TakeModel(one.Asset);
		ImGui::CloseCurrentPopup();
	}
	if (!isAny)
		ImGui::TextDisabled(all.empty() ? "There is no model with a skeleton yet" : "None is called that");
	EndPopupMenu();
}

std::optional<AssetId> DrawClipChoices(AnimationDesk& desk, AssetId now, std::string& words)
{
	const float width = Pixels(280);
	if (ImGui::IsWindowAppearing())
	{
		ImGui::SetKeyboardFocusHere();
		words.clear();
	}
	SearchField("find clip", "Search clips...", words, width);
	struct Line
	{
		const char* Heading = nullptr;
		const AnimationDesk::Listed* Clip = nullptr;
	};
	std::vector<Line> lines;
	const std::vector<AnimationDesk::ClipGroup>& groups = desk.Clips();
	for (const AnimationDesk::ClipGroup& group : groups)
	{
		const size_t before = lines.size();
		for (const AnimationDesk::Listed& clip : group.Clips)
			if (HasWords(clip.Name, words))
			{
				if (lines.size() == before)
					lines.push_back({.Heading = group.Name});
				lines.push_back({.Clip = &clip});
			}
	}
	std::optional<AssetId> chosen;
	const float high = Pixels(25);
	if (ImGui::BeginChild(
			"clip choices", {width, high * static_cast<float>(std::clamp<size_t>(lines.size(), 1, 14)) + Pixels(4)}))
	{
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
		if (lines.empty())
			ImGui::TextDisabled(groups.empty() ? "There is no clip yet" : "No clip is called that");
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(lines.size()), high);
		while (clipper.Step())
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
			{
				const Line& line = lines[static_cast<size_t>(i)];
				const float y = ImGui::GetCursorPosY();
				if (line.Clip)
				{
					if (ChoiceRow(std::format("{}###clip {}", line.Clip->Name, line.Clip->Asset.ToText()).c_str(),
							Icon::Animation, line.Clip->Asset == now))
						chosen = line.Clip->Asset;
				}
				else
				{
					const ImVec2 low = ImGui::GetCursorScreenPos();
					TextIn(ImGui::GetWindowDrawList(), {low.x + Pixels(6), low.y}, {low.x + width, low.y + high},
						line.Heading, s_Colors.Faint);
				}
				ImGui::SetCursorPosY(y + high);
			}
		ImGui::Dummy({0, 0});
		ImGui::PopStyleVar();
	}
	ImGui::EndChild();
	if (chosen)
		ImGui::CloseCurrentPopup();
	return chosen;
}

// --- the character ---

bool CharacterView::Draw(ImVec2 at, ImVec2 size, const std::vector<mat4>& places)
{
	const ImGuiIO& io = ImGui::GetIO();
	const ImVec2 end(at.x + size.x, at.y + size.y);
	m_At = at;
	m_Size = size;
	ImGui::SetCursorScreenPos(at);
	ImGui::SetNextItemAllowOverlap();
	ImGui::InvisibleButton("character picture", size,
		ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	NameItem(ImGui::GetItemID(), "character picture");
	const bool isHovered = ImGui::IsItemHovered(), isActive = ImGui::IsItemActive();
	if (ImGui::IsItemActivated())
		m_WasTurned = false;
	const int button = ImGui::IsMouseDown(ImGuiMouseButton_Left)    ? ImGuiMouseButton_Left
					   : ImGui::IsMouseDown(ImGuiMouseButton_Right) ? ImGuiMouseButton_Right
																	: ImGuiMouseButton_Middle;
	if (isActive && ImGui::IsMouseDragPastThreshold(button, Pixels(3)))
		m_WasTurned = true;
	if (isActive && m_WasTurned && button == ImGuiMouseButton_Left)
	{
		m_Look.Yaw =
			std::remainder(m_Look.Yaw + io.MouseDelta.x * 0.011f / ThemeScale(), 2 * std::numbers::pi_v<float>);
		m_Look.Pitch = std::clamp(m_Look.Pitch + io.MouseDelta.y * 0.011f / ThemeScale(), -1.45f, 1.45f);
	}
	else if (isActive && m_WasTurned)
		m_Look.Shift =
			glm::clamp(m_Look.Shift + vec2(-io.MouseDelta.x, io.MouseDelta.y) / size.y, vec2(-3.0f), vec2(3.0f));
	if (isHovered)
	{
		ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
		if (io.MouseWheel != 0)
			m_Look.Away = std::clamp(m_Look.Away * std::pow(0.88f, io.MouseWheel), 0.12f, 3.0f);
		if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
			m_Look = {};
	}
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRectFilled(at, end, s_Colors.Well, Pixels(4));
	if (const ImTextureID picture = m_Pictures.Wish(
			m_Shot, m_Desk, places, m_Look, {static_cast<uint32_t>(size.x), static_cast<uint32_t>(size.y)});
		picture != ImTextureID_Invalid)
		list->AddImageRounded(ImTextureRef(picture), at, end, {0, 0}, {1, 1}, IM_COL32_WHITE, Pixels(4));
	return isHovered;
}

std::optional<ImVec2> CharacterView::PlaceOf(vec3 inModel) const
{
	const std::optional<vec2> point = m_Pictures.PlaceOf(m_Shot, inModel);
	return point ? std::optional(ImVec2(m_At.x + point->x * m_Size.x, m_At.y + point->y * m_Size.y)) : std::nullopt;
}

// --- formulas ---

Edit FormulaField::Draw(
	const std::string& name, std::string& text, const AnimationGraph& graph, const Look& look, float width)
{
	ImGui::PushID(name.c_str());
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float more = Pixels(22), field = width - more - Pixels(3);
	const ImGuiID id = ImGui::GetID("##formula");
	if (m_Into == id)
		ImGui::SetKeyboardFocusHere();
	Edit edit = TextField("##formula", text, field);
	NameItem(id, name.c_str());
	if (m_Into == id && ImGui::IsItemActive())
	{
		m_Into = 0;
		if (ImGuiInputTextState* state = ImGui::GetInputTextState(id))
			state->ReloadUserBufAndMoveToEnd(); // Else the first letter would take the place of all that is there.
	}
	if (look.Wrong)
	{
		ImGui::GetWindowDrawList()->AddRect(at, {at.x + field, at.y + FieldHeight()}, s_Colors.Bad, Pixels(3));
		Hint(*look.Wrong);
	}
	else if (text.empty())
		TextIn(ImGui::GetWindowDrawList(), {at.x + Pixels(8), at.y}, {at.x + field, at.y + FieldHeight()},
			look.IsCondition ? "Speed > 0.1" : "Speed * 2", s_Colors.Faint);
	ImGui::SetCursorScreenPos({at.x + field + Pixels(3), at.y});
	if (Button("##names", Icon::Down, {.IsFlat = false, .Width = more, .IconSize = 9},
			"The parameters, and what else can be written"))
		ImGui::OpenPopup("names");
	NameItem(ImGui::GetItemID(), (name + " names").c_str());
	const ImVec2 below(at.x, at.y + FieldHeight());
	if (const Unzoomed whole; BeginPopupMenu("names", {below.x, below.y + Pixels(2)}))
	{
		const auto put = [&](std::string_view word)
		{
			if (!text.empty() && text.back() != ' ' && text.back() != '(')
				text += ' ';
			text += word;
			edit = {.IsChanged = true, .IsDone = true};
			m_Into = id;
		};
		MenuHeading("Parameters");
		if (graph.Parameters.empty())
			ImGui::TextDisabled("There are none yet");
		for (const GraphParameter& parameter : graph.Parameters)
			if (MenuItem(parameter.Name.c_str(), Icon::None,
					parameter.Kind == ParameterKind::Number   ? "number"
					: parameter.Kind == ParameterKind::Switch ? "switch"
															  : "trigger"))
				put(parameter.Name);
		if (look.IsCondition && MenuItem("time", Icon::None, "seconds in this state"))
			put("time");
		ImGui::Separator();
		const auto words = [&](const char* title, std::initializer_list<const char*> all)
		{
			if (!BeginMenu(title))
				return;
			for (const char* word : all)
				if (MenuItem(word))
					put(word);
			EndMenu();
		};
		words("Compare", {">", ">=", "<", "<=", "==", "!="});
		words("Join", {"and", "or", "not"});
		words("Work Out", {"+", "-", "*", "/", "min(", "max(", "clamp(", "lerp(", "abs(", "round(", "sin("});
		EndPopupMenu();
	}
	ImGui::PopID();
	return edit;
}

} // namespace Engine::Editor::Ui
