// A node on the canvas of the Shader Editor, with the fields in it. All of this is drawn as large as the canvas is
// zoomed.
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/ShaderEditor/ShaderPanel.h"
#include "Engine/Math/Color.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr ImU32 s_Quiet = IM_COL32(255, 255, 255, 110);

void DrawIconIn(ImDrawList* list, Icon icon, ImVec2 low, ImVec2 high, float size, ImU32 color)
{
	DrawIcon(
		list, icon, {std::floor((low.x + high.x - size) / 2), std::floor((low.y + high.y - size) / 2)}, size, color);
}

void DrawWell(ImDrawList* list, ImVec2 low, ImVec2 high, bool isHovered)
{
	list->AddRectFilled(low, high, isHovered ? s_Colors.WellHot : s_Colors.Well, Pixels(3));
	list->AddRect(low, high, isHovered ? s_Colors.EdgeHot : s_Colors.Edge, Pixels(3));
}

ImU32 ToScreen(vec3 color)
{
	const vec3 shown = ToSrgb(glm::clamp(color, vec3(0), vec3(1)));
	return ImGui::ColorConvertFloat4ToU32({shown.r, shown.g, shown.b, 1});
}

// As the shader has it between two stops.
vec4 ColorAt(const ShaderNode& node, float at)
{
	const ShaderStop *before = nullptr, *after = nullptr;
	for (const ShaderStop& stop : node.Stops)
	{
		if (stop.At <= at && (!before || stop.At >= before->At))
			before = &stop;
		if (stop.At > at && (!after || stop.At < after->At))
			after = &stop;
	}
	if (!before || !after)
		return (before ? before : after)->Color;
	const std::string& how = ChosenOf(node, 0);
	float share = (at - before->At) / std::max(after->At - before->At, 1e-5f);
	if (how == "Eased")
		share = share * share * (3 - 2 * share);
	return how == "Constant" ? before->Color : glm::mix(before->Color, after->Color, share);
}

} // namespace

void ShaderPanel::Note(const ShaderNode& node, std::string_view what, const Edit& edit)
{
	if (!edit)
		return;
	m_Changed = std::format("Change {}: {}", TitleOf(node), what);
	m_IsChangeDone |= edit.IsDone || edit.IsTakenBack;
}

void ShaderPanel::DrawNode(size_t index)
{
	ShaderNode& node = m_Desk.Graph.Nodes[index];
	const ShaderNodeInfo& info = InfoOf(node.Kind);
	const NodeShape& shape = m_Shapes[index];
	const float unit = m_Paper.Unit;
	const auto whole = [](ImVec2 at) { return ImVec2(std::floor(at.x + 0.5f), std::floor(at.y + 0.5f)); };
	const ImVec2 low = whole(m_Paper.ToScreen(node.Position.x, node.Position.y)),
				 high = whole(m_Paper.ToScreen(node.Position.x + shape.Size.x, node.Position.y + shape.Size.y));
	if (high.x + 8 * unit < m_Paper.Low.x || low.x - 8 * unit > m_Paper.High.x || high.y < m_Paper.Low.y ||
		low.y > m_Paper.High.y)
		return;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const bool isPicked = m_Desk.Now().IsPicked(node.Id),
			   isWrong = std::ranges::any_of(
				   m_Report.Problems, [&](const ShaderProblem& problem) { return problem.Node == node.Id; });
	const float title = s_NodeTitleHeight * unit;
	ImGui::PushID(int(node.Id));
	ImGui::BeginDisabled(!m_Workspace.IsEditing());

	DrawNodePlate(list, low, high, title, unit, ColorOf(info.Family), node.IsFolded);
	const float right = DrawTitle(node, low, high, isWrong);
	for (const NodeRow& row : shape.Rows)
	{
		RowPlace place{.Left = low.x + s_NodePadding * unit,
			.Width = high.x - low.x - 2 * s_NodePadding * unit,
			.Top = low.y + row.Y * unit,
			.Height = row.Height * unit,
			.FieldTop = 0};
		place.FieldTop = std::floor(place.Top + (place.Height - FieldHeight()) / 2);
		if (row.Is == NodeRow::What::Picture)
			DrawPicture(
				node.Id, {low.x + 4 * unit, place.Top + 2 * unit}, {high.x - 4 * unit, place.Top + place.Height});
		else
			DrawRow(node, row, place);
	}
	ImGui::EndDisabled();
	const float rounding = s_NodeRounding * unit;
	if (node.IsMuted)
	{
		list->AddRectFilled(low, high, Fade(s_CanvasGround, 0.55f), rounding);
		DrawIconIn(list, Icon::Ban, {right - 18 * unit, low.y}, {right, low.y + title}, 14 * unit, s_Colors.Bright);
	}
	const ImU32 edge = isWrong                          ? s_Colors.Bad
					   : !isPicked                      ? IM_COL32(8, 8, 9, 200)
					   : m_Desk.Now().Active == node.Id ? s_Colors.Bright
														: s_Colors.AccentHot;
	list->AddRect(low, high, edge, rounding, isPicked || isWrong ? std::max(1.5f, 1.8f * unit) : 1.0f);
	DrawSockets(node, shape, low, high);
	ImGui::PopID();
}

float ShaderPanel::DrawTitle(ShaderNode& node, ImVec2 low, ImVec2 high, bool isWrong)
{
	const ShaderNodeInfo& info = InfoOf(node.Kind);
	const std::string name(TitleOf(node));
	const float unit = m_Paper.Unit, title = s_NodeTitleHeight * unit;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImGuiID id = ImGui::GetID("node");
	ImGui::ItemAdd(ImRect(low, {high.x, low.y + title}), id, nullptr, ImGuiItemFlags_NoNav);
	NameItem(id, ("node " + name).c_str());
	float right = high.x - 6 * unit;

	const ImVec2 fold{low.x + 3 * unit, low.y + 3 * unit};
	ImGui::SetCursorScreenPos(fold);
	if (ImGui::InvisibleButton("fold", {20 * unit, 20 * unit}))
	{
		node.IsFolded = !node.IsFolded;
		m_Changed = node.IsFolded ? "Fold node" : "Unfold node";
		m_IsChangeDone = true;
	}
	NameItem(ImGui::GetItemID(), ("fold " + name).c_str());
	DrawIconIn(list, node.IsFolded ? Icon::Right : Icon::Down, fold, {fold.x + 20 * unit, fold.y + 20 * unit},
		11 * unit, ImGui::IsItemHovered() ? s_Colors.Bright : Fade(s_Colors.Bright, 0.65f));
	if (!info.Outputs.empty() && !node.IsFolded && !info.HasImage)
	{
		const ImVec2 at{high.x - 24 * unit, fold.y};
		ImGui::SetCursorScreenPos(at);
		if (ImGui::InvisibleButton("picture", {20 * unit, 20 * unit}))
		{
			node.HasPicture = !node.HasPicture;
			m_Changed = node.HasPicture ? "Show the picture of a node" : "Hide the picture of a node";
			m_IsChangeDone = true;
		}
		NameItem(ImGui::GetItemID(), ("picture " + name).c_str());
		DrawIconIn(list, node.HasPicture ? Icon::Eye : Icon::EyeOff, at, {at.x + 20 * unit, at.y + 20 * unit},
			14 * unit, node.HasPicture || ImGui::IsItemHovered() ? s_Colors.Bright : s_Quiet);
		Hint(node.HasPicture ? "Hide what comes out of it" : "Show what comes out of it");
		right = at.x - 2 * unit;
	}
	if (isWrong)
	{
		DrawIconIn(list, Icon::Error, {right - 18 * unit, low.y}, {right, low.y + title}, 14 * unit, s_Colors.Bright);
		right -= 20 * unit;
	}
	PushFace(Face::Strong);
	TextIn(list, {low.x + 24 * unit, low.y}, {right, low.y + title}, name, s_Colors.Bright);
	PopFace();
	return right;
}

void ShaderPanel::DrawRow(ShaderNode& node, const NodeRow& row, const RowPlace& place)
{
	const ShaderNodeInfo& info = InfoOf(node.Kind);
	const float unit = m_Paper.Unit;
	ImDrawList* list = ImGui::GetWindowDrawList();
	ImGui::PushID(static_cast<int>(row.Is) * 100 + static_cast<int>(row.Index));
	switch (row.Is)
	{
	case NodeRow::What::Output:
		TextIn(list, {place.Left, place.Top}, {place.Left + place.Width, place.Top + place.Height},
			info.Outputs[row.Index].Title, s_Colors.Text, 1);
		break;
	case NodeRow::What::Input:
		DrawInput(node, row, place);
		break;
	case NodeRow::What::Choice:
		DrawChoice(node, row.Index, place);
		break;
	case NodeRow::What::Switch:
		DrawSwitch(node, row.Index, place);
		break;
	case NodeRow::What::Image:
	{
		ImGui::SetCursorScreenPos({place.Left, place.Top + 2 * unit});
		DrawImageButton(node, place.Width);
		const ImVec2 low{place.Left, place.Top + 30 * unit}, high{place.Left + place.Width, low.y + 110 * unit};
		if (node.Image)
		{
			list->AddRectFilled(low, high, s_Colors.Well, Pixels(3));
			const float side = high.y - low.y, x = std::floor((low.x + high.x - side) / 2);
			DrawPicture(node.Id, {x, low.y}, {x + side, high.y});
		}
		else
		{
			list->AddRectFilled(low, high, s_Colors.Well, Pixels(3));
			DrawIconIn(list, Icon::Texture, low, high, 26 * unit, s_Colors.Faint);
		}
		break;
	}
	case NodeRow::What::Ramp:
		DrawRamp(node, {place.Left, place.Top + 3 * unit}, place.Width);
		break;
	case NodeRow::What::Code:
		DrawCode(node, place);
		break;
	case NodeRow::What::Group:
	{
		const std::string& group = info.Groups[row.Index];
		const bool isOpen = std::ranges::find(node.OpenGroups, group) != node.OpenGroups.end();
		const float left = place.Left - (s_NodePadding - 1) * unit,
					right = place.Left + place.Width + (s_NodePadding - 1) * unit;
		ImGui::SetCursorScreenPos({left, place.Top});
		if (ImGui::InvisibleButton("group", {right - left, place.Height}))
		{
			if (isOpen)
				std::erase(node.OpenGroups, group);
			else
				node.OpenGroups.push_back(group);
			m_Changed = isOpen ? "Fold a group" : "Unfold a group";
			m_IsChangeDone = true;
		}
		NameItem(ImGui::GetItemID(), std::format("{}.{}", TitleOf(node), group).c_str());
		const bool isHovered = ImGui::IsItemHovered();
		list->AddRectFilled({left, place.Top}, {right, place.Top + 1}, IM_COL32(0, 0, 0, 90));
		if (isHovered)
			list->AddRectFilled({left, place.Top + 1}, {right, place.Top + place.Height}, s_Colors.Hover);
		DrawIcon(list, isOpen ? Icon::Down : Icon::Right,
			{place.Left - 2 * unit, std::floor(place.Top + (place.Height - 10 * unit) / 2)}, 10 * unit, s_Colors.Dim);
		TextIn(list, {place.Left + 13 * unit, place.Top}, {place.Left + place.Width, place.Top + place.Height}, group,
			isHovered ? s_Colors.Bright : s_Colors.Text);
		break;
	}
	case NodeRow::What::Picture:
		break;
	}
	ImGui::PopID();
}

void ShaderPanel::DrawInput(ShaderNode& node, const NodeRow& row, const RowPlace& place)
{
	using FieldLook = ShaderSocket::FieldLook;
	const ShaderSocket& socket = InfoOf(node.Kind).Inputs[row.Index];
	const float unit = m_Paper.Unit, right = place.Left + place.Width;
	ImDrawList* list = ImGui::GetWindowDrawList();
	if (row.HasWire || socket.Field == FieldLook::None)
	{
		const ImVec2 low{place.Left, place.Top}, high{right, place.Top + place.Height};
		TextIn(list, low, high, socket.Title, s_Colors.Text);
		if (!row.HasWire && socket.Otherwise != ShaderSocket::Source::Nothing)
			TextIn(list, low, high, socket.Otherwise == ShaderSocket::Source::Uv ? "The mesh's UV" : "The surface's",
				s_Colors.Faint, 1);
		return;
	}
	vec3 value = InputOf(node, row.Index);
	const std::string id = std::format("##{}.{}", TitleOf(node), socket.Name);
	const auto set = [&](const Edit& edit)
	{
		if (edit.IsChanged || edit.IsTakenBack)
			node.Values.Set(socket.Name, ValueToJson(socket, value));
		Note(node, socket.Title, edit);
	};
	NumberLook look{.Step = socket.Step, .HasBar = socket.Field == FieldLook::Share, .Unit = socket.Unit};
	if (socket.HasLimits())
	{
		look.Low = socket.Min;
		look.High = socket.Max;
	}
	if (socket.Field == FieldLook::Vector)
	{
		TextIn(list, {place.Left, place.Top}, {right, place.Top + 23 * unit}, socket.Title, s_Colors.Text);
		const float gap = 3 * unit, each = std::floor((place.Width - 2 * gap) / 3);
		look.Unit = "";
		for (int i = 0; i < 3; i++)
		{
			look.Axis = s_Colors.Axis(i);
			double part = double(value[i]);
			ImGui::SetCursorScreenPos({place.Left + float(i) * (each + gap), std::floor(place.Top + 23 * unit)});
			const Edit edit = NumberField(std::format("{}.{}", id, "XYZ"[i]).c_str(), part, look, each);
			value[i] = float(part);
			set(edit);
		}
		return;
	}
	const float half = std::floor(place.Width * 0.48f);
	TextIn(list, {place.Left, place.FieldTop}, {right - half - Pixels(4), place.FieldTop + FieldHeight()}, socket.Title,
		s_Colors.Text);
	ImGui::SetCursorScreenPos({right - half, place.FieldTop});
	if (socket.Field == FieldLook::Color)
	{
		vec4 color(value, 1);
		const Edit edit = ColorField(id.c_str(), color, false, half);
		value = vec3(color);
		set(edit);
		return;
	}
	double number = double(value.x);
	const Edit edit = NumberField(id.c_str(), number, look, half);
	value.x = float(number);
	set(edit);
	Hint(socket.Note);
}

void ShaderPanel::DrawChoice(const ShaderNode& node, size_t index, const RowPlace& place)
{
	const ShaderChoice& choice = InfoOf(node.Kind).Choices[index];
	const float height = FieldHeight(), arrow = 9 * m_Paper.Unit, right = place.Left + place.Width;
	const ImVec2 low{place.Left, place.FieldTop}, high{right, place.FieldTop + height};
	ImGui::SetCursorScreenPos(low);
	const bool isPressed = ImGui::InvisibleButton("choice", {place.Width, height}), isHovered = ImGui::IsItemHovered();
	NameItem(ImGui::GetItemID(), std::format("{}.{}", TitleOf(node), choice.Name).c_str());
	ImDrawList* list = ImGui::GetWindowDrawList();
	DrawWell(list, low, high, isHovered);
	const size_t chosen =
		static_cast<size_t>(std::ranges::find(choice.Names, ChosenOf(node, index)) - choice.Names.begin());
	const std::string& now = choice.Titles[std::min(chosen, choice.Titles.size() - 1)];
	const float from = std::max(low.x + Pixels(8), right - arrow - Pixels(11) - TextWidth(now));
	TextIn(list, {low.x + Pixels(8), low.y}, {from - Pixels(5), high.y}, choice.Title, s_Colors.Dim);
	TextIn(list, {from, low.y}, {right - arrow - Pixels(9), high.y}, now, isHovered ? s_Colors.Bright : s_Colors.Text);
	DrawIcon(
		list, Icon::Down, {right - arrow - Pixels(6), std::floor(low.y + (height - arrow) / 2)}, arrow, s_Colors.Dim);
	if (!isPressed)
		return;
	m_MenuNode = node.Id;
	m_MenuChoice = index;
	Open(Menu::Choices, {low.x, high.y + 2});
}

void ShaderPanel::DrawSwitch(ShaderNode& node, size_t which, const RowPlace& place)
{
	const ShaderSwitch& one = InfoOf(node.Kind).Switches[which];
	bool isOn = IsSwitchedOn(node, which);
	const float height = FieldHeight();
	ImGui::SetCursorScreenPos({place.Left, place.FieldTop});
	bool isPressed = CheckBox(std::format("##{}.{}", TitleOf(node), one.Name).c_str(), isOn);
	ImGui::SetCursorScreenPos({place.Left + Pixels(24), place.FieldTop});
	if (ImGui::InvisibleButton("words", {std::max(4.0f, place.Width - Pixels(24)), height}))
	{
		isOn = !isOn;
		isPressed = true;
	}
	TextIn(ImGui::GetWindowDrawList(), {place.Left + Pixels(25), place.FieldTop},
		{place.Left + place.Width, place.FieldTop + height}, one.Title,
		ImGui::IsItemHovered() ? s_Colors.Bright : s_Colors.Text);
	if (!isPressed)
		return;
	node.Values.Set(one.Name, isOn);
	Note(node, one.Title, {.IsChanged = true, .IsDone = true});
}

void ShaderPanel::DrawCode(const ShaderNode& node, const RowPlace& place)
{
	const float unit = m_Paper.Unit;
	const ImVec2 low{place.Left, place.Top + 2 * unit},
		high{place.Left + place.Width, place.Top + place.Height - 4 * unit};
	ImGui::SetCursorScreenPos(low);
	const bool isPressed = ImGui::InvisibleButton("code", {high.x - low.x, high.y - low.y}),
			   isHovered = ImGui::IsItemHovered();
	NameItem(ImGui::GetItemID(), std::format("{}.Code", TitleOf(node)).c_str());
	Hint("Click to change the code");
	ImDrawList* list = ImGui::GetWindowDrawList();
	DrawWell(list, low, high, isHovered);
	list->PushClipRect({low.x + Pixels(6), low.y + Pixels(4)}, {high.x - Pixels(4), high.y - Pixels(3)}, true);
	list->AddText({low.x + Pixels(6), low.y + Pixels(4)}, isHovered ? s_Colors.Bright : s_Colors.Text, node.Code.data(),
		node.Code.data() + node.Code.size());
	list->PopClipRect();
	if (!isPressed)
		return;
	m_MenuNode = node.Id;
	Open(Menu::Code, {low.x, high.y + 2});
}

void ShaderPanel::DrawImageButton(ShaderNode& node, float width)
{
	const ImVec2 low = ImGui::GetCursorScreenPos(), high{low.x + width, low.y + FieldHeight()};
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	const AssetEntry* now = assets.Find(node.Image);
	const bool isPressed = ImGui::InvisibleButton("image", {width, FieldHeight()}), isHovered = ImGui::IsItemHovered();
	NameItem(ImGui::GetItemID(), std::format("{}.Image", TitleOf(node)).c_str());
	Hint(!node.Image         ? "Choose a texture"
		 : !now              ? "It is missing"
		 : now->Path.empty() ? "The engine brings it"
							 : now->Path);
	if (ImGui::BeginDragDropTarget())
	{
		const ImGuiPayload* payload = ImGui::GetDragDropPayload();
		const AssetEntry* dragged = payload && payload->IsDataType(s_AssetPayload)
										? assets.Find(*static_cast<const AssetId*>(payload->Data))
										: nullptr;
		if (dragged && dragged->Kind == "Texture" && ImGui::AcceptDragDropPayload(s_AssetPayload))
		{
			node.Image = dragged->Id;
			m_Changed = "Choose a texture";
			m_IsChangeDone = true;
		}
		ImGui::EndDragDropTarget();
	}
	ImDrawList* list = ImGui::GetWindowDrawList();
	DrawWell(list, low, high, isHovered);
	const float glyph = Pixels(14), arrow = Pixels(9);
	DrawIcon(list, Icon::Texture, {low.x + Pixels(5), std::floor((low.y + high.y - glyph) / 2)}, glyph,
		node.Image && !now ? s_Colors.Bad : s_Colors.Dim);
	TextIn(list, {low.x + Pixels(24), low.y}, {high.x - Pixels(20), high.y},
		!node.Image ? "None"
		: now       ? now->Name
					: "Missing",
		!node.Image ? s_Colors.Dim
		: isHovered ? s_Colors.Bright
					: s_Colors.Text);
	DrawIcon(list, Icon::Down, {high.x - Pixels(15), std::floor((low.y + high.y - arrow) / 2)}, arrow, s_Colors.Dim);
	if (!isPressed)
		return;
	m_MenuNode = node.Id;
	Open(Menu::Images, {low.x, high.y + 2});
}

void ShaderPanel::DrawPicture(uint32_t node, ImVec2 low, ImVec2 high)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	m_Pictures.WishNode(node);
	list->AddRectFilled(low, high, s_Colors.Well, Pixels(3));
	if (const std::optional<ShaderPictures::Cut> cut = m_Pictures.OfNode(node))
		list->AddImageRounded(cut->Texture, low, high, cut->Low, cut->High, IM_COL32_WHITE, Pixels(3));
	else
		DrawIconIn(
			list, m_Pictures.HasFailed(node) ? Icon::Error : Icon::Clock, low, high, 20 * m_Paper.Unit, s_Colors.Faint);
}

void ShaderPanel::DrawRamp(ShaderNode& node, ImVec2 at, float width)
{
	if (node.Stops.empty())
		return;
	ImDrawList* list = ImGui::GetWindowDrawList();
	const std::string name(TitleOf(node));
	size_t& chosen = m_StopOf[node.Id];
	chosen = std::min(chosen, node.Stops.size() - 1);
	const float height = Pixels(22), mark = Pixels(5);
	const int parts = std::max(8, int(width / Pixels(2)));
	const auto edge = [&](int i) { return std::floor(at.x + width * float(i) / float(parts)); };
	for (int i = 0; i < parts; i++)
		list->AddRectFilled({edge(i), at.y}, {edge(i + 1), at.y + height},
			ToScreen(vec3(ColorAt(node, (float(i) + 0.5f) / float(parts)))));
	list->AddRect(at, {at.x + width, at.y + height}, s_Colors.Edge, Pixels(2));

	constexpr const char *moves = "Place", *adds = "Another colour", *colors = "Colour";
	const auto change = [&](const char* what, bool isDone) { Note(node, what, {.IsChanged = true, .IsDone = isDone}); };
	const auto add = [&](float place)
	{
		node.Stops.push_back({place, ColorAt(node, place)});
		chosen = node.Stops.size() - 1;
		change(adds, true);
	};
	ImGui::SetCursorScreenPos(at);
	ImGui::InvisibleButton("ramp", {width, height + 2 * mark + Pixels(3)});
	NameItem(ImGui::GetItemID(), (name + ".Stops").c_str());
	const float place = std::clamp((ImGui::GetIO().MousePos.x - at.x) / width, 0.0f, 1.0f);
	if (ImGui::IsItemActivated())
		for (size_t i = 0; i < node.Stops.size(); i++)
			if (std::abs(node.Stops[i].At - place) < std::abs(node.Stops[chosen].At - place))
				chosen = i;
	if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0) && node.Stops.size() < ShaderGraph::s_MostStops)
		add(place);
	else if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, Pixels(2)))
	{
		node.Stops[chosen].At = std::round(place * 1000) / 1000;
		change(moves, false);
	}
	else if (ImGui::IsItemDeactivated() && ImGui::GetMouseDragDelta(0, 0).x != 0)
		change(moves, true);

	for (size_t i = 0; i < node.Stops.size(); i++)
	{
		const ShaderStop& stop = node.Stops[i];
		const float x = at.x + width * stop.At, y = at.y + height;
		const ImU32 color = i == chosen ? s_Colors.Bright : s_Colors.EdgeHot;
		list->AddLine({x, at.y}, {x, y}, i == chosen ? s_Colors.Bright : IM_COL32(0, 0, 0, 160));
		list->AddTriangleFilled({x, y - Pixels(2)}, {x - mark - 1, y + mark}, {x + mark + 1, y + mark}, color);
		list->AddRectFilled({x - mark, y + mark}, {x + mark, y + 2 * mark + Pixels(1)}, ToScreen(vec3(stop.Color)));
		list->AddRect({x - mark - 1, y + mark}, {x + mark + 1, y + 2 * mark + Pixels(2)}, color);
	}

	// Below it the chosen one: another beside it, away with it, where it is, its colour.
	const float y = std::floor(at.y + height + 2 * mark + Pixels(7)), each = Pixels(22), gap = Pixels(3),
				rest = width - 2 * each - 3 * gap, half = std::floor(rest / 2);
	ImGui::SetCursorScreenPos({at.x, y});
	if (Button("##add stop", Icon::Plus,
			{.IsEnabled = node.Stops.size() < ShaderGraph::s_MostStops, .Width = each, .IconSize = 12}, adds))
	{
		// Between it and the next one, or else the one before it.
		const float from = node.Stops[chosen].At;
		float to = -1;
		for (const ShaderStop& stop : node.Stops)
			if (stop.At > from && (to < 0 || stop.At < to))
				to = stop.At;
		if (to < 0)
			for (const ShaderStop& stop : node.Stops)
				if (stop.At < from)
					to = std::max(to, stop.At);
		add(to < 0 ? 0.5f : (from + to) / 2);
	}
	ImGui::SetCursorScreenPos({at.x + each + gap, y});
	if (Button("##remove stop", Icon::Minus, {.IsEnabled = node.Stops.size() > 1, .Width = each, .IconSize = 12},
			"Take this colour away"))
	{
		node.Stops.erase(node.Stops.begin() + static_cast<std::ptrdiff_t>(chosen));
		chosen = chosen > 0 ? chosen - 1 : 0;
		change("Take a colour away", true);
	}
	ShaderStop& stop = node.Stops[chosen];
	double where = double(stop.At);
	ImGui::SetCursorScreenPos({at.x + 2 * (each + gap), y});
	if (const Edit edit = NumberField(("##" + name + ".Place").c_str(), where, {.Low = 0, .High = 1}, half))
	{
		stop.At = float(where);
		Note(node, moves, edit);
	}
	ImGui::SetCursorScreenPos({at.x + 2 * (each + gap) + half + gap, y});
	if (const Edit edit = ColorField(("##" + name + ".Color").c_str(), stop.Color, true, rest - half))
		Note(node, colors, edit);
}

void ShaderPanel::DrawSockets(const ShaderNode& node, const NodeShape& shape, ImVec2 low, ImVec2 high)
{
	const ShaderNodeInfo& info = InfoOf(node.Kind);
	const float unit = m_Paper.Unit, radius = std::max(2.5f, 5 * unit);
	ImDrawList* list = ImGui::GetWindowDrawList();
	const NodeEnd aimed = m_Act == Act::Wire ? EndAt(ImGui::GetIO().MousePos) : m_Over;
	if (node.IsFolded)
	{
		const float y = low.y + s_NodeTitleHeight * unit / 2;
		for (const ShaderWire& wire : m_Desk.Graph.Wires)
		{
			if (wire.To == node.Id)
				DrawSocket(
					list, {low.x, y}, radius, unit, ColorOf(info.Inputs[*info.FindInput(wire.Input)].Sort), false);
			if (wire.From == node.Id)
				DrawSocket(
					list, {high.x, y}, radius, unit, ColorOf(info.Outputs[*info.FindOutput(wire.Output)].Sort), false);
		}
	}
	for (const NodeRow& row : shape.Rows)
	{
		const bool isOutput = row.Is == NodeRow::What::Output;
		if (!isOutput && (row.Is != NodeRow::What::Input || !info.Inputs[row.Index].HasPin))
			continue;
		const NodeEnd end{node.Id, row.Index, isOutput};
		const ShaderSocket& socket = m_Desk.SocketOf(end);
		const ImVec2 at = PlaceOf(end);
		DrawSocket(list, at, radius, unit, ColorOf(socket.Sort), aimed == end);
		const std::string name =
			std::format("{} {}.{}", isOutput ? "out" : "in", TitleOf(node), socket.Name); // For who looks for it.
		const ImGuiID id = ImGui::GetID(name.c_str());
		ImGui::ItemAdd(
			ImRect({at.x - radius, at.y - radius}, {at.x + radius, at.y + radius}), id, nullptr, ImGuiItemFlags_NoNav);
		NameItem(id, name.c_str());
	}
}

} // namespace Engine::Editor::Ui
