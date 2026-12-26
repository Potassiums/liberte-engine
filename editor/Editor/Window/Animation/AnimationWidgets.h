#pragma once
// What more than one panel of the Animation page has: the menus to choose a character and a clip, the character
// itself, and a line for a formula.
#include "Editor/Window/Animation/AnimationDesk.h"
#include "Editor/Window/Animation/CharacterPictures.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Animation/AnimationGraph.h"

namespace Engine::Editor::Ui
{

// A button that says who is shown, and all there are below it. `words`: what is searched for in there.
void DrawCharacterMenu(AnimationDesk& desk, ImVec2 at, float width, std::string& words);

// The clips in their groups, in a menu that is open. `now`: the one that is there already. None: nothing was chosen.
std::optional<AssetId> DrawClipChoices(AnimationDesk& desk, AssetId now, std::string& words);

// The joints of the character, in the same way. `now`: the name of the one that is there.
std::optional<std::string> DrawJointChoices(const AnimationDesk& desk, const std::string& now, std::string& words);

// Three numbers in a row. For tests they are called "name x", "name y" and "name z".
Edit Vec3Field(const std::string& name, vec3& value, float width);
// The same for a rotation, as degrees around X, Y and Z. What was typed stays as long as it is the same rotation.
Edit QuatField(const std::string& name, quat& value, float width);

// The character in a pose, which the mouse turns.
class CharacterView
{
public:
	CharacterView(AnimationDesk& desk, CharacterPictures& pictures, CharacterPictures::Shot shot)
		: m_Desk(desk),
		  m_Pictures(pictures),
		  m_Shot(shot)
	{
	}

	// The picture is the last item then. Returns whether the mouse is over it.
	bool Draw(ImVec2 at, ImVec2 size, const std::vector<mat4>& places);
	// Since the button went down, so that letting go chooses nothing.
	bool WasTurned() const { return m_WasTurned; }
	// Where a point of the model is on the screen. None: behind the eye.
	std::optional<ImVec2> PlaceOf(vec3 inModel) const;

private:
	AnimationDesk& m_Desk;
	CharacterPictures& m_Pictures;
	CharacterPictures::Shot m_Shot;
	CharacterPictures::Look m_Look;
	ImVec2 m_At{}, m_Size{};
	bool m_WasTurned = false;
};

// A line of maths of a graph, with a menu of what can be written in it. It counts when it is finished.
class FormulaField
{
public:
	struct Look
	{
		bool IsCondition = false;
		const std::string* Wrong = nullptr; // What is wrong with it now. Null: nothing.
	};
	// `name`: for its id, and for tests.
	Edit Draw(const std::string& name, std::string& text, const AnimationGraph& graph, const Look& look, float width);

private:
	ImGuiID m_Into = 0; // Something was put in out of the menu, and now one types on behind it.
};

} // namespace Engine::Editor::Ui
