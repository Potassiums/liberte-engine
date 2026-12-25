#pragma once
// The projects menu: the projects that were open here last with what there is to know about them and, below them, what
// a new one can begin with. It fills the window of Dear ImGui it is drawn into and says what is wanted of it; whoever
// shows it does that.
#include "Editor/ProjectStart.h"
#include "Editor/Window/Start/ProjectFacts.h"
#include "Editor/Window/Theme.h"
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

inline constexpr ImVec2 s_ProjectsMenuSize{1280, 736}; // Points. Everything on it is measured in them.

// Pictures from files, for whoever draws and does not know the graphics card.
class PictureShelf
{
public:
	virtual ~PictureShelf() = default;
	// Of this size, and cut as Scaled does it. 0: it is not there, or not yet.
	virtual ImTextureID Find(const std::filesystem::path& file, uvec2 size, vec2 cut) = 0;
	virtual bool IsBusy() const = 0; // Some of those that were asked for are still being read.
};

struct ProjectWish
{
	enum class Kind : uint8_t
	{
		None,
		Open,
		Create,
		Close,
		Minimize,
	};
	Kind What = Kind::None;
	std::filesystem::path Folder; // The project's own.
	std::string Name;
	ProjectStart Start = ProjectStart::Empty;
};

class ProjectsMenu
{
public:
	struct Surroundings
	{
		Preferences& Settings;
		const FileDialogs& Dialogs;
		PictureShelf* Pictures = nullptr;      // Null: it does without them.
		std::filesystem::path ProgramPictures; // Resources/Start beside the program.
		std::filesystem::path ProjectPictures; // Where PictureOfProject looks for them.
		std::function<int64_t()> Clock = SecondsNow;
	};
	explicit ProjectsMenu(Surroundings surroundings)
		: m_Around(std::move(surroundings))
	{
	}

	void UsePictures(PictureShelf* pictures) { m_Around.Pictures = pictures; }
	// As somebody finds it who has just opened it: with the last project picked, or with one of the starters.
	void Reset(bool isForNew = false);
	// `frame`: of the window on the desktop that it is all of, which is moved, minimized and closed by it. Null: it
	// lies in front of the editor.
	ProjectWish Draw(WindowFrame* frame = nullptr);
	// Why the last wish could not be fulfilled, until something else is picked.
	void Say(std::string problem)
	{
		m_Problem = std::move(problem);
		m_Opened.reset();
	}
	// How far the opening of what was wished for is. Until something is said, that is what stands at its lower edge,
	// and nothing else can be wished for.
	void ShowOpening(const ProjectWish& wish, const LoadProgress& progress) { m_Opened = {wish, progress}; }
	bool IsWaiting() const { return m_IsWaiting; } // For something that another picture will show.

private:
	enum class ButtonKind : uint8_t
	{
		Main,
		Other,
		Bare, // Nothing but its icon until the mouse is over it.
	};
	struct Style
	{
		float Size = 16, Line = 22; // As designers count them: of the square a letter is drawn in, and of the row.
		Face Lettering = Face::Medium;
		ImU32 Color = IM_COL32(0xF0, 0xF0, 0xF0, 255);
		float Alignment = 0;
	};

	ImVec2 At(float x, float y) const;
	float Long(float points) const;
	void Push(const Style& style) const;
	void Write(float x, float y, float width, std::string_view text, const Style& style) const;
	bool Press(const char* label, Icon icon, float x, float y, float width, float height, ButtonKind kind);
	bool Type(const char* label, std::string& text, float x, float y, float width);
	void DrawPicture(const std::filesystem::path& file, float x, float y, float width, float height, vec2 cut,
		ImDrawFlags corners, Icon instead) const;

	void DrawGlass() const;
	void DrawWindowButtons(WindowFrame* frame);
	void DrawRecent();
	void DrawCard(size_t index, float x);
	void DrawStarters();
	void DrawFlatScene(float x, float y) const;
	void DrawBar();
	void DrawBarOfRecent();
	void DrawBarOfStarter();
	void DrawBarOfOpening();
	void DrawGround(float x, float y, float width, float height, bool isPicked, bool isHovered) const;
	void DrawOutline(float x, float y, float width, float height) const; // Of what is picked, over all of it.
	void MoveByKeys();

	const ProjectFacts& FactsOf(const std::string& folder);
	void Pick(size_t index, bool isStarter);
	void Forget(size_t index);
	std::string WhatIsMissing() const; // Of a new project. Empty: it can be made.
	std::filesystem::path NewFolder() const;
	void WishForNew();
	void WishFor(const KnownProject& project);

	Surroundings m_Around;
	std::map<std::string, ProjectFacts> m_Facts;
	std::unique_ptr<FolderSizes> m_Sizes = std::make_unique<FolderSizes>();

	bool m_IsStarter = false; // What is picked: a starter or a recent project,
	size_t m_Picked = 0;      // and which of them.
	size_t m_Page = 0;
	std::string m_Name, m_Location;
	std::string m_Problem;
	std::optional<std::pair<ProjectWish, LoadProgress>> m_Opened;
	bool m_WantsName = false; // The keyboard goes to its field.
	bool m_WasActive = true;
	bool m_IsWaiting = false;

	// While it draws.
	ProjectWish m_Wish;
	ImVec2 m_Origin;
	float m_Scale = 1; // Pixels for each point.
	ImDrawList* m_List = nullptr;
	std::optional<size_t> m_ToForget;
};

} // namespace Engine::Editor::Ui
