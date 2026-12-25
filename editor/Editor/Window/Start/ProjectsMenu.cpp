#include "Editor/Window/Start/ProjectsMenu.h"

#include "Editor/Desktop.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Start/SplashMotion.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"

#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr ImU32 s_Ink = IM_COL32(0x0A, 0x17, 0x30, 255);
constexpr ImU32 s_Accent = IM_COL32(0x4F, 0xE3, 0xF7, 255), s_AccentHot = IM_COL32(0x8A, 0xEE, 0xFB, 255);
constexpr ImU32 s_Ground = IM_COL32(0x24, 0x24, 0x24, 255), s_BarGround = IM_COL32(0x1B, 0x1B, 0x1B, 255);
constexpr ImU32 s_BarLine = IM_COL32(0x3F, 0x3F, 0x3F, 255);
constexpr ImU32 s_Card = IM_COL32(0x33, 0x33, 0x33, 255), s_CardHot = IM_COL32(0x3C, 0x3C, 0x3C, 255),
				s_CardPicked = IM_COL32(0x47, 0x47, 0x47, 255);
constexpr ImU32 s_Other = IM_COL32(0x36, 0x36, 0x36, 255), s_OtherHot = IM_COL32(0x45, 0x45, 0x45, 255),
				s_OtherEdge = IM_COL32(0x6E, 0x6E, 0x6E, 255);
constexpr ImU32 s_FieldEdge = IM_COL32(0x7A, 0x7A, 0x7A, 255);
constexpr ImU32 s_Text = IM_COL32(0xF0, 0xF0, 0xF0, 255), s_Second = IM_COL32(0xC4, 0xC4, 0xC4, 255);
constexpr ImU32 s_NoPicture = IM_COL32(0x2A, 0x2A, 0x2A, 255);

// Dear ImGui measures a font from its highest to its lowest line, which is so much more than the square of a letter.
constexpr float s_InterHeight = 1.2102f;

constexpr float s_Left = 312, s_Right = 1248;
constexpr size_t s_InRow = 5;
constexpr float s_CardWidth = 174.4f, s_CardHeight = 197, s_CardStep = s_CardWidth + 16, s_CardTop = 80;
constexpr float s_StarterWidth = 460, s_StarterHeight = 186, s_StarterTop = 349, s_StarterPicture = 248;
constexpr float s_MoveStrip = 26; // The upper edge, by which its window is moved, above everything else.

struct StarterLook
{
	ProjectStart Start;
	const char* Name;
	std::array<const char*, 3> Lines;
};
constexpr std::array<StarterLook, 2> s_Starters{{
	{ProjectStart::Flat, "2D scene", {"Blank, with a camera", "that looks straight on.", ""}},
	{ProjectStart::PlayArea, "3D play area", {"Stairs, ramps, boxes", "and gaps to try", "things out."}},
}};

} // namespace

// --- measures ---

ImVec2 ProjectsMenu::At(float x, float y) const
{
	return {std::floor(m_Origin.x + x * m_Scale + 0.5f), std::floor(m_Origin.y + y * m_Scale + 0.5f)};
}

float ProjectsMenu::Long(float points) const
{
	return std::max(1.0f, std::floor(points * m_Scale + 0.5f));
}

void ProjectsMenu::Push(const Style& style) const
{
	PushFace(style.Lettering, style.Size * s_InterHeight * m_Scale / ThemeScale());
}

void ProjectsMenu::Write(float x, float y, float width, std::string_view text, const Style& style) const
{
	Push(style);
	TextIn(m_List, At(x, y), At(x + width, y + style.Line), text, style.Color, style.Alignment);
	PopFace();
}

// --- parts ---

bool ProjectsMenu::Press(const char* label, Icon icon, float x, float y, float width, float height, ButtonKind kind)
{
	const ImVec2 low = At(x, y), high = At(x + width, y + height);
	ImGui::SetCursorScreenPos(low);
	const bool isPressed = ImGui::InvisibleButton(label, {high.x - low.x, high.y - low.y});
	NameItem(ImGui::GetItemID(), label);
	const bool isHot = ImGui::IsItemHovered();
	const float round = Long(kind == ButtonKind::Bare ? 4.0f : 6.0f);
	if (kind == ButtonKind::Main)
		m_List->AddRectFilled(low, high, isHot ? s_AccentHot : s_Accent, round);
	else if (kind == ButtonKind::Other || isHot)
		m_List->AddRectFilled(low, high, isHot ? s_OtherHot : s_Other, round);
	if (kind == ButtonKind::Other)
		m_List->AddRect(low, high, s_OtherEdge, round, Long(1));
	const ImU32 color = kind == ButtonKind::Main ? s_Ink : kind == ButtonKind::Bare && !isHot ? s_Second : s_Text;
	if (icon != Icon::None)
	{
		const float size = Long(kind == ButtonKind::Bare ? 14.0f : 20.0f);
		DrawIcon(m_List, icon, {std::floor((low.x + high.x - size) / 2), std::floor((low.y + high.y - size) / 2)}, size,
			color);
	}
	else
	{
		Push({.Lettering = Face::Strong});
		TextIn(m_List, low, high, label, color, 0.5f);
		PopFace();
	}
	return isPressed;
}

bool ProjectsMenu::Type(const char* label, std::string& text, float x, float y, float width)
{
	Push({});
	const float height = Long(44);
	ImGui::SetCursorScreenPos(At(x, y));
	ImGui::SetNextItemWidth(At(x + width, y).x - At(x, y).x);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(Long(14), std::floor((height - ImGui::GetFontSize()) / 2)));
	ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, Long(6));
	for (const ImGuiCol color : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive})
		ImGui::PushStyleColor(color, s_Ground);
	ImGui::PushStyleColor(ImGuiCol_Border, s_FieldEdge);
	ImGui::PushStyleColor(ImGuiCol_Text, s_Text);
	const bool isEntered = ImGui::InputText(std::format("##{}", label).c_str(), &text,
		ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
	if (ImGui::IsItemEdited())
		m_Problem.clear();
	ImGui::PopStyleColor(5);
	ImGui::PopStyleVar(2);
	PopFace();
	return isEntered;
}

void ProjectsMenu::DrawPicture(const std::filesystem::path& file, float x, float y, float width, float height, vec2 cut,
	ImDrawFlags corners, Icon instead) const
{
	const ImVec2 low = At(x, y), high = At(x + width, y + height);
	const float round = corners == ImDrawFlags_RoundNone ? 0 : Long(6);
	// Of exactly this size, so that it is as sharp as it can be.
	const ImTextureID picture =
		m_Around.Pictures ? m_Around.Pictures->Find(file, uvec2(high.x - low.x, high.y - low.y), cut) : ImTextureID(0);
	if (picture)
	{
		m_List->AddImageRounded(picture, low, high, {0, 0}, {1, 1}, IM_COL32_WHITE, round, corners);
		return;
	}
	if (instead == Icon::None)
		return;
	m_List->AddRectFilled(low, high, s_NoPicture, round, corners);
	const float size = Long(44);
	DrawIcon(m_List, instead, {std::floor((low.x + high.x - size) / 2), std::floor((low.y + high.y - size) / 2)}, size,
		instead == Icon::Warning ? s_Colors.Warning : s_OtherEdge);
}

void ProjectsMenu::DrawGround(float x, float y, float width, float height, bool isPicked, bool isHovered) const
{
	const ImVec2 low = At(x, y), high = At(x + width, y + height);
	m_List->AddRectFilled(low, high, isPicked ? s_CardPicked : isHovered ? s_CardHot : s_Card, Long(6));
}

void ProjectsMenu::DrawOutline(float x, float y, float width, float height) const
{
	const ImVec2 low = At(x, y), high = At(x + width, y + height);
	const float thick = Long(2), out = thick / 2;
	m_List->AddRect({low.x - out, low.y - out}, {high.x + out, high.y + out}, s_Accent, Long(6) + out, thick);
}

// --- the strip at the left ---

void ProjectsMenu::DrawGlass() const
{
	m_List->AddRectFilled(At(0, 0), At(280, s_ProjectsMenuSize.y), IM_COL32(0xA9, 0xB2, 0xB8, 255));
	DrawPicture(m_Around.ProgramPictures / "Glass.jpg", 0, 0, 280, s_ProjectsMenuSize.y, {0.5f, 1},
		ImDrawFlags_RoundNone, Icon::None);
	const auto fog = [](float opacity) { return IM_COL32(224, 232, 237, int(opacity * 255 + 0.5f)); };
	m_List->AddRectFilledMultiColor(At(0, 0), At(280, 266), fog(0.55f), fog(0.55f), fog(0.5f), fog(0.5f));
	m_List->AddRectFilledMultiColor(At(0, 266), At(280, 380), fog(0.5f), fog(0.5f), fog(0), fog(0));
	DrawPicture(
		m_Around.ProgramPictures / "Logo.png", 12, 6, 256, 256, {0.5f, 0.5f}, ImDrawFlags_RoundNone, Icon::None);
	Write(0, 246, 280, std::format("Version {}", ProductVersion),
		{.Size = 14, .Line = 20, .Color = s_Ink, .Alignment = 0.5f});
}

void ProjectsMenu::DrawWindowButtons(WindowFrame* frame)
{
	constexpr float Width = 40;
	const float right = s_ProjectsMenuSize.x;
	const auto place = [&](float left, float top, float to, float bottom)
	{
		const ImVec2 low = At(left, top), high = At(to, bottom);
		return ImVec4(low.x, low.y, high.x, high.y);
	};
	if (Press("##close menu", Icon::Close, right - Width, 0, Width, s_MoveStrip, ButtonKind::Bare))
		m_Wish = {.What = ProjectWish::Kind::Close};
	if (!frame)
		return;
	if (Press("##minimize menu", Icon::Minus, right - 2 * Width, 0, Width, s_MoveStrip, ButtonKind::Bare))
		m_Wish = {.What = ProjectWish::Kind::Minimize};
	frame->TitleHeight = Long(s_MoveStrip);
	frame->TitleHoles = {place(right - 2 * Width, 0, right, s_MoveStrip)};
	frame->TitlePlaces = {place(0, 0, 280, s_ProjectsMenuSize.y)}; // The glass has nothing to press.
}

// --- recent projects ---

const ProjectFacts& ProjectsMenu::FactsOf(const std::string& folder)
{
	const auto [found, isNew] = m_Facts.try_emplace(folder);
	if (isNew)
		found->second = ReadProjectFacts(PathFromUtf8(folder));
	return found->second;
}

void ProjectsMenu::DrawCard(size_t index, float x)
{
	const KnownProject& project = m_Around.Settings.Projects[index];
	const ProjectFacts& facts = FactsOf(project.Folder);
	const bool isPicked = !m_IsStarter && m_Picked == index;
	const ImVec2 low = At(x, s_CardTop), high = At(x + s_CardWidth, s_CardTop + s_CardHeight);
	ImGui::PushID(project.Folder.c_str());
	ImGui::SetCursorScreenPos(low);
	ImGui::InvisibleButton("project", {high.x - low.x, high.y - low.y});
	NameItem(ImGui::GetItemID(), project.Name.c_str());
	const bool isHovered = ImGui::IsItemHovered();
	const bool isAsked = ImGui::IsItemClicked(ImGuiMouseButton_Right);
	if (ImGui::IsItemActivated() || isAsked)
		Pick(index, false);
	if (isHovered && facts.IsThere && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		WishFor(project);
	if (isAsked)
		ImGui::OpenPopup("project menu");

	DrawGround(x, s_CardTop, s_CardWidth, s_CardHeight, isPicked, isHovered);
	DrawPicture(PictureOfProject(m_Around.ProjectPictures, project.Folder), x, s_CardTop, s_CardWidth, 131,
		{0.5f, 0.5f}, ImDrawFlags_RoundTop, facts.IsThere ? Icon::Cube : Icon::Warning);
	if (isPicked)
		DrawOutline(x, s_CardTop, s_CardWidth, s_CardHeight);
	const float left = x + 12, width = s_CardWidth - 24, below = s_CardTop + 165;
	Write(left, s_CardTop + 141, width, project.Name, {.Lettering = Face::Strong});
	const Style small{.Size = 14, .Line = 20, .Color = s_Second};
	if (!facts.IsThere)
		Write(left, below, width, "Not there any more", {.Size = 14, .Line = 20, .Color = s_Colors.Warning});
	else
	{
		Write(left, below, width, facts.EngineVersion, small);
		if (project.Opened > 0)
			Write(left + width / 2 - 20, below, width / 2 + 20,
				DayText(LocalTime(project.Opened), LocalTime(m_Around.Clock())),
				{.Size = 14, .Line = 20, .Color = s_Second, .Alignment = 1});
	}

	if (BeginContextMenu("project menu"))
	{
		if (MenuItem("Open", Icon::FolderOpen, nullptr, false, facts.IsThere))
			WishFor(project);
		if (m_Around.Dialogs.Reveal && MenuItem("Show in folder", Icon::Folder, nullptr, false, facts.IsThere))
			m_Around.Dialogs.Reveal(PathFromUtf8(project.Folder));
		if (MenuItem("Remove from list", Icon::Close))
			m_ToForget = index;
		EndPopupMenu();
	}
	ImGui::PopID();
}

void ProjectsMenu::DrawRecent()
{
	const size_t count = m_Around.Settings.Projects.size();
	Write(s_Left, 31, 400, "Recent projects", {.Size = 24, .Line = 30, .Lettering = Face::Strong});
	if (m_Around.Dialogs.AskForFolder &&
		Press("Open folder", Icon::None, 1123, s_MoveStrip, 125, 40, ButtonKind::Other))
		if (const auto folder = m_Around.Dialogs.AskForFolder("The project's folder"))
			m_Wish = {.What = ProjectWish::Kind::Open, .Folder = *folder};
	if (count == 0)
	{
		Write(s_Left, s_CardTop + 14, s_Right - s_Left,
			"None was opened here yet. Begin with one of those below, or open "
			"a folder that has a project in it.",
			{.Color = s_Second});
		return;
	}
	const size_t pages = (count + s_InRow - 1) / s_InRow;
	m_Page = std::min(m_Page, pages - 1);
	if (pages > 1)
	{
		if (Press("##earlier page", Icon::Left, 1027, s_MoveStrip, 40, 40, ButtonKind::Bare) && m_Page > 0)
			m_Page--;
		if (Press("##later page", Icon::Right, 1071, s_MoveStrip, 40, 40, ButtonKind::Bare) && m_Page + 1 < pages)
			m_Page++;
	}
	const size_t first = m_Page * s_InRow;
	for (size_t i = first; i < std::min(first + s_InRow, count); i++)
		DrawCard(i, s_Left + s_CardStep * float(i - first));
}

void ProjectsMenu::Forget(size_t index)
{
	std::vector<KnownProject>& projects = m_Around.Settings.Projects;
	projects.erase(projects.begin() + static_cast<std::ptrdiff_t>(index));
	if (m_IsStarter)
		return;
	if (projects.empty())
		Pick(1, true);
	else if (m_Picked > index || m_Picked == projects.size())
		Pick(m_Picked - 1, false);
}

// --- starters ---

void ProjectsMenu::DrawFlatScene(float x, float y) const
{
	// The plane as the editor shows it, with the frame of a camera. Drawn as 816 by 600, of which a little is cut off.
	const ImVec2 low = At(x, y), high = At(x + s_StarterPicture, y + s_StarterHeight);
	const float scale = (high.y - low.y) / 600, left = low.x - (816 * scale - (high.x - low.x)) / 2;
	const auto at = [&](float across, float down) { return ImVec2(left + across * scale, low.y + down * scale); };
	const auto line = [&](ImVec2 from, ImVec2 to, ImU32 color, float width)
	{
		// Thinner than a pixel is fainter.
		const float thick = width * scale;
		m_List->AddLine(from, to, Fade(color, thick), std::max(thick, 1.0f));
	};
	m_List->AddRectFilled(low, high, s_NoPicture, Long(6), ImDrawFlags_RoundLeft);
	m_List->PushClipRect(low, high, true);
	constexpr ImU32 Fine = IM_COL32(0x36, 0x36, 0x36, 255), Coarse = IM_COL32(0x47, 0x47, 0x47, 255);
	for (int i = 0; i <= 24; i++)
		line(at(float(i) * 34, 0), at(float(i) * 34, 600), i % 4 ? Fine : Coarse, i % 4 ? 1.5f : 2.0f);
	for (int i = 0; i < 17; i++)
		line(at(0, 28 + float(i) * 34), at(816, 28 + float(i) * 34), i % 4 ? Fine : Coarse, i % 4 ? 1.5f : 2.0f);
	line(at(0, 300), at(816, 300), IM_COL32(0xFF, 0x7A, 0x45, 255), 3);
	line(at(408, 0), at(408, 600), s_Accent, 3);
	constexpr ImU32 Frame = IM_COL32(0xEA, 0xF2, 0xF8, 255);
	m_List->AddRect(at(136, 147), at(680, 453), Frame, 0, std::max(3 * scale, 1.0f));
	for (const float across : {136.0f, 408.0f, 680.0f})
		for (const float down : {147.0f, 300.0f, 453.0f})
			if (across != 408 || down != 300)
			{
				m_List->AddRectFilled(at(across - 6, down - 6), at(across + 6, down + 6), s_NoPicture);
				m_List->AddRect(
					at(across - 6, down - 6), at(across + 6, down + 6), Frame, 0, std::max(3 * scale, 1.0f));
			}
	m_List->AddCircleFilled(at(408, 300), 8 * scale, Frame);
	m_List->PopClipRect();
}

void ProjectsMenu::DrawStarters()
{
	Write(s_Left, 305, 400, "New project", {.Size = 24, .Line = 30, .Lettering = Face::Strong});
	for (size_t i = 0; i < s_Starters.size(); i++)
	{
		const StarterLook& starter = s_Starters[i];
		const float x = s_Left + float(i) * (s_StarterWidth + 16);
		const ImVec2 low = At(x, s_StarterTop), high = At(x + s_StarterWidth, s_StarterTop + s_StarterHeight);
		ImGui::SetCursorScreenPos(low);
		ImGui::InvisibleButton(starter.Name, {high.x - low.x, high.y - low.y});
		NameItem(ImGui::GetItemID(), starter.Name);
		const bool isHovered = ImGui::IsItemHovered();
		if (ImGui::IsItemDeactivated() && isHovered)
		{
			Pick(i, true);
			m_WantsName = true;
		}
		const bool isPicked = m_IsStarter && m_Picked == i;
		DrawGround(x, s_StarterTop, s_StarterWidth, s_StarterHeight, isPicked, isHovered);
		if (starter.Start == ProjectStart::Flat)
			DrawFlatScene(x, s_StarterTop);
		else
			DrawPicture(m_Around.ProgramPictures / "PlayArea.jpg", x, s_StarterTop, s_StarterPicture, s_StarterHeight,
				{0.5f, 0.5f}, ImDrawFlags_RoundLeft, Icon::Cube);
		if (isPicked)
			DrawOutline(x, s_StarterTop, s_StarterWidth, s_StarterHeight);
		const float left = x + s_StarterPicture + 20, width = s_StarterWidth - s_StarterPicture - 24;
		Write(left, s_StarterTop + 18, width, starter.Name, {.Size = 20, .Line = 26, .Lettering = Face::Strong});
		for (size_t k = 0; k < starter.Lines.size(); k++)
			Write(left, s_StarterTop + 50 + 22 * float(k), width, starter.Lines[k], {.Color = s_Second});
	}
}

// --- the bar below, which belongs to what is picked ---

void ProjectsMenu::DrawBarOfRecent()
{
	const KnownProject& project = m_Around.Settings.Projects[m_Picked];
	const ProjectFacts& facts = FactsOf(project.Folder);
	const Style small{.Size = 14, .Line = 20, .Color = s_Second};
	Write(s_Left, 600, 623, project.Name, {.Size = 20, .Line = 26, .Lettering = Face::Strong});
	Write(s_Left, 626, 623, project.Folder, {.Color = s_Second});
	if (!facts.IsThere)
	{
		if (Press("Remove from list", Icon::None, 1078, 602, 170, 44, ButtonKind::Other))
			m_ToForget = m_Picked;
		Write(s_Left, 676, s_Right - s_Left, "This folder is not there any more.", {.Color = s_Colors.Warning});
		return;
	}
	if (m_Around.Dialogs.Reveal && Press("Show in folder", Icon::None, 947, 602, 149, 44, ButtonKind::Other))
		m_Around.Dialogs.Reveal(PathFromUtf8(project.Folder));
	if (Press("Open project", Icon::None, 1108, 602, 140, 44, ButtonKind::Main))
		WishFor(project);
	if (const std::string& problem = m_Problem.empty() ? facts.Problem : m_Problem; !problem.empty())
	{
		Write(s_Left, 676, s_Right - s_Left, problem, {.Color = s_Colors.Bad});
		return;
	}
	const std::optional<uint64_t> size = m_Sizes->Of(PathFromUtf8(project.Folder));
	m_IsWaiting |= !size;
	const auto orElse = [](const std::string& text, const char* other) { return text.empty() ? other : text; };
	const std::array<std::pair<const char*, std::string>, 5> shown{{
		{"Last opened",
			project.Opened > 0 ? MomentText(LocalTime(project.Opened), LocalTime(m_Around.Clock())) : "Unknown"},
		{"Engine version", orElse(facts.EngineVersion, "Unknown")},
		{"Start scene", orElse(facts.StartScene, "None")},
		{"Plugins", facts.PluginCount > 0 ? std::to_string(facts.PluginCount) : "None"},
		{"Size", size ? SizeText(*size) : "Counting..."},
	}};
	for (size_t i = 0; i < shown.size(); i++)
	{
		const float x = s_Left + s_CardStep * float(i);
		Write(x, 666, s_CardWidth, shown[i].first, small);
		Write(x, 686, s_CardWidth, shown[i].second, {});
	}
}

std::filesystem::path ProjectsMenu::NewFolder() const
{
	return PathFromUtf8(m_Location) / PathFromUtf8(m_Name);
}

void ProjectsMenu::WishForNew()
{
	m_Wish = {
		.What = ProjectWish::Kind::Create, .Folder = NewFolder(), .Name = m_Name, .Start = s_Starters[m_Picked].Start};
}

void ProjectsMenu::WishFor(const KnownProject& project)
{
	m_Wish = {.What = ProjectWish::Kind::Open, .Folder = PathFromUtf8(project.Folder)};
}

std::string ProjectsMenu::WhatIsMissing() const
{
	if (m_Name.find_first_not_of(" .") == std::string::npos)
		return "Give the project a name.";
	if (m_Name.find_first_of("/\\:*?\"<>|") != std::string::npos)
		return "The name is a folder's as well, so it cannot have / \\ : * ? \" < > or | in it.";
	if (!PathFromUtf8(m_Location).is_absolute()) // One from wherever the program was started would surprise everybody.
		return "Choose a folder for the project.";
	std::error_code code;
	if (std::filesystem::exists(NewFolder() / s_ProjectFileName, code))
		return std::format("There is a project in {} already.", PathToUtf8(NewFolder()));
	return {};
}

void ProjectsMenu::DrawBarOfStarter()
{
	const Style small{.Size = 14, .Line = 20, .Color = s_Second};
	Write(s_Left, 601, 232, "Name", small);
	Write(556, 601, 371, "Location", small);
	if (std::exchange(m_WantsName, false))
		ImGui::SetKeyboardFocusHere();
	bool isEntered = Type("Name", m_Name, s_Left, 627, 232);
	const bool canAsk = static_cast<bool>(m_Around.Dialogs.AskForFolder);
	isEntered |= Type("Location", m_Location, 556, 627, canAsk ? 371.0f : 530.0f);
	if (canAsk && Press("Choose folder", Icon::None, 939, 627, 147, 44, ButtonKind::Other))
		if (const auto folder = m_Around.Dialogs.AskForFolder("Where the project is to be made"))
		{
			m_Location = PathToUtf8(*folder);
			m_Problem.clear();
		}
	const std::string missing = WhatIsMissing();
	if (missing.empty())
		isEntered |= Press("Create project", Icon::None, 1098, 627, 150, 44, ButtonKind::Main);
	if (isEntered && missing.empty())
		WishForNew();
	if (!m_Problem.empty())
		Write(s_Left, 685, s_Right - s_Left, m_Problem, {.Color = s_Colors.Bad});
	else
		Write(s_Left, 685, s_Right - s_Left,
			missing.empty() ? std::format("The project goes into {}", PathToUtf8(NewFolder())) : missing,
			{.Color = s_Second});
}

void ProjectsMenu::DrawBar()
{
	m_List->AddRectFilled(At(280, 572), At(s_ProjectsMenuSize.x, s_ProjectsMenuSize.y), s_BarGround);
	const ImVec2 low = At(280, 572);
	m_List->AddRectFilled(low, {At(s_ProjectsMenuSize.x, 572).x, low.y + Long(1)}, s_BarLine);
	if (m_Opened)
		DrawBarOfOpening();
	else if (m_IsStarter)
		DrawBarOfStarter();
	else
		DrawBarOfRecent();
}

void ProjectsMenu::DrawBarOfOpening()
{
	const auto& [wish, progress] = *m_Opened;
	const bool isNew = wish.What == ProjectWish::Kind::Create;
	const std::string name = !wish.Name.empty() ? wish.Name : PathToUtf8(wish.Folder.filename());
	Write(s_Left, 600, s_Right - s_Left,
		name.empty() ? "Opening a project" : std::format("{} {}", isNew ? "Making" : "Opening", name),
		{.Size = 20, .Line = 26, .Lettering = Face::Strong});
	Write(s_Left, 626, s_Right - s_Left, PathToUtf8(wish.Folder), {.Color = s_Second});
	// The first steps are those of the program's start, which is over.
	const float begin = ShareOf({.Step = LoadStep::Plugins});
	const float share = std::clamp((ShareOf(progress) - begin) / (1 - begin), 0.0f, 1.0f);
	const ImVec2 low = At(s_Left, 672), high = At(s_Right, 676);
	m_List->AddRectFilled(low, high, s_Other, Long(2));
	if (share > 0)
		m_List->AddRectFilled(low, {std::lerp(low.x, high.x, share), high.y}, s_Accent, Long(2));
	Write(s_Left, 686, 500, NameOf(progress.Step), {});
	Write(s_Right - 400, 686, 400, CountOf(progress), {.Color = s_Second, .Alignment = 1});
}

// --- all of it ---

void ProjectsMenu::Reset(bool isForNew)
{
	m_Facts.clear();
	m_Sizes = std::make_unique<FolderSizes>();
	m_Page = 0;
	const std::vector<KnownProject>& known = m_Around.Settings.Projects;
	// Beside the last one, if there is one.
	m_Location = PathToUtf8(known.empty() ? DocumentsFolder() / (std::string(ProductFileName) + " projects")
										  : PathFromUtf8(known.front().Folder).parent_path());
	m_Name = "My Game";
	std::error_code code;
	for (int i = 2; std::filesystem::exists(NewFolder(), code); i++)
		m_Name = std::format("My Game {}", i);
	const bool isStarter = isForNew || known.empty();
	Pick(isStarter ? 1 : 0, isStarter);
	m_WantsName = isForNew;
}

void ProjectsMenu::Pick(size_t index, bool isStarter)
{
	m_IsStarter = isStarter;
	m_Picked = index;
	m_Problem.clear();
	if (!isStarter)
		m_Page = index / s_InRow;
}

void ProjectsMenu::MoveByKeys()
{
	if (!ImGui::IsWindowFocused() || ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive())
		return;
	const size_t count = m_Around.Settings.Projects.size();
	const auto isPressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key); };
	const bool isNext = isPressed(ImGuiKey_RightArrow), isBefore = isPressed(ImGuiKey_LeftArrow);
	const size_t most = m_IsStarter ? s_Starters.size() : count;
	if (isNext && m_Picked + 1 < most)
		Pick(m_Picked + 1, m_IsStarter);
	else if (isBefore && m_Picked > 0)
		Pick(m_Picked - 1, m_IsStarter);
	else if (isPressed(ImGuiKey_DownArrow) && !m_IsStarter)
		Pick(m_Picked % s_InRow < 3 ? 0 : 1, true);
	else if (isPressed(ImGuiKey_UpArrow) && m_IsStarter && count > 0)
		Pick(m_Page * s_InRow, false);
	else if (isPressed(ImGuiKey_Enter) || isPressed(ImGuiKey_KeypadEnter))
	{
		if (m_IsStarter && WhatIsMissing().empty())
			WishForNew();
		else if (!m_IsStarter && FactsOf(m_Around.Settings.Projects[m_Picked].Folder).IsThere)
			WishFor(m_Around.Settings.Projects[m_Picked]);
	}
}

ProjectWish ProjectsMenu::Draw(WindowFrame* frame)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	m_Wish = {};
	m_ToForget.reset();
	m_IsWaiting = false;
	m_Origin = window->Pos;
	m_Scale = window->Size.x / s_ProjectsMenuSize.x;
	m_List = window->DrawList;
	// Somebody who comes back may have moved a folder meanwhile.
	if (frame && frame->IsActive != std::exchange(m_WasActive, frame->IsActive) && frame->IsActive)
		m_Facts.clear();
	if (m_Opened) // It moves to the front of the list as soon as it is open.
	{
		const std::string folder = PathToUtf8(m_Opened->first.Folder);
		const auto at = std::ranges::find(m_Around.Settings.Projects, folder, &KnownProject::Folder);
		if (!m_IsStarter && at != m_Around.Settings.Projects.end())
			m_Picked = static_cast<size_t>(at - m_Around.Settings.Projects.begin());
	}
	// Another program may have changed the list.
	if (!m_IsStarter && m_Picked >= m_Around.Settings.Projects.size())
		Reset();

	MoveByKeys();
	m_List->AddRectFilled(At(0, 0), At(s_ProjectsMenuSize.x, s_ProjectsMenuSize.y), s_Ground);
	DrawGlass();
	DrawRecent();
	DrawStarters();
	DrawBar();
	DrawWindowButtons(frame);
	if (!frame && ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape))
		m_Wish = {.What = ProjectWish::Kind::Close};
	if (m_ToForget)
		Forget(*m_ToForget);
	m_IsWaiting |= m_Around.Pictures && m_Around.Pictures->IsBusy();
	return m_Opened ? ProjectWish() : m_Wish;
}

} // namespace Engine::Editor::Ui
